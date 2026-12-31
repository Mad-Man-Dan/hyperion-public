"""The stress map: 512 by 512 tiles of open jungle with 64 starts on an 8 by 8 grid, made for
a benchmark's stress armies (tools/hxrender.py bench --army, port_bench.cpp's StressArmies).

    python tools/stressmap.py [--out <map.hxm>] [--army N]   the map, and a check for N units a computer
    python tools/stressmap.py --check --army N                the check alone
    python tools/stressmap.py --side 1024 --corners --army 1250   "Stress 1024 Teams": four teams of 16, a corner each
    python tools/stressmap.py --side 1024 --corners --army 1250 --placed   "Stress 1024 Teams Armies": the armies in the map
    python tools/stressmap.py --side 1024 --corners --army 1407 --placed --others 313   "Stress 1024 Teams All Units"

A stress run makes each computer's army on the first frame round the point halfway from its
start to the next computer's start, in slot order, a unit to each point of a grid 48 pixels
apart, ring by ring outward. A unit with no room there is not made, and the game shows the
placement error with its sound, each time the replay is played. Here the starts are 64 tiles
apart and the slots go round them so that each step to the next start is a knight's move or
longer and never even in both directions: the halfway points then fall on the grid's edges or
corners, never on a start, and no two fall together. Every army so has 1,024 pixels
to the next army's middle and to every base, which holds 441 units a computer (10 rings); the
check below plays the placement through and says what is left between them. The armies start
close enough to fight within seconds, and each walks across others to its target.

The ground is one terrain, walkable and buildable everywhere, so it is one area and every
point of an army is legal. Each start has eight mineral fields to its west and a geyser to
its east, at classic's distances from the town hall. The ISOM layer is written with the
tiles, so an editor can still paint the map.

--corners is the map of a run whose armies meet at the middle (--bench-armies centre): the 64
starts in four blocks of 16, one in each corner of the map, four across and four down, the
slots in order so that the first 16 are the north-west's, the next the north-east's, then the
south-west's and the south-east's (--teams and --starts seat them so, tools/hxpace.py's
"teams" goal). A start has its base on the side of the map's edge and its army beside it on
the side of the middle (StressCentreAt, port_bench.cpp), 2,560 pixels to the next start
across and 2,048 down, which is room for an army of 1,250 (18 rings) clear of every base and
every other army; the check plays that placement.

--placed (with --corners) writes the armies into the map as its own units, each where such a
run makes it and of the type it makes there, so that an editor shows them and can change
them. A melee game leaves a player's placed units out; a run with --bench-armies map makes
them and sends them as --bench-armies centre sends its own (StressMapArmies, port_bench.cpp;
tools/hxpace.py --goal teams --map <the map>).

--others N (with --placed) makes N of each army's units the three races' other units, every
one a race makes but its worker (OTHERS), a type as often as its share: the map "All Units",
for a run that has every unit's code in it. An army's ground units then stand on the grid
from its front to its back by their speed, and its flyers over them on every second point
across and down, since the game finds a flyer a place clear of other flyers as it makes it
and a battlecruiser is 75 pixels wide: on every point, one battlecruiser of an army found
none. An army of 1,407 so takes the ground of one of 1,250 of the eight types. A carrier and
a reaver are placed with a full hangar. The map's settings have every tech researched and every
upgrade at its highest level for every player (researched), which a benchmark of the map's
armies gives its computers too, with funds for their hangars (--bench-armies map).

The map is written to testrun/play/maps/Hyperion/Stress 512.hxm, where tools/hxrender.py's
setup copies it from; like every map made from the player's install, it stays local.
"""
from __future__ import annotations

import argparse
import sys
from pathlib import Path

import numpy as np

ENGINE = Path(__file__).resolve().parents[1]
ROOT = ENGINE.parent
sys.path.insert(0, str(ROOT))
from tools.hxmap import hxm, names  # noqa: E402
from tools.hxmap.terrain import lattice, tileset  # noqa: E402

