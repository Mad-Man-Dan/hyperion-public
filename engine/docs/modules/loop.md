# The game loop, timing, threads and the state check

## Overview

Hyperion runs 1.17's game on one thread, in 1.17's order, with 1.17's one random generator:
that is what makes a replay play the same game every time. Around that thread the port adds
three things: a clock that says when the next game frame and the next drawn frame are due
and lets the loop rest in between; a pool of worker threads for work that only reads the
game while it stands still between frames; and a hash of the game's state that a Hyperion
replay or save is checked against. This doc covers all three, plus the measuring hooks
(`HYPERION_PERF`, `HYPERION_PROFILE`) and the caches that make large games fast.

## Status

On master since v0.3.6-beta (2026-10-18). The simulation is
unchanged by everything here: the full replay suite stays identical. What changed then:
the check's hash is version 9 (four chains a domain), the pool wakes only the
workers a batch needs, the game thread can be held on the large-cache cores, and the rest
ends as late as the timer allows.

## Key files

| File | What it holds | Key functions |
|---|---|---|
| `src117/lang/gameloop.cpp` | 1.17's loop with the port's hooks marked `// Hyperion` | `RunGameLoop`, `gameloop_update` |
| `src117/port/loop/port_clock.cpp` | the game's clock, the speed multiplier, the rest between frames, Debug Tools' frame timing, the game time a frame counts on the clocks shown | `PortGameTicks`, `PortClockRest`, `PortFrameTiming`, `PortGameSpeedTimesSet`, `PortClockFrameMs` |
| `src117/port/render/port_present.cpp` | when a drawn frame is due (the frame rate setting, the vsync cap) | `PortFrameDue`, `PortFrameDueIn`, `FrameRateHz` |
| `src117/port/loop/port_tick.cpp`, `.h` | the tick thread: the game's frame handed over while the window's thread shows the picture | `PortTickRun`, `PortTickOn`, `PortTickInline`, `PortTickShownTake` |
| `src117/port/loop/port_workers.cpp`, `.h` | the worker pool; the game thread's cores | `PortWorkersFor`, `PortWorkersForInOrder`, `PortWorkersPost`/`Join`, `PortCoresFit`, `PortWorkersCount` |
| `src117/port/loop/port_synchash.cpp`, `h/port_synchash.h` | the state hash, one 64-bit hash a domain | `SyncHashCompute`, `SyncHashTimes`, `SyncHashDump`, `SyncSlotRead` |
| `src117/port/replays/port_hxreplay.cpp` | records hashes while a game is played, compares them on playback | `Check` (every 24 frames) |
| `src117/port/loop/port_vision.cpp` | vision past slot 7, its caches, the fog reads done ahead on workers | `VisionHxSpriteSet`, `ViewHxSpriteSeen`, `AheadMode` |
| `src117/port/loop/port_perf.cpp` | the per-part frame times and the sampling profiler | `PortPerfBegin`/`End`, `PortPerfGameFrame`, `PortPerfLine` |
| `src117/port/loop/port_pools.cpp`, `h/poollimits.h` | the unit, sprite and other pools sized for the game's players | (see the file's head) |

## How it works

### One pass of the loop

`RunGameLoop` (gameloop.cpp) goes round while the game runs. Each pass:

1. Steps the picture's motion and any cutscene, and pumps window messages
   (`RunEvtDispatcher`).
2. Applies a view switch asked for since the last pass (`PortViewApply`).
3. Reads the game's clock (`PortGameTicks`). The scroll keeps 1.17's `GetTickCount` timer so
   the scroll speed matches 1.17.
4. Runs one game frame (`gameloop_update`) when the clock has reached the frame's due time,
   or at once while something wants the game fast: the live channel's fast stepping, a
   benchmark, a trainer seek, a LAN watcher catching up.
5. Runs the UI's per-frame half.
6. Draws (`img_update`, which ends in `PortPresentFrame`). With a frame rate chosen in
   Settings, it draws only when `PortFrameDue` says a frame is due; at 1.17's rate, whenever
   anything changed.
7. If the pass neither ran a frame nor drew, rests (`PortClockRest`) until input arrives or
   the next thing is due.

### The clock

`PortGameTicks` is the game's millisecond clock. By default it reads the performance
counter, so a frame due every 42 ms runs every 42 ms; `HYPERION_FRAME_TIMING=0` uses
classic's `GetTickCount`, which steps every 15.6 ms, for measuring against it. With DLLs
injected (`HYPERION_DLLS`, the replay harness) it is always classic's, because the harness's observer replaces that
timer. `PortGameSpeedTimesSet(n)` runs the clock n times as fast (up to 8) for watching
replays quickly. Only when a frame runs changes, never what it does.

Do not call `GetTickCount` in game-path code of our own: use `PortGameTicks`.

### The rest between frames

