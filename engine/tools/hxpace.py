"""Plays a replay on screen at its own pace and says how it was shown: the frames shown a
second and the gaps between them, the game's frames a second, what a frame of the game took.

  python tools/hxpace.py NAME --replay <rep> [--seconds 40] [--faster N] [--env K=V ...]
                         [--camera x,y,zoom] [--mouse | --edge] [--keys VK] [--shot S] [--arg ...]
  python tools/hxpace.py NAME --arg=--bench --arg=--map --arg=<map> --arg=--players --arg=64
                         --arg=--bench-speed --arg=fastest --arg=--bench-shown --arg=window ...
  python tools/hxpace.py NAME --goal live|teams|replay [--tag TAG]
  python tools/hxpace.py NAME --goal live|teams|replay --play

The second form plays a game as it is made, a benchmark's computers against each other at the
speed named, where the first plays a replay back. The third is the overhaul's goal measured:
"live" a match of 64 computers made as it is played, with more than 70,000 units through the
window, at Fastest, the frames shown at the display's rate; "teams" four teams of 16 computers,
a corner of the map each, 20,000 units a team that attack through the map's middle, a player out
when its last unit is (the map tools/stressmap.py --corners makes); "replay" the stress replay at
Fastest. It says whether the game kept its speed, and a run with --tag is listed in
docs/overhaul/progress.md by tools/hxprogress.py.

--play is a run for looking at: full screen with the focus, until it is closed (Alt+F4, or
the benchmark's Escape), and its numbers after, from the warm-up to the end. The live match
is the benchmark's screen over the whole picture, 25 minutes long: C changes the camera
between following the action, the whole map and free (the arrow keys, the screen's edges,
the minimap, the wheel to zoom), P pauses, D and U are slower and faster, R starts again, H
hides the overlay. The replay has the replay's own buttons and a free camera.

The replay plays at the speed it was recorded at; --faster N presses the replay's Faster button
N times first (Fast to Fastest is two). The game runs from testrun/hx64_pace with the frame log
on (HYPERION_FRAME_LOG), in a window that does not take the focus; the numbers are of the rows
after the warm-up. Each run's summary is printed and added to testrun/pace_runs/results.jsonl.
One game at a time: it waits until no other Hyperion.exe runs (the graphics card's rule).
"""
import argparse
import csv
import json
import os
import shutil
import statistics
import subprocess
import sys
import time

import psutil

ENGINE = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
BUILT = os.path.join(ENGINE, "src117", "build", "x64")
GAME = os.path.join(ENGINE, "testrun", "hx64_pace")
SRC = os.path.join(ENGINE, "testrun", "hx64")
OUT = os.path.join(ENGINE, "testrun", "pace_runs")
FASTEST_PER_S = 1000.0 / 42.0  # the game's frames a second at Fastest
GOAL_UNITS = 70000
# the goal's match: what a computer is given so that deaths leave more than GOAL_UNITS through the window
GOAL_LIVE = ["--bench", "--map", os.path.join(ENGINE, "testrun", "scale", "maps", "Hyperion", "Stress 1024.hxm"),
             "--players", "64", "--bench-speed", "fastest", "--bench-shown", "window", "--bench-frames-shown", "display",
             "--bench-frames", "4000", "--bench-army", "1250", "--mutators", "units=100000"]