OUT = ENGINE / "testrun" / "play" / "maps" / "Hyperion" / "Stress 512.hxm"
NAME = "Stress 512"
SIDE = 512                  # tiles a side
GRID = 8                    # starts a side
CELL = SIDE // GRID * 32    # pixels between starts, 2,048
EDGE = CELL // 2            # pixels from the map's edge to the first start
NEUTRAL = 11                # neutral's slot, which the players' slots go round
JUNGLE = 8                  # the jungle tileset's terrain type of plain jungle (groups 8 and 9)

# the steps the slots may take from one start to the next, in grid cells: none even in both
# directions, so the halfway point is never a start
STEPS = sorted({(sx * a, sy * b) for a, b in ((1, 2), (2, 1), (3, 0), (0, 3), (3, 1), (1, 3), (3, 2), (2, 3))
                for sx in (1, -1) for sy in (1, -1)})

# StressArmies' grid (port_bench.cpp)
STEP, RINGS = 48, 20
UNIT_HALF = 24              # half the largest ground unit of the army's mix, a goliath's 41 rounded up

# a base round its start, in pixels from the start: the town hall's 4 by 3 tiles, the mineral
# fields 3 tiles to its west, the geyser 3 tiles to its east
MINERALS = [(-224 if k % 2 == 0 else -192, -96 + 32 * k) for k in range(8)]
GEYSER = (224, 16)
BASE_BOX = (-288, -160, 320, 192)  # left, top, right, bottom, with the workers' room


# --corners: four teams' blocks (the docstring above); the numbers are StressCentreAt's and
# the army's size at 1,250
CORNERS = False
PLACED = 0                  # --placed: the units of each army written into the map
OTHER = 0                   # --others: how many of them are the races' other units
TEAMS, TEAM = 4, 16         # teams, and players a team
BLOCK = 4                   # starts a side of a team's block
CELL_W, CELL_H = 2560, 2048  # pixels from a start to the next, across and down
EDGE_X, EDGE_Y = 576, 1152  # from the map's edge to the first start
ARMY_DX = 1296              # from a start to its army's middle, toward the map's middle

# StressArmies' mix (port_bench.cpp): the types an army is made of in turn, each as many times
# as its share, and the order a run whose armies meet at the middle gives them from the
# army's front to its back, the fastest first
MIX = [("terran_marine", 3), ("zerg_zergling", 4), ("protoss_zealot", 2), ("zerg_hydralisk", 2),
       ("protoss_dragoon", 1), ("terran_goliath", 1), ("zerg_mutalisk", 1), ("terran_wraith", 1)]
FAST = ["zerg_mutalisk", "terran_wraith", "zerg_zergling", "protoss_dragoon", "terran_goliath", "terran_marine",
        "protoss_zealot", "zerg_hydralisk"]

# --others: the races' other units, each with its share. A fighter has two, a caster, a
# transport and a detector one.
OTHERS = [("terran_ghost", 1), ("terran_vulture", 2), ("terran_siege_tank_tank_mode", 2), ("terran_science_vessel", 1),
          ("terran_dropship", 1), ("terran_battlecruiser", 2), ("terran_firebat", 2), ("terran_medic", 1),
          ("terran_valkyrie", 1),
          ("zerg_ultralisk", 2), ("zerg_overlord", 1), ("zerg_guardian", 2), ("zerg_queen", 1), ("zerg_defiler", 1),
          ("zerg_scourge", 2), ("infested_terran", 1), ("zerg_devourer", 2), ("zerg_lurker", 2),
          ("protoss_high_templar", 1), ("protoss_archon", 2), ("protoss_dark_templar", 2), ("protoss_dark_archon", 1),
          ("protoss_shuttle", 1), ("protoss_scout", 2), ("protoss_arbiter", 1), ("protoss_carrier", 2),
          ("protoss_reaver", 2), ("protoss_observer", 1), ("protoss_corsair", 2)]