`PortClockRest` (Settings' "Rest between frames", `loopRest`, on by default) waits on a
high-resolution waitable timer with `MsgWaitForMultipleObjectsEx`, so window input ends the
wait at once. A slice is 1 ms at most. It ends a margin before what is due, and the loop
spins the rest, because a timer wakes late: about 0.5 ms as a rule on Windows, 1.3 ms at
the worst seen. The margin follows the timer: the latest of its last 256 wakes plus 0.2 ms,
held between 0.5 and 2 ms (`RestMargin`, `RestLate`). A 1v1 at normal speed costs about a
seventh of a core this way, where a loop with no rest costs a whole one. The loop never
rests under the replay harness, so the suites never see the rest. Off Windows it is SDL's timed
wait with a margin of 2 ms, and on Android a plain sleep, as SDL's wait spins there, with a margin of
0.3 ms and slices of up to 4 ms: on a battery the spinning and the wakes cost more than they gain.

### When a frame is drawn

`PortFrameDue` and `PortFrameDueIn` (port_present.cpp) pace drawn frames at Settings' frame
rate. With the GPU presenter and vertical sync on, the rate is capped at the display's
(`FrameRateHz` uses `DisplayHz`), since frames beyond it only queue and arrive later. The
processor may prepare two frames ahead of the graphics card; see `render.md`.

The movement walk lists its units at its start and asks the memory for the records 16 units
on, and for their sprites and paths 8 on (`CUnit::EntityUpdate`): most units stand and take
about 100 ns each, too little to cover a read from memory. The hint changes nothing.

### A still picture on a battery

On Android, with Save power on, a frame that is due is left out when it would show what the last one
did (`PortFrameStill`, port_present.cpp): the game has not stepped, and for a quarter of a second
the pointer, the view, the zoom, the controller, the picture's motion, a match's countdown, a cutscene
and the game's menu have been still. The picture is then drawn once a step, about 24 times a second, and ten times at
least; at the display's rate again as soon as anything moves. `HYPERION_STILL=0` or `1` has it never
or anywhere.

### The tick thread

A frame of a large game takes longer than the display's refresh (about 50 ms at 70,000
units), and SDL gives the swapchain's image and the system's input only on the window's
thread. With the game's frame on that thread nothing was shown and the mouse stood still
until it ended. So while the frames are long the frame is handed to a thread of its own
(`port_tick.cpp`): `gameloop_update` calls `PortTickRun(gameloop_update_game)`, which wakes
the tick thread and waits for it. The frames are long once three pieces handed to
`PortTickRun` have taken 12 ms or more, which leaves no room for a draw within a refresh of
60 Hz, and are short again when 1,500 pieces in a row have taken under 6 ms;
`hyperion_tick.log` says when either happens. `HYPERION_TICK_THREAD=1` hands every frame
over and `0` none. While it waits, the window's thread goes round three
things (`PortPresentAgain`, `port_present.cpp`):

- it pumps the system's input into the message queue and dispatches none of it
  (`WinMsgPumpOnly`), so the window stays the system's and the messages wait, in order, for
  the pass after the frame;
- when a frame is due (`PortFrameDue`, the frame rate setting) it shows the last picture
  again from what the GPU presenter kept of it (`PortGpuFrameAgain`, `render.md`);
- it waits again, a frame's period at most.

The window's thread runs no game code and reads no game state while the frame is out, and
the frame writes nothing the window's thread reads then, so nothing is locked and nothing is
copied: the handoff's return is the only place the two meet. The game is still one thread's
work at a time, in the same order, and its timing is unchanged, since `gameloop_update`
returns when the frame is done. The two steps a game opens with (`gameloop_advance2`) go
the same way, and so do the two walks of the whole game that follow a frame: the finder's
index sync (`FinderIdxSync`) and the state check's hash (`SyncHashCompute`, from
`port_hxreplay.cpp`'s `Check`), which at 70,000 units is a tenth of a second every 24
frames. What the check does with the hash stays on the window's thread.

The thread starts at the first frame handed over and lives for the program. It takes the
floating point settings of the thread that started it and a stack of 8 MB. The game's cores
hold both it and the window's thread (`PortCoresThreadHere`, `PortCoresThreadWindow`): the
fit is asked from the game's frame, so on the tick thread, and the window's thread draws
what that frame left, so on a split-cache processor the two have to share a cache.
`HYPERION_PROFILE` samples the tick thread
while it has the frame and the window's thread otherwise. `hyperion_tick.log` says once
that it started. A fault in a frame there is reported as one on the game's thread
(`PortCrashGameThread`): the report has the replay so far, and the thread keeps room on its
stack for the report of an overflow.

The frames run where they are called, as before, while they are short, in a browser, in a
design build, under the replay harness, in a hidden window, under SDL's renderer, and in a
pass that steps the game as fast as it goes (a benchmark, a seek, a watcher catching up:
`PortTickInline`). `HYPERION_TICK_FORCE=1` hands them over there too, which is how the
replay suite checks that a game on the tick thread is the same game.
`HYPERION_TICK_PAD_MS=<ms>` makes each piece handed over (a frame, its index sync, a check)
take that much longer, so a small game shows what a long frame does; it is ignored under the
harness.