PLAY_FRAMES = "36000"  # a run for looking at: 25 minutes at Fastest
# four teams of 16, a corner each: the rows' teams, and their starts by slot (11 is neutral's)
GOAL_TEAMS = ["--bench", "--map", os.path.join(ENGINE, "testrun", "scale", "maps", "Hyperion", "Stress 1024 Teams.hxm"),
              "--players", "64", "--bench-speed", "fastest", "--bench-shown", "window", "--bench-frames-shown", "display",
              "--bench-frames", "4000", "--bench-army", "1250", "--bench-armies", "centre",
              "--teams", ",".join(str(r // 16 + 1) for r in range(64)),
              "--starts", ",".join(str(r if r < 11 else r + 1) for r in range(64)), "--mutators", "units=100000"]
GOAL_REPLAY = os.path.join(ENGINE, "testrun", "rt_replays", "overhaul", "ov_h64_stress75k_cells.rep")
UNITS_MAX = 262144  # the engine's largest unit table (POOL_UNITS_MAX)


def teams_map(args, path):
    """The teams goal's arguments on a map that places its own armies (stressmap.py --placed, or
    such a map changed in an editor): the map's units are the armies, and the unit table has
    room for them and for what the computers build."""
    args = list(args)
    args[args.index("--map") + 1] = os.path.abspath(path)
    args[args.index("--bench-armies") + 1] = "map"
    i = args.index("--bench-army")
    del args[i:i + 2]
    placed = 0
    try:
        import json
        import zipfile
        with zipfile.ZipFile(path) as z:
            units = json.loads(z.read("map.json")).get("units", [])
            # a carrier's and a reaver's fighters are units too: 8 and 10 with the upgrades the run gives
            placed = len(units) + sum(10 for u in units if u.get("hangar"))
    except Exception:
        pass
    args[args.index("--mutators") + 1] = "units=%d" % min(UNITS_MAX, max(100000, placed + 20000))
    return args


PORT = int(os.environ.get("HXPACE_PORT", "27321"))  # the live channel's port: another for a second tree


def setup():
    os.makedirs(GAME, exist_ok=True)
    for name in os.listdir(SRC):
        s, d = os.path.join(SRC, name), os.path.join(GAME, name)
        if os.path.isfile(s) and name.lower().endswith((".mpq", ".dll")) and not os.path.exists(d):
            try:
                os.link(s, d)
            except OSError:
                shutil.copy2(s, d)
    for name in ("Hyperion.exe", "Hyperion.pdb"):  # SDL3.dll is a link to the shared one: never written
        s = os.path.join(BUILT, name)
        if os.path.exists(s):
            shutil.copy2(s, os.path.join(GAME, name))
    open(os.path.join(GAME, "hyperion_quiet.flag"), "w").close()


def wait_clear(limit=600):
    t0 = time.time()
    while time.time() - t0 < limit:
        if not any(p.info["name"] in ("Hyperion.exe", "cl.exe", "link.exe") for p in psutil.process_iter(["name"])):  # nor a build, which takes every core
            return
        time.sleep(3)
    sys.exit("another Hyperion.exe kept running")


def pct(v, p):
    s = sorted(v)
    return s[min(len(s) - 1, int(len(s) * p / 100.0))] if s else 0.0


def summary(folder, t_from):
    def rows(name):
        p = os.path.join(folder, name)
        if not os.path.exists(p):
            return []
        with open(p, newline="") as f:
            return list(csv.DictReader(f))
    drawn = [r for r in rows("drawn.csv") if float(r["t_ms"]) >= t_from]
    game = [r for r in rows("game.csv") if float(r["t_ms"]) >= t_from]
    out = {}
    if drawn:
        span = (float(drawn[-1]["t_ms"]) - float(drawn[0]["t_ms"])) / 1000.0
        iv = [float(r["interval_ms"]) for r in drawn[1:]]
        tick = [r for r in drawn if r.get("in_tick") == "1"]
        out.update(drawn=len(drawn), drawn_per_s=round(len(drawn) / span, 1) if span > 0 else 0,
                   interval_p50=round(pct(iv, 50), 2), interval_p99=round(pct(iv, 99), 2),
                   interval_max=round(max(iv), 2) if iv else 0, in_tick=len(tick),
                   over_25ms=sum(1 for v in iv if v > 25.0), over_50ms=sum(1 for v in iv if v > 50.0),
                   over_100ms=sum(1 for v in iv if v > 100.0))
        if tick:
            out["in_tick_present_ms"] = round(statistics.mean(float(r["present_ms"]) for r in tick), 3)
        real = [r for r in drawn if r.get("in_tick", "0") != "1"]
        ts = [float(r["t_ms"]) for r in real]
        gaps = [b - a for a, b in zip(ts, ts[1:])]
        out.update(real=len(real), real_per_s=round(len(real) / span, 1) if span > 0 else 0,
                   real_gap_p50=round(pct(gaps, 50), 1), real_gap_p99=round(pct(gaps, 99), 1),
                   real_gap_max=round(max(gaps), 1) if gaps else 0,
                   game_frames_drawn=len(set(r["frame"] for r in real)),
                   draw_ms_mean=round(statistics.mean(float(r["draw_ms"]) for r in real), 2) if real else 0,
                   layer_px=int(float(real[-1]["layer_px"])) if real else 0)
        xs = [float(r["cam_x"]) for r in drawn]
        moved = sum(1 for a, b in zip(drawn, drawn[1:]) if b.get("in_tick") == "1" and b["cam_x"] != a["cam_x"])
        out.update(cam_x_first=xs[0], cam_x_last=xs[-1], in_tick_cam_moved=moved,
                   cam_step_max=round(max(abs(b - a) for a, b in zip(xs, xs[1:])), 1) if len(xs) > 1 else 0)
    if game:
        span = (float(game[-1]["t_ms"]) - float(game[0]["t_ms"])) / 1000.0
        gm = [float(r["game_ms"]) for r in game]
        gt = [float(r["t_ms"]) for r in game]
        gg = [b - a for a, b in zip(gt, gt[1:])]
        units = [int(float(r["units"])) for r in game]
        out.update(game_frames=len(game), game_per_s=round((len(game) - 1) / span, 2) if span > 0 else 0,
                   game_ms_mean=round(statistics.mean(gm), 2), game_ms_max=round(max(gm), 2),
                   game_ms_p50=round(pct(gm, 50), 2), game_ms_p90=round(pct(gm, 90), 2),
                   game_ms_p99=round(pct(gm, 99), 2),
                   game_over_pct=round(100.0 * sum(1 for v in gm if v > 1000.0 / FASTEST_PER_S) / len(gm), 1),
                   game_gap_p50=round(pct(gg, 50), 1),
                   game_gap_p99=round(pct(gg, 99), 1), game_gap_max=round(max(gg), 1) if gg else 0,
                   units=units[-1], units_min=min(units), units_max=max(units),
                   frame_last=int(float(game[-1]["frame"])))
    return out


SHOTS = []  # (seconds into the window, file): the window as the system has it, for looking at


def grab(h, path):
    import win32gui
    import win32ui
    import ctypes
    from PIL import Image
    l, t, r, b = win32gui.GetClientRect(h)
    w, hh = r - l, b - t
    wdc = win32gui.GetDC(h)
    src = win32ui.CreateDCFromHandle(wdc)
    mem = src.CreateCompatibleDC()
    bmp = win32ui.CreateBitmap()
    bmp.CreateCompatibleBitmap(src, w, hh)
    mem.SelectObject(bmp)
    ctypes.windll.user32.PrintWindow(h, mem.GetSafeHdc(), 3)  # the client area, as composed
    info = bmp.GetInfo()
    Image.frombuffer("RGB", (info["bmWidth"], info["bmHeight"]), bmp.GetBitmapBits(True), "raw", "BGRX", 0, 1).save(path)
    win32gui.DeleteObject(bmp.GetHandle())
    mem.DeleteDC()
    src.DeleteDC()
    win32gui.ReleaseDC(h, wdc)


def mouse_and_keys(pid, seconds, mouse, key, edge=False):
    """Window messages only, marked as a test's (HYPERION_TEST_MOUSE=1); the user's mouse is not touched."""
    import ctypes
    import ctypes.wintypes as wt
    import math
    user32 = ctypes.windll.user32
    found = []

    @ctypes.WINFUNCTYPE(ctypes.c_bool, wt.HWND, wt.LPARAM)
    def cb(h, _):
        owner = wt.DWORD()
        user32.GetWindowThreadProcessId(h, ctypes.byref(owner))
        buf = ctypes.create_unicode_buffer(256)
        user32.GetWindowTextW(h, buf, 256)
        if owner.value == pid and buf.value == "Hyperion" and user32.IsWindowVisible(h):
            found.append(h)
        return True

    user32.EnumWindows(cb, 0)
    if not found:
        time.sleep(seconds)
        return
    h = found[0]
    rc = wt.RECT()
    user32.GetClientRect(h, ctypes.byref(rc))
    cx, cy, r = rc.right // 2, rc.bottom // 3, min(rc.right, rc.bottom) // 4
    if key:
        user32.PostMessageW(h, 0x100, key, 1)  # WM_KEYDOWN
    end = time.time() + seconds
    t0 = time.time()
    shots = list(SHOTS)
    while time.time() < end and user32.IsWindow(h):
        if shots and time.time() - t0 >= shots[0][0]:
            grab(h, shots.pop(0)[1])
        if edge:
            # at the right edge for a second, then at the left for one
            t = time.time() - t0
            x, y = (rc.right - 1 if (t % 2.0) < 1.0 else 0), cy
            user32.PostMessageW(h, 0x200, 0x1000, (y << 16) | (x & 0xFFFF))
        elif mouse:
            t = time.time() - t0
            x, y = int(cx + r * math.cos(t * 2.0)), int(cy + r * math.sin(t * 2.0))
            user32.PostMessageW(h, 0x200, 0x1000, (y << 16) | (x & 0xFFFF))
        time.sleep(1.0 / 120)
    if key:
        user32.PostMessageW(h, 0x101, key, 0xC0000001)  # WM_KEYUP


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument("name")
    ap.add_argument("--replay", default=None, help="the replay played; without one, --arg gives the game (a benchmark's)")
    ap.add_argument("--seconds", type=float, default=None, help="the window measured (40; a goal run 30)")
    ap.add_argument("--warm", type=float, default=None,
                    help="seconds before the window (8; a goal run 20, past the making of its armies)")
    ap.add_argument("--env", action="append", default=[])
    ap.add_argument("--arg", action="append", default=[])
    ap.add_argument("--camera", default=None)
    ap.add_argument("--live", action="append", default=[], help="a live channel command as JSON, after the warm-up")
    ap.add_argument("--faster", type=int, default=0, help="presses of the replay's Faster button after the warm-up")
    ap.add_argument("--renderer", default="vulkan")
    ap.add_argument("--window", default=None, help="HYPERION_WINDOW: background, or fullscreen with --play")
    ap.add_argument("--play", action="store_true",
                    help="a run for looking at: full screen with the focus, until it is closed")
    ap.add_argument("--mouse", action="store_true", help="a test's mouse posted round a circle, 120 times a second")
    ap.add_argument("--edge", action="store_true", help="a test's mouse at the screen's right edge, on and off")
    ap.add_argument("--keys", default=None, help="a virtual key held down for the window, as a number (0x27 right)")
    ap.add_argument("--shot", action="append", default=[], help="seconds into the window at which the window is grabbed")
    ap.add_argument("--profile", action="store_true",
                    help="HYPERION_PROFILE=1, its counts started after the warm-up and written to the "
                         "run's profile.log at the window's end")
    ap.add_argument("--goal", choices=("live", "teams", "replay"), default=None,
                    help="the overhaul's goal measured: a live match of 64 computers, four teams of 16 that meet "
                         "at the map's middle, or the stress replay, at Fastest")
    ap.add_argument("--map", default=None,
                    help="with --goal teams: a map whose own placed units are the armies (--bench-armies map), as "
                         "stressmap.py --placed writes it and an editor changes it")
    ap.add_argument("--tag", default=None, help="a name for the build measured; a run with one is listed in progress.md")
    a = ap.parse_args()
    if a.seconds is None:
        a.seconds = 30.0 if a.goal else 40.0
    if a.warm is None:
        a.warm = 20.0 if a.goal else 8.0
    if a.window is None:
        a.window = "fullscreen" if a.play else "background"
    if a.goal in ("live", "teams"):
        live = list(GOAL_LIVE if a.goal == "live" else GOAL_TEAMS)
        if a.map:
            if a.goal != "teams":
                ap.error("--map is the teams goal's")
            live = teams_map(live, a.map)
        if a.play:  # the picture over the whole screen, and a long run
            live[live.index("--bench-shown") + 1] = "full"
            live[live.index("--bench-frames") + 1] = PLAY_FRAMES
        a.arg = live + a.arg
    elif a.goal == "replay":
        a.replay, a.faster = a.replay or GOAL_REPLAY, a.faster or 2
    a.live = ['{"cmd":"hud_press","button":"faster"}'] * a.faster + a.live
    for n, t in enumerate(a.shot):
        SHOTS.append((float(t), os.path.join(OUT, a.name + "_shot%d.png" % n)))
    setup()
    wait_clear()
    folder = os.path.join(OUT, a.name)
    shutil.rmtree(folder, ignore_errors=True)
    os.makedirs(folder)
    env = dict(os.environ)
    env.update(HYPERION_WINDOW=a.window, HYPERION_RENDERER=a.renderer, HYPERION_GPU_SCENE="gpu",
               HYPERION_FRAME_LOG=folder)
    if a.profile:
        env["HYPERION_PROFILE"] = "1"
    for kv in a.env:
        k, _, v = kv.partition("=")
        env[k] = v
    p = subprocess.Popen([os.path.join(GAME, "Hyperion.exe"), "--data=" + GAME, "--control=%d" % PORT] + a.arg +
                         (["--replay", os.path.abspath(a.replay)] if a.replay else []), cwd=GAME, env=env)
    out = {"name": a.name, "time": time.strftime("%Y-%m-%d %H:%M"), "tag": a.tag, "goal": a.goal, "env": a.env,
           "args": a.arg, "replay": a.replay, "faster": a.faster, "camera": a.camera}
    try:
        t_end = time.time() + a.warm
        while time.time() < t_end and p.poll() is None:
            time.sleep(0.2)
        sys.path.insert(0, os.path.join(ENGINE, "tools"))
        from hxlive import ws_call
        if a.camera:
            x, y, zoom = (float(v) for v in a.camera.split(","))
            try:
                out["camera"] = ws_call(PORT, {"id": 7, "cmd": "camera", "x": x, "y": y, "zoom": zoom})
            except Exception as e:
                out["camera_error"] = str(e)
        for n, s in enumerate(a.live):
            try:
                out["live%d" % n] = ws_call(PORT, dict(json.loads(s), id=20 + n))
                time.sleep(0.5)
            except Exception as e:
                out["live%d_error" % n] = str(e)
        if a.profile:  # the sampler's counts are the measured window's alone
            try:
                ws_call(PORT, {"id": 8, "cmd": "profile", "reset": True})
            except Exception as e:
                out["profile_error"] = str(e)
        t_mark = time.time()
        if a.play:
            p.wait()
        elif a.mouse or a.keys or a.edge:
            mouse_and_keys(p.pid, a.seconds, a.mouse, int(a.keys, 0) if a.keys else 0, a.edge)
        else:
            time.sleep(a.seconds)
        out["alive"] = p.poll() is None or a.play
        # the frame log ended first, so the profile's write is in none of its rows
        if not a.play:
            try:
                out["log"] = ws_call(PORT, {"id": 9, "cmd": "framelog", "on": False})
            except Exception as e:
                out["mark_error"] = str(e)
        if a.profile and not a.play:
            try:
                out["profile"] = ws_call(PORT, {"id": 10, "cmd": "profile",
                                                "write": os.path.join(folder, "profile.log")})
                time.sleep(0.5)
            except Exception as e:
                out["profile_error"] = str(e)
    finally:
        p.kill()
        p.wait(10)
    # the rows of the measured window: the log's clock starts with the program
    rows_from = (a.warm + 1.0 + 0.5 * len(a.live) + (2.0 if a.live else 0.0)) * 1000.0  # past the presses, settled
    out.update(summary(folder, rows_from))
    crash = os.path.join(GAME, "hyperion_crash.log")
    if os.path.exists(crash) and os.path.getmtime(crash) > t_mark - a.warm - 5:
        out["crash"] = open(crash, errors="replace").read()[:1500]
    if a.play:
        out["play"] = True
        print("%s: %.0f s past the warm-up. The game at %.2f frames a second (Fastest is %.2f), a frame of its work "
              "%.1f ms at the median, %.1f at the 90th percentile, %.1f at the 99th; %s frames shown a second, the gap "
              "between them %.1f ms at the median, %.1f for 99 in 100; %d to %d units. A pause or another speed is in "
              "these numbers." % (a.name, out.get("game_frames", 0) / max(out.get("game_per_s", 0), 0.01),
                                  out.get("game_per_s", 0), FASTEST_PER_S, out.get("game_ms_p50", 0),
                                  out.get("game_ms_p90", 0), out.get("game_ms_p99", 0), out.get("drawn_per_s", "?"),
                                  out.get("interval_p50", 0), out.get("interval_p99", 0), out.get("units_min", 0),
                                  out.get("units_max", 0)))
    elif a.goal:
        # the game keeps Fastest's speed within 2%, with the goal's units through the window
        kept = out.get("game_per_s", 0) >= 0.98 * FASTEST_PER_S
        enough = out.get("units_min", 0) >= GOAL_UNITS or a.goal == "replay"
        out["goal_met"] = bool(kept and enough and out.get("alive") and "crash" not in out)
        out["goal_says"] = "%s: the game at %.2f of %.2f frames a second, %d to %d units, %s frames shown a second" % (
            "met" if out["goal_met"] else "not met", out.get("game_per_s", 0), FASTEST_PER_S, out.get("units_min", 0),
            out.get("units_max", 0), out.get("drawn_per_s", "?"))
    if not a.play:
        print(json.dumps(out, indent=1))
    with open(os.path.join(OUT, "results.jsonl"), "a") as f:
        f.write(json.dumps(out) + "\n")


if __name__ == "__main__":
    main()