# every unit's top speed in pixels a frame, and the flyers; a unit's place in its army goes by them
SPEED = {"terran_marine": 4.0, "terran_ghost": 4.0, "terran_vulture": 6.4, "terran_goliath": 4.57,
         "terran_siege_tank_tank_mode": 4.0, "terran_wraith": 6.67, "terran_science_vessel": 5.0,
         "terran_dropship": 5.47, "terran_battlecruiser": 2.5, "terran_firebat": 4.0, "terran_medic": 4.0,
         "terran_valkyrie": 6.6,
         "zerg_zergling": 5.57, "zerg_hydralisk": 3.66, "zerg_ultralisk": 5.12, "zerg_overlord": 0.83,
         "zerg_mutalisk": 6.67, "zerg_guardian": 2.5, "zerg_queen": 6.67, "zerg_defiler": 4.0, "zerg_scourge": 6.67,
         "infested_terran": 5.82, "zerg_devourer": 5.0, "zerg_lurker": 5.82,
         "protoss_zealot": 4.0, "protoss_dragoon": 5.0, "protoss_high_templar": 3.2, "protoss_archon": 4.92,
         "protoss_dark_templar": 4.92, "protoss_dark_archon": 4.92, "protoss_shuttle": 4.43, "protoss_scout": 5.0,
         "protoss_arbiter": 5.0, "protoss_carrier": 3.33, "protoss_reaver": 1.78, "protoss_observer": 3.33,
         "protoss_corsair": 6.67}
AIR = {"terran_wraith", "terran_science_vessel", "terran_dropship", "terran_battlecruiser", "terran_valkyrie",
       "zerg_overlord", "zerg_mutalisk", "zerg_guardian", "zerg_queen", "zerg_scourge", "zerg_devourer",
       "protoss_shuttle", "protoss_scout", "protoss_arbiter", "protoss_carrier", "protoss_observer", "protoss_corsair"}
HANGAR = {"protoss_carrier": 8, "protoss_reaver": 10}  # more than either holds: the game fills what it holds


def configure(side: int, corners: bool = False, placed: int = 0, others: int = 0) -> None:
    """The map's side in tiles, 512 by default; 1024 gives each army four times the room, for
    games of 75,000 units and more ("Stress 1024"). corners: the four teams' map. placed: the
    units of each army the map itself places, others of them the races' other units."""
    global SIDE, CELL, EDGE, NAME, OUT, CORNERS, PLACED, OTHER
    SIDE, CELL = side, side // GRID * 32
    EDGE = CELL // 2
    CORNERS = corners
    PLACED, OTHER = placed, others
    NAME = f"Stress {side} Teams" if corners else f"Stress {side}"
    if placed:
        NAME += " All Units" if others else " Armies"
    OUT = OUT.with_name(f"{NAME}.hxm")


def slot_of(k: int) -> int:
    """The slot of the k-th player, slot 11 being neutral's."""
    return k if k < NEUTRAL else k + 1


def tour() -> list[tuple[int, int]]:
    """The grid cells in the order the slots take them: a closed tour of the 8 by 8 grid in
    STEPS, no two of whose halfway points coincide. A search that tries the cell with the
    fewest ways on first (Warnsdorff's rule), the same tour every time."""
    sys.setrecursionlimit(10000)
    start = (0, 0)
    path, used, mids = [start], {start}, set()

    def ways(p):
        for dx, dy in STEPS:
            q = (p[0] + dx, p[1] + dy)
            if 0 <= q[0] < GRID and 0 <= q[1] < GRID and q not in used and (p[0] + q[0], p[1] + q[1]) not in mids:
                yield q

    def go() -> bool:
        cur = path[-1]
        if len(path) == GRID * GRID:
            return (start[0] - cur[0], start[1] - cur[1]) in STEPS and (cur[0] + start[0], cur[1] + start[1]) not in mids
        for q in sorted(ways(cur), key=lambda q: (sum(1 for _ in ways(q)), q)):
            m = (cur[0] + q[0], cur[1] + q[1])
            path.append(q)
            used.add(q)
            mids.add(m)
            if go():
                return True
            path.pop()
            used.discard(q)
            mids.discard(m)
        return False

    if not go():
        raise RuntimeError("no tour")
    return path