A draw is made between two game frames, on the window's thread, and reads the game, so the
next frame waits for it. A game whose step and draw together take longer than the game's
clock gives a step is late after every frame, and has two ways to go on: draw every frame
and run slower, or leave draws out and keep its speed. The first looks even, since every
frame of the game is seen and they come one after another; the second shows a frame of the
game, then nothing new for two or three, which the eye reads as stutter although the game is
at full speed. So a late game's frame is drawn all the same (`PortTickDrawWaits`) while a
step with its draw takes no more than a quarter over the clock's time for a step, or the draw
no more than 15% of the step: the game runs up to a fifth slower and is shown whole. Past
that, where frames are shown again, a picture is drawn every second frame and the frame
between is followed by the next at once; the picture in between is the one before, shown at
the display's rate with the cursor and the scroll as ever. The step's, the draw's and the
clock's times are each smoothed over some eight frames, and the rule goes back to every frame
only once that fits with a tenth to spare, so the beat does not go to and fro.
`HYPERION_DRAW_SLOW=<per cent>` is the quarter (0 keeps the game's speed first);
`HYPERION_DRAW_WAITS=0` draws after every frame whatever it costs. Measured on the match of
90,000 units at Fastest with a draw of 15 ms after a step of 30: every frame of the game
shown, 22.0 a second of 23.8, the gap between two new pictures 45 ms at the median and 50 for
nine in ten; the rule before it (a draw of 4 ms and more waiting whenever the game was late,
two in a row at most) kept 23.8 and showed 7 to 12 of them a second.

A game that has not stepped is drawn again at the frame rate, for the camera's glide. Such a
draw is left out where the next step is due before a draw as long as the last would end
(`PortTickDrawHolds`): the step would wait for it and start late by up to a draw's length.
The frame rate's turn is kept for the step's own picture. `HYPERION_DRAW_HOLDS=0` draws
there as before; under the harness, whose clock is not the wall's, nothing is left out.

The cursor moves in the frames shown again. Where they are shown (`PortTickShows`) the game
does not draw its cursor into its frame: the overlay draws it last, as it does over a HUD
design (`PortCursorAbove`, `port_hwcursor.cpp`), and a frame shown again puts that one
primitive where the last mouse message taken into the queue will have the cursor once it is
dispatched (`PortCursorAgain`, from `WinMsgMouseLast` and `PortCursorLive`). With Settings'
"Hardware cursor" the system moves it and nothing is drawn. The cursor's art changes at the
next pass, as do the drag box, the placement box and what is under the cursor.
`hyperion_tick.log` counts, every 600 frames shown again, those the cursor and the map moved
in.

The frames shown again take the frame rate's turns (`PortFrameDue`), so when the frame is
back the loop would find none due and, in a game whose frames follow each other with no
rest, would seldom draw the game's new frame at all. A pass whose frame was shown again
(`PortTickShownTake`) therefore draws at once, off the beat, and the beat goes on a period
from that frame (`PortFrameDueRestart`). The frame before it can be late by the time the
draw takes.

Where the frame rate has no limit every pass is due, and the frames shown again would run as
fast as the card presents them, hundreds a second, each the picture before it. They keep the
display's rate there by a due time of their own (`AgainDue`), which a frame of the game shown
starts again, and leave the processor and the card to the frame that is running.

The map scrolls in the frames shown again. The loop steps the scroll once a pass, on a timer
of 10 ms, so a pass as long as its frame gave one step a frame. While a piece is out the
window's thread goes on taking the steps on that timer (`PortViewTickScrollStep`,
`port_view.cpp`), as `scroll_update` takes them: the keys' direction or the screen's edge
under the mouse, the ramp, the speed table's pixels. What that needs of the game is read
before the piece is handed over (`ScrollTickBegin`, `scroll.cpp`: the keys held, the speed
rows, the ramp, the view and its limits), and the edge is found from the mouse as the window
has it (`PortCursorLive`). The steps move a place of the window thread's own; the game's
view takes them when the piece is back (`ScrollTickEnd`, with `cell_scroll_*`), unless the
frame moved the view itself (a trigger's centre view), whose place then stands. The steps go
into the camera's glide like the loop's. Nothing is stepped in a pause, during a trigger's
scroll, a drag of the selection box or of the middle button, or in a window that is not the
active one, as `scroll_update` steps nothing then.

A frame shown again places the map by the camera those steps give (`PortViewTickCamera`):
the last pass's camera, moved by the view's steps since and by the glide. The map it shows
is the map layer the last pass drew, so where frames are shown again (`PortTickShows`) the
GPU's render view is on at zoom 1 too and is drawn `HYPERION_TICK_MARGIN` of the screen's
pixels past the screen on every side (192 unless set, times the zoom; 0 for none, and then
the map waits for the next pass). The view stops at that margin until the next pass. The
picture follows only where the camera is the game's view and no more (not while a unit is
followed, a cutscene or Replay TV aims it, or the zoom moves about the cursor), and not in
HD, whose frame has the map in it; the steps are taken all the same, so the scroll keeps its
speed. A click queued while the map scrolled lands where the view is when it is dispatched,
up to a frame's scroll from what was under the cursor.

Measured again on 2026-11-10 with the simulation's later work, the same game at 65,500 to
76,000 units and Fastest: 27 frames shown a second with the frames on the window's thread
(the gap between two 40 ms at the median), 58 on the tick thread (18 ms, the longest 1% over
26 ms), the game at its full 23.5 frames a second in both (`docs/overhaul/progress.md`, "on
screen", `tools/hxpace.py`).

Measured first on the 64-player stress game at about 63,000 units, on a 60 Hz display, 30
seconds each: with the frames on the window's thread 17 to 19 frames shown a second, the
longest 1% of the gaps between two over 78 to 97 ms; on the tick thread 60 a second, the
longest 1% over 24 ms and the worst 43 ms, every frame of the game drawn, and the game at
17.8 frames a second against 16.7 to 17.9 over four runs without. With the mouse held at the
screen's edge the map moved in 1,056 of 1,061 frames shown, 59 a second, the game at 16
frames a second. On a 64-player suite game whose check takes 11 ms, the worst gap went from
29 ms to 21 ms with the check handed over.

### The worker pool

The game stays on one thread. The pool takes work that only reads the game, or whose writes
leave the same whatever their order:

- the state check's six domains and their parts (`PortWorkersForInOrder`, so the hash
  chain is mixed in order while later parts still run);
