"""The large games' speed over time, from the bench history into docs/overhaul/progress.md.

    python tools/hxprogress.py            rewrite the table between the file's two markers
    python tools/hxprogress.py --print    print it only

A row is one tag of hxbench.py runs of one replay: the median of its runs. Only games of at
least 20,000 units are listed. What is written by hand in progress.md, outside the markers, stays.
Between a second pair of markers goes the game on screen: hxpace.py's runs that were given a tag.
"""
import argparse
import json
import os
import statistics

ENGINE = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
RESULTS = os.path.join(ENGINE, "testrun", "bench", "results.jsonl")
DOC = os.path.join(os.path.dirname(ENGINE), "docs", "overhaul", "progress.md")
BEGIN, END = "<!-- hxprogress: begin -->", "<!-- hxprogress: end -->"
PACE = os.path.join(ENGINE, "testrun", "pace_runs", "results.jsonl")
SCREEN_BEGIN, SCREEN_END = "<!-- hxprogress: screen begin -->", "<!-- hxprogress: screen end -->"
UNITS_LEAST = 20000
TARGET_MS = 42.0  # a frame of the game at Fastest

COLS = [("line.units", "units", "%.0f"), ("line.game_frames/s", "frames/s", "%.1f"), ("frame.units", "units ms", "%.1f"),
        ("frame.ai", "ai ms", "%.1f"), ("frame.movers", "movers ms", "%.1f"), ("frame.draw", "draw ms", "%.1f"),
        ("frame.check", "check ms", "%.1f")]


def table():
    groups, order = {}, []
    with open(RESULTS, encoding="utf-8") as f:
        for line in f:
            if not line.strip():
                continue
            r = json.loads(line)
            perf = r.get("perf") or {}
            if perf.get("line.units", 0) < UNITS_LEAST:
                continue
            env = " ".join("%s=%s" % kv for kv in sorted((r.get("env") or {}).items()))
            key = (r.get("replay"), r.get("tag"), r.get("mode"), env)
            if key not in groups:
                groups[key] = []
                order.append(key)
            groups[key].append(r)
    out = ["| first run | game | tag | mode | runs | " + " | ".join(c[1] for c in COLS) + " | game ms | of 42 ms | set |",
           "|---|---|---|---|---|" + "---|" * len(COLS) + "---|---|---|"]
    for key in order:
        rows = groups[key]
        # the game played, where the runs have it: the parts past the line the game is made in
        played = all("play.units" in (r.get("perf") or {}) for r in rows)
        name = lambda k: "play." + k[6:] if played and k.startswith("frame.") else k
        med = lambda k: statistics.median([(r.get("perf") or {}).get(name(k), 0.0) for r in rows])
        # the game's own parts of a frame: a fast run draws nothing a player would see
        game = sum(med(k) for k in ("frame.events", "frame.creep", "frame.ai", "frame.fog", "frame.units", "frame.movers",
                                    "frame.triggers"))
        cells = [fmt % med(k) for k, _, fmt in COLS]
        out.append("| %s | %s | %s | %s | %d | %s | %.1f | %.0f%% | %s |" % (
            rows[0].get("time", "")[:16], key[0], key[1] or "", key[2] or "", len(rows), " | ".join(cells), game,
            100.0 * game / TARGET_MS, (key[3] + " " if key[3] else "") + ("" if played else "(with the first second)")))
    return "\n".join(out)


def screen():
    """hxpace.py's tagged runs: the game at its own speed in a window."""
    out = ["| run | tag | game | units | game frames/s | of Fastest | frame ms, median | 90% under | frames over 42 ms | shown/s | gap, median | 99% under | draw ms |",
           "|---|---|---|---|---|---|---|---|---|---|---|---|---|"]
    if not os.path.exists(PACE):
        return "\n".join(out)
    with open(PACE, encoding="utf-8") as f:
        for line in f:
            if not line.strip():
                continue
            r = json.loads(line)
            if not r.get("tag"):
                continue
            kind = {"live": "live match, 64 computers", "teams": "four teams of 16, meeting at the middle",
                    "replay": "stress replay"}.get(r.get("goal"), r.get("name", ""))
            units = "%s to %s" % (r.get("units_min", "?"), r.get("units_max", "?")) if "units_min" in r else str(r.get("units", ""))
            g = r.get("game_per_s", 0.0)
            over = "%s%%" % r["game_over_pct"] if "game_over_pct" in r else ""
            out.append("| %s | %s | %s | %s | %.2f | %.0f%% | %s | %s | %s | %s | %s ms | %s ms | %s |" % (
                r.get("time", ""), r["tag"], kind, units, g, 100.0 * g * TARGET_MS / 1000.0, r.get("game_ms_p50", ""),
                r.get("game_ms_p90", ""), over, r.get("drawn_per_s", ""), r.get("interval_p50", ""),
                r.get("interval_p99", ""), r.get("draw_ms_mean", "")))
    return "\n".join(out)


def main():
    ap = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    ap.add_argument("--print", action="store_true", dest="show")
    args = ap.parse_args()
    t = table()
    s = screen()
    if args.show:
        print(t)
        print(s)
        return
    text = open(DOC, encoding="utf-8").read() if os.path.exists(DOC) else "# progress\n\n%s\n%s\n" % (BEGIN, END)
    a, b = text.index(BEGIN) + len(BEGIN), text.index(END)
    text = text[:a] + "\n" + t + "\n" + text[b:]
    if SCREEN_BEGIN in text and SCREEN_END in text:
        a, b = text.index(SCREEN_BEGIN) + len(SCREEN_BEGIN), text.index(SCREEN_END)
        text = text[:a] + "\n" + s + "\n" + text[b:]
    with open(DOC, "w", encoding="utf-8", newline="\n") as f:
        f.write(text)
    print("wrote %s (%d rows, %d on screen)" % (DOC, t.count("\n") - 1, s.count("\n") - 1))


if __name__ == "__main__":
    main()