def starts() -> list[tuple[int, int]]:
    """Each player's start in pixels, in slot order: a town hall's middle, on the tile grid."""
    if CORNERS:
        size = SIDE * 32
        out = []
        for team in range(TEAMS):
            east, south = team % 2 == 1, team // 2 == 1
            for n in range(TEAM):
                x, y = EDGE_X + CELL_W * (n % BLOCK), EDGE_Y + CELL_H * (n // BLOCK)
                out.append((size - x if east else x, (size - y if south else y) + 16))
        return out
    return [(EDGE + CELL * cx, EDGE + CELL * cy + 16) for cx, cy in tour()]


def armies(army: int) -> list[list[tuple[int, int]]]:
    """Where StressArmies puts each computer's units on this map: halfway to the next start
    (StressArmyAt, the whole map being one area), then the grid's points ring by ring."""
    points = [(0, 0)]
    for r in range(1, RINGS + 1):
        points += [(k, -r) for k in range(-r, r)] + [(r, k) for k in range(-r, r)]
        points += [(k, r) for k in range(r, -r, -1)] + [(-r, k) for k in range(r, -r, -1)]
    s = starts()
    out = []
    for i, (x, y) in enumerate(s):
        tx, ty = s[(i + 1) % len(s)]
        mx, my = x + int((tx - x) * 8 / 16), y + int((ty - y) * 8 / 16)
        if CORNERS:  # StressCentreAt
            mx, my = x + (ARMY_DX if x < SIDE * 16 else -ARMY_DX), y
        made = []
        for px, py in points:
            px, py = mx + px * STEP, my + py * STEP
            if 16 <= px < SIDE * 32 - 16 and 16 <= py < SIDE * 32 - 16:
                made.append((px, py))
            if len(made) == army:
                break
        out.append(made)
    return out


def layers(army: int) -> tuple[list[str], list[str]]:
    """An army's types from its front to its back, the fastest first: the units that take a
    point of the grid each, and with --others the flyers apart, which take every second."""
    def mixed(mix, count):
        types = []
        while len(types) < count:
            for name, share in mix:
                types += [name] * min(share, count - len(types))
        return types

    types = mixed(MIX, army - OTHER)
    types = [t for name in FAST for t in types if t == name]
    if not OTHER:
        return types, []
    # by speed, the eight types' own order among equals
    types = sorted(types + mixed(OTHERS, OTHER), key=lambda t: -SPEED[t])
    return [t for t in types if t not in AIR], [t for t in types if t in AIR]


def footprint(army: int) -> int:
    """The points of the grid an army takes: one a unit, or with --others the whole rings that
    hold its ground units and, on every second point across and down, its flyers."""
    ground, air = layers(army)
    if not OTHER:
        return len(ground)
    for r in range(1, RINGS + 1):
        if (2 * r + 1) ** 2 >= len(ground) and (2 * (r // 2) + 1) ** 2 >= len(air):
            return (2 * r + 1) ** 2
    raise RuntimeError("the army has no room on the grid")


def placed(army: int) -> list[list[tuple[str, int, int]]]:
    """Each computer's army as a run whose armies meet at the middle makes it (StressArmies):
    the type and the place of every unit, the fastest at the points furthest along the army's
    way, which is its quarter's across the map."""
    ground, air = layers(army)
    size = SIDE * 32

    def quarter(x, y):
        return (1 if x >= size // 2 else 0) + (2 if y >= size // 2 else 0)

    mids = [(x + (ARMY_DX if x < size // 2 else -ARMY_DX), y) for x, y in starts()]
    shift = {}
    for q in range(4):
        own = [m for m in mids if quarter(*m) == q]
        if own:
            shift[q] = (size - 2 * (sum(m[0] for m in own) // len(own)), size - 2 * (sum(m[1] for m in own) // len(own)))
    out = []
    for (mx, my), made in zip(mids, armies(footprint(army))):
        dx, dy = shift[quarter(mx, my)]

        def front(points):
            return sorted(points, key=lambda p: -(p[0] * dx + p[1] * dy))  # stable, as the engine's sort

        wide = [p for p in made if (p[0] - mx) % (2 * STEP) == 0 and (p[1] - my) % (2 * STEP) == 0]
        out.append([(t, x, y) for t, (x, y) in list(zip(ground, front(made[:len(ground)]))) + list(zip(air, front(wide)))])
    return out


def check(army: int) -> bool:
    """Whether an army of this size a computer fits: every unit inside the map, and the
    nearest two armies and an army and a base apart."""
    s = starts()
    boxes = []
    for made in armies(army):
        if len(made) < army:
            print(f"check: an army of {army} has room for {len(made)} on the grid")
            return False
        xs, ys = [p[0] for p in made], [p[1] for p in made]
        boxes.append((min(xs) - UNIT_HALF, min(ys) - UNIT_HALF, max(xs) + UNIT_HALF, max(ys) + UNIT_HALF))

    def gap(a, b):  # the room between two boxes, negative where they overlap
        return max(b[0] - a[2], a[0] - b[2], b[1] - a[3], a[1] - b[3])

    bases = [(x + BASE_BOX[0], y + BASE_BOX[1], x + BASE_BOX[2], y + BASE_BOX[3]) for x, y in s]
    armies_gap = min(gap(a, b) for i, a in enumerate(boxes) for b in boxes[i + 1:])
    bases_gap = min(gap(a, b) for a in boxes for b in bases)
    ok = armies_gap > 0 and bases_gap > 0
    print(f"check: {len(s)} armies of {army} ({len(s) * army} units), each {boxes[0][2] - boxes[0][0]} pixels "
          f"across; {armies_gap} pixels between the nearest two, {bases_gap} to the nearest base: "
          f"{'fits' if ok else 'does not fit'}")
    return ok


def terrain() -> tuple[bytes, bytes]:
    """The tiles and the ISOM layer of a map of plain jungle, as the editor draws it."""
    rect = np.zeros((SIDE + 1, SIDE // 2 + 1, 4), np.uint16)
    tiles = np.zeros((SIDE, SIDE), np.uint16)
    m = lattice.IsomMap(rect, tiles, "jungle")
    value = tileset.TERRAIN_TYPE_ISOM["jungle"][JUNGLE]
    for dy in range(m.ih):
        for dx in range(m.iw):
            if m.valid(dx, dy):
                m.stamp(dx, dy, value)
    m.update_tiles(np.ones((m.ih, m.iw), bool))
    # every tile plain jungle: group 8 on even columns, 9 on odd, as the editor pairs them
    groups = m.tiles >> 4
    if not np.all(groups == JUNGLE + (np.arange(SIDE) % 2)[None, :]):
        raise RuntimeError("the tiles are not all plain jungle")
    return m.tiles.astype("<u2").tobytes(), m.rect.astype("<u2").tobytes()


def researched() -> dict:
    """The All Units map's research: every tech researched and every upgrade at its highest
    level, for every player, so that each unit has its spells and a carrier its full hangar.
    A game by the map's settings reads these; a benchmark of the map's armies is a melee
    game, which reads none of them, and gives its computers the same (StressEquip,
    port_bench.cpp)."""
    levels = {name: 3 if n < 16 else 1 for n, name in enumerate(names.UPGRADES) if not name.startswith("unused")}
    techs = {name: 1 for name in names.TECHS if not name.startswith("unused")}
    return {"units": {"global": {}},
            "upgrades": {"global_max": levels, "global_start": levels},
            "techs": {"global_available": techs, "global_researched": techs}}


def document() -> dict:
    s = starts()
    units = []
    for k, (x, y) in enumerate(s):
        units.append({"type": "start_location", "x": x, "y": y, "owner": slot_of(k)})
        for n, (ox, oy) in enumerate(MINERALS):
            units.append({"type": f"mineral_field_{n % 3 + 1}", "x": x + ox, "y": y + oy, "owner": "neutral",
                          "resources": 1500})
        units.append({"type": "vespene_geyser", "x": x + GEYSER[0], "y": y + GEYSER[1], "owner": "neutral",
                      "resources": 5000})
    if PLACED:
        for k, army in enumerate(placed(PLACED)):
            for t, x, y in army:
                units.append({"type": t, "x": x, "y": y, "owner": slot_of(k)})
                if t in HANGAR:
                    units[-1]["hangar"] = HANGAR[t]
    melee = [
        {"players": ["all_players"],
         "conditions": [{"type": "command", "player": "current_player", "unit": "buildings", "comparison": "at_most"}],
         "actions": [{"type": "defeat"}]},
        {"players": ["all_players"],
         "conditions": [{"type": "command", "player": "non_allied_victory_players", "unit": "buildings",
                         "comparison": "at_most"}],
         "actions": [{"type": "victory"}]},
        {"players": ["all_players"], "conditions": [{"type": "elapsed_time"}],
         "actions": [{"type": "set_resources", "player": "current_player", "number": 50, "modifier": 7}]},
    ]
    return {
        "format": "hyperion-map",
        "version": 1,
        "name": NAME,
        "description": (f"Suggested Players: 64\n\nOpen jungle, four teams of 16 starts, a corner each, and an army of "
                        f"{PLACED} units placed beside each" + (", every unit of the three races in it" if OTHER else "") +
                        ", for a benchmark of the map's own armies (engine/tools/stressmap.py --placed)." if PLACED else
                        "Suggested Players: 64\n\nOpen jungle, four teams of 16 starts, a corner each, for the "
                        "benchmark's stress armies that meet at the middle (engine/tools/stressmap.py)." if CORNERS else
                        "Suggested Players: 2-64\n\nOpen jungle, 64 starts on a grid, for the benchmark's stress "
                        "armies (engine/tools/stressmap.py)."),
        "tileset": "jungle",
        "size": [SIDE, SIDE],
        "expansion": False,
        "text_encoding": "cp1252",
        "players": [{"slot": "human", "race": "user_select", "force": 0} for _ in s],
        "neutral": {"slot": "inactive", "race": "neutral"},
        "forces": [{"name": "Players", "flags": ["random_start"]}, {"name": "Force 2"}, {"name": "Force 3"},
                   {"name": "Force 4"}],
        "units": units,
        "doodads": [],
        "locations": [{"id": 64, "left": 0, "top": 0, "right": SIDE * 32, "bottom": SIDE * 32, "name": "Anywhere"}],
        "triggers": melee,
        "unit_properties": [],
        "settings": {"units_classic": {"units": {}}, "upgrades_classic": {}, "techs_classic": {}},
        "availability": researched() if OTHER else {"units": {"global": {}}},
        "sounds": {},
        "editor": {"tiles_same_as_game": True},
    }


def make(out: Path | None = None) -> Path:
    out = out or OUT
    tiles, isom = terrain()
    hx = hxm.HxMap(document(), {"tiles": tiles, "isom": isom, "fog": bytes([0xFF]) * (SIDE * SIDE)})
    out.parent.mkdir(parents=True, exist_ok=True)
    hxm.write(out, hx)
    return out


def main() -> int:
    ap = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    ap.add_argument("--side", type=int, default=512, choices=(512, 1024), help="tiles a side")
    ap.add_argument("--out", type=Path)
    ap.add_argument("--army", type=int, default=250, help="units a computer to check the map for")
    ap.add_argument("--check", action="store_true", help="check the placement only, writing nothing")
    ap.add_argument("--corners", action="store_true", help="four teams of 16 starts, a corner each (side 1024)")
    ap.add_argument("--placed", action="store_true",
                    help="with --corners: the armies written into the map as its own units, for an editor")
    ap.add_argument("--others", type=int, default=0,
                    help="with --placed: how many of an army's units are the races' other units, every one but a worker")
    a = ap.parse_args()
    if a.corners and a.side != 1024:
        ap.error("--corners is the 1024 map's")
    if a.placed and not a.corners:
        ap.error("--placed is the --corners map's")
    if a.others and not a.placed or a.others > a.army:
        ap.error("--others is a part of --placed's army")
    configure(a.side, a.corners, a.army if a.placed else 0, a.others)
    ok = check(footprint(a.army) if a.others else a.army)
    if not a.check:
        print(f"map: {make(a.out or OUT)}")
    return 0 if ok else 1


if __name__ == "__main__":
    sys.exit(main())