- the fog reads done ahead of `CThingy::CalcVisibility` in games of 4,096 units or more, all made before the circle walk, which waits for them: beside it the pool reached only about one read in thirty
  (`PortWorkersPost` then `PortWorkersJoin`). Below that they lose to the plain walk. A game
  of cells has the threads decide the walk instead (`VisionHxCirclesOwed`): which units'
  sprites it would write, so it steps those alone (`docs/overhaul/cells.md`, "the circle
  walk");
- the sight the movement walk stamps for the slots past 7 (`mask.h`): each unit's as it
  crosses a tile, and every unit's at a vision update. `MaskStampHx` keeps each stamp from
  the walk's start, and after the walk and the scanners' they are made on the threads, each
  word of a tile's sets taken away with an atomic AND. A stamp only takes bits away, so in
  any order they leave what they leave one after another. A read of the masks in between
  (`MaskStampHxBeforeRead`, in every reader of `playervision.h`; the stamps read them raw)
  makes the stamps kept so far first. The slots 0 to 7 keep the classic stamp, in the walk:
  its pattern tables hold each call's state. A game of cells is the exception: the sight its
  cells put off (`MaskStampHxLowBegin` to `MaskStampHxLowEnd`, about the put-off steps in
  `CellsWalk`) is kept whole by `MaskStampHxBoth`, the slots 0 to 7 with the rest, and made
  on the threads there, the fog map's word of a tile taken away with an atomic AND as the
  sets' are. At a vision update that is every unit's stamp, which one thread took 25 ms over
  at 70,000 units. `HYPERION_STAMP_CHECK=1` makes them one after another as well and
  compares, the slots 0 to 7 against the classic stamp's own result.

- the movement walk of a game with `HX_OPT_CELLS` (`gameplay.md`, `docs/overhaul/cells.md`):
  the cells of one colour at once, which write only their own units and the map near them.
- the computers' recount of the strength against them in each region
  (`tai_captain_recompute_threats`, once in the 60 frames the captains' round takes). Classic
  walks the units and for each the nations; here the units that count are listed once in
  that order and each nation takes its sums from the list, a nation a thread, into its own
  table. With 64 computers and 70,000 units the walk was 25 ms of that frame.
  `HYPERION_THREATS_CHECK=1` makes classic's walk as well and compares
  (`hyperion_threats_check.log`).
- the regions a computer can reach from one without passing a defended one
  (`tai_captain_flood_reachable_regions`, asked whenever a computer's unit weighs a path).
  Classic swept every region until a sweep changed nothing; a region's first state depends
  only on its own captain, so opening each from a queue ends in the same states, at a third of
  the cost in a game of 64 computers. `HYPERION_REACH_CHECK=1` makes classic's sweeps as well
  and compares (`hyperion_reach_check.log`).

The pool's threads start on first use and sleep on a condition variable. A new batch wakes
only as many as it has items (`Wake(n)`), so a small batch does not wake 15 threads. Its
size is Settings' "Processor threads" (`workerThreads`, 0 Auto: half the processor's
threads, at most 16), or `HYPERION_WORKERS`. With 1, or in the browser, everything runs in
order on the calling thread.

### The game's cores

On a processor whose cores do not share one L3 cache (a Ryzen X3D's two halves, 96 MB and
32 MB), `PortCoresFit` holds the game thread on the larger cache's cores. Settings' "Game's
cores" (`gameCores`): Auto (the default) holds it from 2,000 units and lets go below 1,500;
Large cache always; Any never. The tick thread, the window's and the finder's helpers
(`PortCoresThreadWith`) are held with it, and the pool's workers from their next item after a
change (`g_nCoresChanges`): they read the records the game's thread has just written, and on the
other half would read them from the other cache. `PortPerfGameFrame` counts units every 64 frames and calls
it. On a uniform processor, or off Windows, nothing changes. Large games run 7 to 14% faster
on the 7950X3D; small ones are unchanged. Holding the pool's workers too took the 110,000-unit
match on 16 threads from 54.0 to about 50 ms a frame (`docs/overhaul/progress.md`).

### The state check

`SyncHashCompute` hashes the game a domain at a time (`SYNC_UNITS`, `SYNC_OBJECTS`,
`SYNC_PLAYERS`, `SYNC_MAP`, `SYNC_SPRITES`, `SYNC_AI`), so a mismatch names where the games
went apart. It reads and never writes. Pointers are hashed as what they point at (a unit's
slot, a captain's nation and area), never as addresses, so two runs hash alike wherever the
program was loaded. Records are hashed as runs of their fields in 1.17's form, so a layout
change that keeps the values keeps the hash.

While a Hyperion game is played, `port_hxreplay.cpp` records a hash every 24 frames (a
second at fastest) into the replay; on playback it compares at the same frames. A save
holds the hash of its moment and is checked on load. The version is `SYNC_HASH_VERSION`,
9 since 2026-10-18: each domain's words go to four chains in turn, folded at the end, so one
thread mixes four words side by side. A replay or save with another version still plays,
but is not checked. 1.17's own replays carry no hashes; the replay harness compares them
against the original exe instead (`replays.md`).

Changing what the hash reads, or how, needs a version bump, a note in `h/port_synchash.h`'s
history, and the harness's Hyperion references re-recorded (`replaytest.py hxrecord`).

One thing is hashed differently in a game of cells (`HX_OPT_CELLS`), with no version bump since
no other game's hash changes: a sprite's main image that has ended while another of the
sprite's images plays on (a dying Overlord's burst, for 17 frames) is hashed as gone. Classic
leaves the pointer at the ended image, and the pointer's key is then that of whatever image
took its place in the pool. A game and its replay fill the pool in different orders, because
the local view's own sprites (what a player remembers under the fog) come from it, so the
check failed on a state that was the same. The other games keep the old reading and can fail
that way, on a check that falls within such a death.

### Caches for large games

- The walks' list of the live units (`CUnitUpdate2.cpp`, `s_walk`): made once at a frame's start
  and again only when the used list has changed since, counted by `g_nUsedListChanges`
  (`h/unitlist.h`, bumped by `UnitListNote` and `UnitListDirty`). `DisruptorsUpdate` and the
  movement, circle and quiet walks read it. `HYPERION_WALK_CHECK=1` compares a kept list with the
  live one and logs to `hyperion_walk_check.log`.

- `g_spriteViewSeen` (port_vision.cpp): one byte a sprite saying whether a replay's viewers
  past slot 7 can see it, kept current where the sets change, so the draw asks one byte
  where it used to walk 32. `HYPERION_VIEW_SEEN_CHECK=1` compares it with the full answer.
- The AI domain reuses a captain's hashed stream when it equals the previous captain's but
  for its region, patching the region in (`CaptainsAlike`).
- The pools are sized per game (`port_pools.cpp`): a 1.17 game keeps 1.17's sizes exactly.
  The unit table: a game by Hyperion's rules holds the most, 262,144 (`POOL_UNITS_MAX`); a
  unit limit (`MutatorSet::nUnits`, from `--mutators`, a room or the benchmark) names another
  count, at least 1,700 for each 8 slots. The other pools follow in 1.17's
  proportions (`PoolsForUnits`), and the AI's six with them (`h/aipools.h`). A replay (`UNTS`)
  and a save (`HXUN`) record a table other than the slots', since a save does not read its map
  again. A game past 1.17's limits or table has 25,600 paths, or one a unit past that, where
  1.17 has 1,024 (revision 15); `sai_path_init` makes the pool before `game_init` sizes the
  pools, so `SaiPathPoolForGame` makes it again after `PoolsForGame` when the count differs.
- Storage on 64 bits is for the most, 262,144 units (`gen/wide117.h`, the AI's in
  `port_aipools.cpp`); memory is taken only as a game fills it. A pool's slot index is 4 bytes
  in a save past 65,535 slots (`PoolSaveBytes`), and the snapshots copy each grown pool only
  as far as the game's count (`kSnapGrown`, `PORT_SNAP_KEEP_POOL`).
- The finder's sides (`h/CUnitBounds.h`): beside each entry of `g_pos_sort_x` and
  `g_pos_sort_y`, its unit's extent on the other axis and whether it is the unit's high edge,
  moved with the entries and written again where a unit's coordinates change.
  `get_units_in_rect` and the pathing's contour walks read them instead of the unit's bound
  indices.
- The finder's indices (`h/finderidx.h`): each unit's four indices into the two orderings
  are kept in a table by unit slot, not in the unit at +0x13C, and every reader and writer
  goes through `FinderIdx`. Taking an entry out or putting one in renumbers every entry after
  it; over the table that is one pass, every index in the span moved by one, which is the
  walk's answer while the entries and the indices agree (units outside the finder hold -1).
  `CoordSort` moves each edge past the entries it overtakes in one go (`FinderEdgeMove`)
  rather than a swap at a time, each entry it passes renumbering the one index its side
  record names (`bHigh`), without reading the other. A unit leaving the finder (`RemoveFromFinder`) with a long
  tail after its entries has both of an ordering's entries taken out in one shift and one
  pass, four indices compared at a time, not the two walks' two of each; a short tail keeps
  the walks. A unit coming in (`BeginTracking`) has its four entries put in the same way where
  the orderings are long and in order (`FinderInsertUnit`): a low edge's place is its search's,
  and the high edge's its search's and one more, the low one lying before it. Either is four
  parts that share no memory, an ordering's sides, and its entries with its half of the table
  (`FinderDeletePart`, `FinderInsertPart`). Past 32,768 entries up to three helper threads take
  a part each beside the game's thread (`FinderShiftParts`): a battle's deaths come a few
  hundred microseconds apart, too close for the worker pool's wake, so a helper watches for the
  next for a millisecond after the last and then sleeps until one wakes it. They are held on
  the game's cores (`PortCoresThreadWith`), since the game's thread reads next what they wrote;
  left to Windows on a split-cache processor they gained half as much.
  `HYPERION_FINDER_HELPERS` is their number, 0 for none. A pass over the table stops at the highest slot that has held
  an index since the table was cleared (`g_nFinderSlots`): the slots past it hold -1, and the
  table is the pool's 262,144 slots whatever the game uses. `FinderIdxSync` writes the indices back into the units at the
  end of a frame, before the state check and before a snapshot; a snapshot's restore reads
  them out again (`FinderIdxRebuild`). A save's mark at +0x144 stays in the unit.
- A unit's death clears every reference the units of the two lists hold to it
  (`RemoveTargetReferences`). Past 4,096 unit slots only the units that may hold one are
  visited: an index keeps, for each unit, which fields of which units and which queued orders
  refer to it (`port_unitrefs.cpp`). The ten fields a death clears are of a type that tells the
  index of each write (`h/unitrefs.h`, `UnitRef`), whose deleted copy makes the compiler find a
  write that would pass it by. Every arm of a union that holds a unit in one of those fields is
  of that type: at +0xC0 a fighter's carrier, a worker's powerup and a building's add-on were
  plain pointers until 2026-11-11, and a dying carrier's fighters were then not visited. An order is listed by `AllocOrder` and taken out by `FreeOrder`;
  its unit is the one whose queue's head or tail `CLink`'s primitives were last handed with it,
  and an order whose queue was not seen sends the death to the walks. The index is read again
  from the units and their queues after a load or a save, a snapshot or the pools' clearing, as
  the table by slot saying which list each unit is in (`h/unitlist.h`) is. A value written another way (a memset, a byte arm of a union) only
  leaves the index wider, and each unit it names is tested as the walks test it. A unit's
  change touches only it and its turret, so their order does not matter but for the queued
  orders given back to the pool; with more than one unit giving orders back the walks go as
  before. A unit that goes out of some players' sight (a cloak or a burrow with no detector by
  it) has the same done for those players' units alone (`RemoveTargetReferencesForPlayers`,
  from `CloakUpdate`); classic walks every unit of each such player, which with arbiters over
  armies of 90,000 was a third of a frame, and past 4,096 slots the index's units are tested
  for their player instead, unless one of them would give an order back, when the walk goes as
  before. `HYPERION_REFS_CHECK=1` compares the units with the walks', in
  `hyperion_refs_check.log`; `HYPERION_REFS_SCAN=1` finds them by reading every slot on the
  worker threads instead; `HYPERION_REFS_WALK=1` keeps the walks.
- The finder's grid: the same units by their top left corner, in two layers: those up to
  48 pixels a side in squares of 64, the larger in squares of 128. A query reaches back by
  the widest and tallest unit of each layer, so a crowd's queries are not grown by a
  building's width; every query filters its units exactly, so the layers change only its cost. `get_units_in_rect` answers a walk of more than 96 entries from it
  (`FinderGridRect`), sorting the units it keeps by the entry the walk would meet each at
  first, so the list is the walk's (the keys are distinct, so a radix sort of 8 bits a pass,
  `FinderKeptSort`, gives the one order). While `g_pFindEnemiesOf` is set it leaves out the
  units that unit is no enemy of. The attack-target survey (`SurveyTargets`, for
  `FindAttackTarget` and `sub_431B70`) makes no list: its filter (`sub_432280`) changes
  nothing and files a unit by a score of its own (`SurveyBucket`), each bucket keeping the
  first 16 the walk meets, so it takes the box's enemies from the grid in no order
  (`FinderGridRectEach`), scores each, and files each bucket with its 16 of the least keys
  (`FinderWalkKey`), in their order; when no y entry is in the box it files none, as the walk
  finds none (`FinderRowsMeet`). It walks only the squares of the units reaching into the
  searcher's box widened by its range and 8 pixels (`FinderGridRectEachClip`): the filter
  files a unit only within that range of the box, a gap `IsWithinTargetRange` measures with
  `veclen`, which is never less than the larger of its two differences; near the map's edge,
  where the box's two-byte sums wrap, it walks them all. Each square keeps its units' owners,
  folded to 64 bits (`FinderOwnersOf`), and the walk passes over a square with none the
  searcher is an enemy of, the neutral slot always walked, since its units ask their sprite's
  creator; an owner a unit leaves stays in the square until one of its units leaves it, and
  `CUnit::SetPlayer` adds the new one (`FinderGridOwner`). `HYPERION_SURVEY_CHECK=1` runs the
  game's own search beside it and compares the buckets.
  Likewise `g_nFindPlayer` keeps one player's units, for the AI's call to the allies of a unit
  attacked (`tai_call_allies_on_attacker`), whose loop passes the others over first, and
  `get_units_in_region` keeps its region's units in the search, which its own loop keeps.
  `g_pFindFoesOf` keeps the units that are an enemy of one unit, and `g_dwFindFlags` those with
  one of some bits of `dwFlags`: the AI's sweeps for attackers of a unit that cannot fight
  back (`CallAttackersSweep`, 640 and 1,280 pixels round it, `TAI_Captain.cpp`) set them, as
  the sweep's callback passes over, with nothing done, a unit that is no enemy and, in the far
  sweep or round a unit under a disruption web (flag 0x8000, written once a frame by
  `DisruptorsUpdate`), one on the ground. Where a filter names owners the grid passes over the squares none
  of them is in and the units of the others before it reads them or sorts them
  (`finder_owners_t`, `FindOwners`): a battle's box holds four teams' units and the caller
  wants one player's or one side's. Each unit's next in its square and its owner are kept
  again in 8 bytes a unit (`finder_link_t`, written wherever the record's are), so a walk
  that passes most of a square's units over follows those and reads the 36-byte record of a
  unit it keeps. A hit unit with no AI record calls its owner's units within 96 pixels
  (`CUnit::OnDamaged`), and that search names the owner too. The filter is still asked of
  each unit kept, and
  `HYPERION_FIND_CHECK=1` makes the list from every owner's units as well and logs a
  difference. In an EUD game the grid passes over nothing by owner, since a trigger may write
  a unit's owner and the grid would hold it as it was until the unit next moved. `get_units_in_rect` finds where its walk of the y ordering would end by a
  search of the ordering, which is in order, where it stepped to it: a sweep's band across
  the whole map's width is thousands of entries. An
  attacked unit's two threat sums of a region (`tai_get_total_threats_region`) take one search
  for both, its units taken from the grid as it meets them with no list made or sorted
  (`FinderRegionEach`, `FinderGridRectEach`): the sums change nothing and need no order, and
  the stamp count moves on as the two searches would move it (`FinderSearchSkipped`);
  `HYPERION_AI_CHECK=1` makes both ways and logs the count checked and any difference to
  `hyperion_ai_check.log`. The sums are of the player's enemies, so the walk is given the
  player and passes over the others by their owner (`FinderRegionEach`'s `nEnemiesOf`). A
  region's box is larger than the region, so each square of the grid keeps the regions its
  units' positions can lie in (`FinderGridRegionEach`, `FinderRegionTag`): a unit's position
  is in its box, so those of a square's units lie from the square's corner to its far side and
  the layer's widest and tallest box past it, and the square's regions are those of the map's
  tiles under those pixels (`GetRegionsOfRect`, a split tile giving its two), made when first
  asked for. A square with none of them the region is passed over, in one that lies whole in
  the region no unit's region is looked up, and an edge square, which takes what lies past the
  grid, holds any. They are made again when a layer's widest or tallest box grows and when the
  regions' map is written (its build, a load; `FinderRegionTagsForget`);
  `HYPERION_REGION_PLAIN=1` walks the box and looks every unit's region up. A unit's two
  strengths, which the sum takes the greater of, are made in one pass over what they share
  (`ComputeUnitStrengths`). The pathing's contour walks (`sai_Contours.cpp`,
  `ContourEntries`) take their entries from it too (`FinderGridEdges`), where none of the
  16-bit sums their checks make can wrap; a scan's four walks walk the squares once between
  them (`FinderGridEdgesSet`), each taking the units of its own squares, so each has the set
  `FinderGridEdges` gives it. `find_units_in_rect`, the search collision and the
  AI's threat searches use, answers its walks of more than 192 entries from it
  (`FinderGridEntries`): the units with an entry in each of its two spans, by index, in the
  order of the first in the x span. Its walks also mark every unit of the x span 0, which
  the grid does not; those marks are read only against `g_find_flag`'s count, which passes
  every mark left once it is 3, so the grid answers from its third call on.
  `CUnit::GetUnitsInRectangle`, which the path's scout (`PathScoutPath`, through `GetCollidingUnits`)
  calls for the units near a mover, walks out from the unit's four entries; past 96 entries
  between them (a column of a crowd reaches over the map's whole height) it is answered from
  the grid (`FinderGridAround`): the units near enough, each once for every entry of its own a
  walk passes, sorted by walk and index as the walks meet them. The walks' limits are
  two-byte numbers and wrap near a 32,768-pixel edge, ending a walk at once; the grid tests
  with the same wrapped limits and gathers its squares from the unwrapped ones.
  `HYPERION_FINDER_CHECK=1` checks all of it against the walks and the units.
- The map's contour lists in rows (`sai_Contours.cpp`, `ContourRowsWalk`). The
  local path search's `sub_488600` walks each of the four lists, which hold the contours of
  the map's whole width or height, from `find_contour`'s binary search over every contour in
  a band as wide as its scan box, for the few that reach across the box. The lists are the
  map's and the game does not change them (`g_nContourLists` counts the times they are
  made, read from a save or freed, and the rows are made again after). Their rows give the
  first row at each coordinate, the cells of 32 pixels each row's contours cover and, for
  each contour, the furthest end of those up to it in its row. A walk passes a row with no
  cell in the span a kept contour must meet for any of the unit's origins, enters the others
  at the first contour that can reach the box and leaves at the first past it, testing those
  between as the walk does, in its order. `HYPERION_FINDER_CHECK=1` walks as well and compares the contours kept.
- The local search's entries by their point (`sai_PathFindLocal.cpp`,
  `LocalPointSlot`). `LocalPathSearch` looked each contour mark's point up by walking its entries
  so far, every mark against every entry, up to 1,000 on a large map. No two entries past
  the first have the same point, so a table of their points, filled as each is made, gives
  the walk's entry. `HYPERION_FINDER_CHECK=1` walks as well and compares.
- The local search's strips from the last point's (`sai_PathFindUtil.cpp`,
  `BinsEdge`). `sub_4930B0` and `sub_492DE0` find the strip of the bins' table that holds a
  point by stepping from the first edge, up to 128. A search's points are near each other, so
  the steps start from the strip the last point was in, while the edges are in order:
  `ResetBins` says they are and a split writing one out of order with its neighbours says they
  are not. `HYPERION_FINDER_CHECK=1` walks as well and compares.
- The captains' unit slots (`TAI_Captain.cpp`, `CaptainSlotsMark`). A unit's removal
  cleared it from the four unit slots of every area of every computer's; a set for each
  nation of the areas whose slots may hold a unit, marked in the four places that store one,
  lets it walk those alone. The tables made, read, grown or freed, or a snapshot restored
  (`CaptainSlotsForget`), have the next removal walk them all and make the set again.
  `HYPERION_FINDER_CHECK=1` looks at every area for a unit the set leaves out.
- The nearest-unit search (`sub_442D90`, `find.cpp`) walks the two orderings out from a point,
  four scans an entry each a turn, and asks the caller's filter of every unit in the
  rectangle; a scan ends at the first unit whose own position is past its edge of the
  rectangle, and the rectangle is drawn in about the nearest unit taken. Its entries are in
  the order of the boxes' edges across the whole map, so a search of 1,024 pixels round a unit
  walks every unit in two bands of the map: 37,000 entries for a dark archon's feedback target
  in a battle of 80,000 units, 20 to 30 times a frame. A filter whose first test is of the
  unit's type names that class (`h/findclass.h`, a byte a unit slot, written where a type is:
  `FIND_CLASS_CASTER` for `AIFindPsyFeedbackTarget`), and past 4,096 unit slots, in a game
  with no EUD triggers, the search is made from the class's units alone (`NearestOfClass`).
  The class's units are kept by where they are, in cells of 256 pixels by the corner the
  finder's grid files them by (`FindClassFiled` from `FinderGridPut`, `FindClassTaken` from
  `RemoveFromFinder`; a cell's list is held while written, since the cells' walk files units
  from its threads). Those near the rectangle, 200 of them where a search of every slot read
  20,000, have their entries marked in a bitmap of each ordering; the scans go from marked
  entry to marked entry, the earliest turn first (a turn is an entry's index less the scan's
  first), and test each unit as the walk does. Whether a scan ended before a marked entry is
  looked for only among the entries it passed that lie within the widest box of the
  rectangle's edge, each entry's box's extent beside it (`finder_side_t::nWide`) saying
  whether its unit can be past the edge, and when the rectangle is drawn in the entries each
  scan had passed are looked at as it stood. The answer is the walk's own, its ties and its
  early ends with it. `HYPERION_FIND_CLASS=1` or `0` says
  so for any game, and `HYPERION_FIND_CHECK=1` walks as classic does as well and logs a
  difference (`=<n>` for one search in n). Two more searches are made so. A unit hit by a cloaked attacker looks for the
  nearest enemy arbiter over the whole map (`ai_find_nearest_enemy_type`,
  `FIND_CLASS_ARBITER`, `FindNearestOfClassOnMap`). A corsair looking for a place for its web
  (`AIFindDisruptorTarget`) takes a ground unit within 256 pixels of it or one of four kinds
  of defence building (`FIND_CLASS_AIR_DEFENCE`), and in most searches there is none: the
  search names the class and the distance (`nAlso`), the units that near are taken from the
  grid and asked the filter ahead, and with none to mark it ends at once. In a battle of
  110,000 units with every tech researched the walk for it was four fifths of a frame of
  250 ms. A medic's search for a unit to restore, once some unit of its player is under an
  effect, asks its own player's units in the rectangle the same way (`FIND_ALSO_RECT` and
  the owner, the grid passing over the other owners' squares): the walk for it was a sixth
  of a later frame, when the medics reach the battle.
- A medic's searches for a unit to restore (`AIFindCureTarget`, `AIFindParasiteCureTarget`)
  first look down its player's list for a unit under an effect; with none, neither
  search can find anything and both filters only read, so the walk is left out.
  `HYPERION_FIND_CHECK=1` walks anyway and logs a difference.

Each of these gives 1.17's answer to the bit, so the replay suite is their gate; their checks
were run over the full suite, hxsuite and the 64-player bench.

## Measuring

- `HYPERION_PERF=1` writes `hyperion_perf.log` once a second: frames shown, game frames, and
  ms per game frame for each part (`PERF_EVENTS` to `PERF_DRAW`), plus in a Hyperion replay
  each check's wait and each domain's ms and words.
- `HYPERION_PROFILE=1` samples the game thread about once a ms and writes
  `hyperion_profile.log` every 10 s, named from `Hyperion.pdb` beside the exe, with each
  function's share alone and with what it calls.
- `HYPERION_SYNC_SERIAL=1` runs the check's parts one after another on the game thread, so
  the profile shows each one's own cost.
- `engine/tools/hxbench.py` runs builds and settings against each other and appends to
  `engine/testrun/bench/results.jsonl` (`tools.md`).

## Settings and environment variables

| Name | Effect |
|---|---|
| `HYPERION_FRAME_TIMING=0` | the game's frames by classic's 15.6 ms timer, for measuring; even on the precise counter without it |
| Settings "Rest between frames" (`loopRest`), `HYPERION_LOOP_REST=0/1` | the loop rests between frames (default on) |
| `HYPERION_LOOP_MARGIN_US=<us>` | fixes the rest's margin, for measuring |
| Settings "Processor threads" (`workerThreads`), `HYPERION_WORKERS=<n>` | the pool's threads, the caller included |
| Settings "Game's cores" (`gameCores`), `HYPERION_CORES=cache/other/any` | where the game thread runs on a split-cache processor |
| `HYPERION_TICK_THREAD=1`, `=0` | the game's frames on the tick thread always, the picture shown again while one runs; never. Not set: while the frames are long |
| `HYPERION_TICK_FORCE=1` | with `=1`: also under the harness, in a hidden window and in fast passes, for testing |
| `HYPERION_TICK_PAD_MS=<ms>` | with it: each piece handed over takes that much longer |
| `HYPERION_DRAW_WAITS=0` | with `=0`: a draw after every game frame, however late the game is |
| `HYPERION_DRAW_SLOW=<per cent>` | with it: how much longer than the clock's step a step with its draw may take before a late game's draws wait (25) |
| `HYPERION_DRAW_HOLDS=0` | with `=0`: a game that has not stepped is drawn again even where the next step would wait for the draw |
| `HYPERION_TICK_MARGIN=<pixels>` | with it: how far past the screen the map layer is drawn for the scroll meanwhile (192; 0 for none) |
| `HYPERION_VISION_AHEAD=0` | no fog reads ahead |
| `HYPERION_VISION_AHEAD_FEWEST=<units>` | the unit count the reads ahead start at (4,096) |
| `HYPERION_VISION_AHEAD_CHECK=1` | compares every read ahead with the plain walk |
| `HYPERION_VIEW_SEEN_CHECK=1` | compares the sprite-seen byte with the full answer, logs to `hyperion_view_seen.log` |
| `HYPERION_WALK_CHECK=1` | compares each kept walks' list with the live units' list, logs to `hyperion_walk_check.log` |
| `HYPERION_SYNC_SERIAL=1` | the check's parts in order on the game thread |
| `HYPERION_SYNC_CAPTAINS_WALK=1` | turns the captains' reuse off |
| `HYPERION_PERF=1`, `HYPERION_PROFILE=1` | the logs above |

## Gotchas

- Anything run on a worker must only read game state, and only between frames. A worker
  that writes, or reads during `gameloop_update`, breaks determinism in a way the suite
  may only catch much later.
- Do not use `GetTickCount` on the game path; `PortGameTicks` is the game's clock.
- A drawing thread is not possible with SDL's GPU API: it hands out the swapchain image only
  on the window's thread. The tick thread is the other way round: the game's frame leaves
  the window's thread, which goes on presenting.
- While a frame is on the tick thread (`PortTickRunning`), the window's thread must not run
  game code or read game state: no `PortPresentFrame`, no message dispatch, no overlay
  layer's draw, no `PortHudGet`. What it shows comes from what the last pass kept.
- A thread-local in the game's path has to be a cache that proves itself, or scratch filled
  before it is read: the frames run on the tick thread, and the commands, the triggers and
  the draw on the window's.
- Gains from threads are easy to mismeasure on a busy machine. Compare builds by
  alternating runs, several each, and keep each build in `testrun/bench/builds/`.
- Hash changes invalidate the recorded Hyperion references: keep the old ones aside before
  re-recording, and confirm with hxsuite that every replay still plays its game.

## Open items

- How evenly frames reach the display on a quiet machine, with the adaptive margin.
- Measurements on the ARM board and the Linux machine.
- Further multi-core candidates are ranked but not built.

## Further reading

- `../hyperion-exe.md`: every environment variable of the program.
- `replays.md`, `render.md`, `tools.md`: the modules this one feeds.
