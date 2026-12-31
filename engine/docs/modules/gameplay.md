# gameplay: starting games, players, computers, triggers, the trainer and keys

What the port adds around 1.17's simulation so a game can be played: the ways a game is
started, the player slots past 1.17's eight, the boundary the engine reaches the computer
player through, the trigger actions run outside a trigger, the trainer's sessions and tape,
the keys, and the pool and map limits raised past 1.17's. The simulation itself is
`src117/lang/`, the reconstructed C++; everything here is in `src117/port/` and in the
headers that name the new limits. Nothing in this area replaces a rule of 1.17's: a game that
stays inside 1.17's limits and picks no Hyperion option plays as 1.17 does, to the frame, and
the replay suite is the gate for that (`../replay-test.md`).

## Status

All of it is on master and built: the launches (`port_launch.cpp`); players past eight, up to
64, with their tables, colours, saves and replays (`../maps.md`); pools sized per
game and unit ids past 2,047 (stage C); triggers that name the slots past 11
(simulation revision 10); the computer player's boundary and the levels Classic to
Cheater (stages B and C); the trainer; hotkeys K1 to K3
with Hyperion's own function keys; handicaps, StarCraft II's, in skirmishes and
rooms; mutators, one set for every player; and
a skirmish of computers watched, the player's own seat a computer's (v0.6.14-beta).
Not built: the computer's play styles, so `AI_STYLES` has one entry.

## Limits today

| What | 1.17 | Hyperion |
|---|---|---|
| players | 8 in the lobby; 12 slots (8 to 10 a map's own, 11 neutral) | 64 players in slots 0 to 10 and 12 to 64, 65 slots in all (`PLAYERS_MAX`, `PLAYER_SLOTS_MAX`, `src117/h/playerlimits.h`) |
| units | 1,700; a unit id holds its index in 11 bits, so 2,047 | 1,700 times k, k the players over 8 rounded up and at most 8, so 13,600; past 2,047 units the id's index is 24 bits (`POOL_UNITS_117`, `UNIT_ID_SHIFT_WIDE`, `src117/h/poollimits.h`) |
| sprites | 2,500 | 2,500 k, so 20,000. Images 5,000 k, bullets 100 k, thingies 500 k a pool, orders 2,000 k |
| map tiles | 256 a side | up to `MAP_SIDE_MAX`, 1,024 a side, which `maphdr.cpp` refuses above; 512 is as far as the pathing is tuned and tested, by the decision of 2026-10-15 |
| triggers | one trigger list a player, eight of them; a trigger's player codes 0 to 26 | one list a slot, 65 of them (`sgTriggers` is a player table of 8 in `victory.cpp`); the codes 0 to 26 keep their meaning and a slot from 12 up is named `0x100 + slot` (`TRIG_HX_CODE`, `src117/h/TrigEnum.h`) |

A game on a 1.17 map with no player past 7 keeps 1.17's sizes exactly. The sizes are not
recorded: they follow from the map's slots and the simulation revision, which both a save and
a replay carry (`src117/h/hxsim.h`).

## Key files

| File | What it holds | Key functions |
|---|---|---|
| `../../src117/port/gameplay/port_launch.cpp` | every way into a game without the menus, each modelled on the menu steps it stands for, and the skirmish set-up's choices | `PortLaunch`, `LaunchReplay`, `LaunchMap`, `LaunchScenario`, `LaunchLoad`, `PortLaunchSkirmishGame`, `PortLaunchSkirmishChoices`, `PortLaunchTrainer`, `PortLaunchBench`, `PortLaunchMapFile`, `PortLaunchCanvas` |
| `../../src117/port/gameplay/port_watchgame.cpp`, `port_watchgame.h` | a skirmish watched: the game made, its replay played with the whole map shown at the speed chosen, and its end | `PortWatchBegin`, `PortWatchMaking`, `PortWatchPatchHeader`, `PortWatchFrame`, `PortWatchAfterGame`, `PortWatchLaunch`, `PortWatchReplayStarts`, `PortWatchLive` |
| `../../src117/port/gameplay/port_session.cpp`, `port_session.h` | the session: the choices a single-player game is launched with, kept from the launch until the game is left | `PortSession`, `Session`, `SessionClear`, `SessionAfterGame` |
| `../../src117/port/gameplay/port_players.cpp` | the slots past 1.17's: the flag, a map's `HXPL` and `HXRG` sections, the computers past seven, colours, the save of the extra table entries | `PlayersMapBegin`, `PlayersMapHxpl`, `PlayersMapHxrg`, `PlayersMapSlotCount`, `PlayersExtraComputers`, `PlayersSeatNote`, `PlayersSeatedComputer`, `PlayersChooseColour`, `PlayersChooseColourRgb`, `PlayersColourRamp`, `PlayersColorsApply`, `PlayerTablesSave`, `PlayerTablesLoad` |
| `../../src117/h/playerlimits.h` | the slot counts and the player table templates: 1.17's entries at the global's own address, the new slots' beside them | `PlayerSlots`, `PlayerLobbySlots`, `PlayerIsLobby`, `PlayerTable`, `PlayerGrid`, `PlayerMatrix` |
| `../../src117/port/gameplay/port_teams.cpp`, `port_teams.h` | the teams and start locations a set-up chooses, the alliances they make, and the team layouts and names the set-up screens offer | `TeamsChoose`, `TeamsChooseList`, `TeamsChooseStart`, `TeamsSeat`, `TeamsAlliances`, `TeamsStartFor`, `TeamsLayouts`, `TeamsShades`, `TeamsAdd` |
| `../../src117/port/gameplay/port_score.cpp`, `port_score.h`, `port_scoregame.h` | the score of a game for the score screen: who played and the four tabs' numbers, kept as the game ends, with the time each player went out; the screen's rank and count-up rules; stand-in games for checks | `PortScoreGameStart`, `PortScoreFrame`, `PortScoreLeft`, `PortScoreGameEnd`, `ScoreRead`, `ScoreStandIn`, `ScoreBefore`, `ScoreScaleOf`, `ScoreStep` |
| `../../src117/port/gameplay/port_ai.cpp`, `port_ai.h` | the computer player's boundary and the levels as knobs on 1.17's AI | `AiChoose`, `AiSeat`, `AiForGame`, `AiFrame`, `AiVisionRefresh`, `AiThinkFrames`, `AiScriptWait`, `AiAttackCount`, `AiAttackAllowed`, `AiWorkerTarget`, `AiHarvestExtra`, `AiProfilesSave` |
| `../../src117/port/gameplay/port_handicap.cpp`, `port_handicap.h`, `../../src117/h/handicap.h` | the players' handicaps: the choices, a launch's and a room's, the game's percent a slot, and the maximums the game's code asks for | `HandicapChoose`, `HandicapChooseList`, `HandicapChooseNet`, `HandicapForGame`, `HandicapLife`, `HandicapShields`, `HandicapOwnerChanged`, `HandicapsSave` |
| `../../src117/port/gameplay/port_mutators.cpp`, `port_mutators.h`, `../../src117/h/mutators.h` | the game's mutators: the choices and presets the set-up lists, a launch's, `--mutators` and a room's, the game's set, and the values the game's code asks for | `MutatorsChoose`, `MutatorsChooseList`, `MutatorsChooseNet`, `MutatorsForGame`, `MutatorResource`, `MutatorEndless`, `MutatorFoodMade`, `MutatorSupplyCap`, `MutatorWorkers`, `MutatorStartResources`, `MutatorsSave`, `MutatorsJson` |
| `../../src117/port/gameplay/port_richbases.cpp`, `port_richbases.h` | rich bases, the tenth mutator: the map's read into bases, mains, naturals and walking distances, the roll, the units that turned rich and the loads from them, the replay's record and the save's, and the look each gets | `RichBasesMapLoaded`, `RichBasesFrame`, `RichBasesResource`, `RichBasesCarry`, `RichBasesRecord`, `RichBasesRecorded`, `RichBasesSave`, `RichBasesLoad`, `RichBasesTable`, `MutatorTripOf`, `MutatorCarryOf` |
| `../../src117/port/gameplay/port_trigrun.cpp`, `port_trigrun.h` | 1.17's trigger actions run outside a trigger, through two scratch locations | `PortTrigCreate`, `PortTrigOrderNear`, `PortTrigOrderId`, `PortTrigRemoveAll`, `PortTrigRemoveId`, `PortTrigTransmission`, `PortTrigScratch`, `PortTrigUnit` |
| `../../src117/port/gameplay/port_eud.cpp`, `port_eud.h`, `../../src117/gen/eud_code116.inc` | EUD maps, played as StarCraft: Remastered plays them: the load-time test, the death counts through a map of 1.16.1's addresses onto Hyperion's data, the trigger lists and string section at 1.16.1 addresses, the pools a map's unlimiter grows, the command cards a map points at its own buttons; the 1.16.1-to-1.17 function pairs (`../../tools/eud_code116.py`) | `EudMapTrigger`, `EudMapTriggersRead`, `EudGameStart`, `EudDeaths`, `EudSetDeaths`, `EudRead`, `EudWrite`, `EudTriggersFirst`, `EudTriggerNext`, `EudTriggersDone`, `EudSavesBlocked` |
| `../../src117/port/gameplay/port_cutscene.cpp`, `port_cutscene.h` | cutscenes scripted over the live channel: steps run in turn on the motion's clock, moving the camera, the zoom, the picture and units (through `port_trigrun.cpp`); the player's input is held while one plays, and Escape ends it | `PortCutscenePlay`, `PortCutsceneTick`, `PortCutsceneAim`, `PortCutsceneStop` |
| `../../src117/port/gameplay/port_trainer.cpp`, `port_trainer.h` | a session's lines, the playhead, the seeks, the figures a game second, the marks, the state checks and the saved `.hxtrain` | `PortTrainerGameStart`, `PortTrainerFeed`, `PortTrainerCommand`, `PortTrainerFrameEnd`, `PortTrainerRetry`, `PortTrainerBranch`, `PortTrainerScrub`, `PortTrainerGoOn`, `PortTrainerLeave`, `PortTrainerFromMenus` |
| `../../src117/port/gameplay/port_trainerview.cpp` | the trainer's screen: the playing strip, the Tape, the sheet and the lane figures | `PortTrainerViewShown`, `PortTrainerViewKeyAs`, `PortTrainerViewTape`; a layer over the game (`render.md`) |
| `../../src117/port/gameplay/port_groupattack.cpp`, `port_groupattack.h` | the group attack: its command, the lists of targets, each unit's choice from its list, the save and the hash | `send_net_cmd_GroupAttack`, `recv_net_cmd_GroupAttack`, `GroupAttackFrame`, `GroupAttackCommand`, `GroupAttackHolds` |
| `../../src117/port/gameplay/port_controls.cpp` | the player's scheme: every action's keys, the ready-made schemes, the profile's `hotkeys.json`, the keys in a game, the command buttons' keys over every card | `PortControls`, `PortControlsReady`, `PortControlsSet`, `PortControlsMsg`, `PortControlsScroll`, `PortCardKeys`, `PortCards` |
| `../../src117/port/gameplay/port_pad.cpp`, `port_pad.h` | a controller: the player's scheme and its file, the ready-made ones, the buttons' rules, the sticks, what each press does | `PortPadScheme`, `PortPadReady`, `PortPadSet`, `PortPadStep`, `PortPadMsg`, `PortPadPan` |
| `../../src117/port/gameplay/port_padview.cpp` | what a controller shows over a game: the wheel of orders, the lit command button, the sweep's ring, the list of the buttons | a layer over the game (`render.md`) |
| `../../src117/port/gameplay/port_touch.cpp`, `port_touch.h` | fingers on the main screen: what is a tap, a drag or two fingers, and the tiles' presses | `PortTouchEvent`, `PortTouchStep`, `Tap`, `Press`, `Lay` |
| `../../src117/port/gameplay/port_touchset.cpp`, `port_touchset.h` | the four ways to play, what each touch does, the feel, the saved setups and their codes, `touch.json` | `PortTouchNow`, `PortTouchSave`, `PortTouchLayoutNow`, `PortTouchCode`, `PortTouchFromCode` |
| `../../src117/port/gameplay/port_touchlay.cpp`, `port_touchlay.h` | the touch HUD's layout: its parts, their places and sizes, the ready-made ones, and the HUD design made from it | `PortTouchReady`, `PortTouchPlate`, `PortTouchCell`, `PortTouchCovers`, `PortTouchHudText` |
| `../../src117/port/gameplay/port_ways.cpp`, `port_ways.h` | the lines of rally points and patrols (`render.md`, "Rally points and patrols") | `PortWaysDraw`, `PortWaysOnMinimap` |
| `../../src117/port/gameplay/port_touchdraw.cpp`, `port_touchdraw.h` | what is on its plates, in a game and in Settings' picture | `PortTouchPaint` |
| `../../src117/port/gameplay/port_hotkeys.cpp` | the command card's keys and classic's accelerators as the scheme has them | `PortHotkeysLoad`, `PortCardKey`, `PortCardTooltip`, `PortAccelRemap` |
| `../../src117/port/gameplay/port_keys.cpp` | the keys of Hyperion's own functions, read from the scheme | `PortHotkey`, `PortHotkeyHeld`, `PortHotkeyName` |
| `../../src117/port/loop/port_pools.cpp`, `../../src117/h/poollimits.h` | the pool sizes and the position width for the game being played | `PoolsForGame`, `PoolsWideIds`, `g_pools`, `g_posShift` |

Three files sit beside these but belong elsewhere: `port_veclen.cpp`, the simulation's integer
distance; `port_names.cpp`, which names the port's drawing and distance bodies for the game's
C++; and `port_pathstats.cpp`, the pathing's counters for the live channel and `pathbench`.

## How it works

### A skirmish, from the front end down to the game loop

`StartGame` on the skirmish screen (`port_front_skirmish.cpp`) does what Play Custom's Ok
does. It takes the set-up as a `SkirmishGame` record (`SkirmishRecord`), calls 1.17's
`CreateNewGame` with the map and the game type's key, and makes the record's choices with
`PortLaunchSkirmishChoices` (`port_launch.cpp`), which a trainer session's game
(`PortLaunchSkirmishGame`) makes the same way: `TeamsChoose` a team a row, `AiChoose` a level
a row, `TeamsChooseStart` a start location a row, `PlayersChooseColour` or
`PlayersChooseColourRgb` a colour, `ModRaceChoose` and `ModRaceChooseComputer` a mod's race,
`PlayersSetExtraComputers` the computers past seven, and `RulesChooseNext` the rules. Each
owner writes its choice into the session (below). Beside them `byte_526546_g` and
`byte_526547_g` take the races Play Custom keeps, the local player's and up to seven
computers'. A row is 0 for the person and `1 + k` for the k-th computer, the same numbering
everywhere in this area.

The menus then set game mode 1, `RunGame` makes the game, and `SinglePlayerMeleeInitGame`
(`game.cpp`) seats it: `PlayersSeatsBegin`, `seat_computer_player` for each of 1.17's seven
and once more for each `PlayersExtraComputers`, then `TeamsSeat` and `AiSeat`, which hand the
rows' choices to the seated slots. `game_init` then runs `RulesForGame`, `TeamsAlliances`,
`ModRacesForGame`, `AiForGame` and `PoolsForGame` in that order, before any pool is built, so
the rules and the sizes are settled before the first object exists.

`PortLaunch` is the same thing without menus. It runs once from `RunGlues` (`glues.cpp`) with
the options `port_paths.cpp` pulled out of the command line: `--replay`, `--map` with
`--race`, `--computers`, `--computer-race`, `--teams`, `--starts`, `--ai-levels`, `--rules`
and `--ums`, `--load`, or `--canvas`. The replay suite starts its Hyperion runs this way so a
run waits on no menu. The other entry points in the table above serve the front end, the
benchmark, the trainer and the live channel; every one of them ends in `LaunchDone`, which
either sets game mode 1 or frees the map, puts the expansion flag back and clears the session.

### Watching a skirmish of computers

1.17 has no observer. Its slot type 9 is handled in places and never given, the defeat
dialog's Become Observer is always hidden, and `IsTVBGame` is the Top vs Bottom game type.
A game that is not a replay always has a local person, whose defeat or victory ends it. So
Hyperion watches a game the way the benchmark does (`../../src117/port/tools/port_bench.cpp`):
it makes the game, keeps its replay with the local slot a computer's, and plays that. A
computer's play is part of the simulation, so a replay with no commands plays the whole game.

On the skirmish screen the player's own seat offers "You" or "Computer", in Skirmish's own
set-up only (not a room's or the trainer's, `WatchOffered`), and the Observers frame under the
players has the observer's slot, a row drawn as a player's (`ObserverRow`): "You" there makes
the seat a computer's, "Empty" gives it back (the user, 2026-10-25: "if the user is set to
observer mode/slot that it shows as such like in the other slots"). The seat
then has a computer's race, level and handicap, Melee plays as Free For All (a single-player
Melee puts every computer on one side, against the player's seat), Use Map Settings puts the
player back in the seat, and Game speed goes on past Fastest to Fastest ×16, the replay's own
steps. `SkirmishRecord` records it as `bObserve` with the multiple, and the player's row keeps
its level for `AiChoose` (`PortLaunchSkirmishChoices`); `AiForGame` gives row 0 to the local
slot as it does for any game.

`StartGame` calls `PortWatchBegin` and makes the game as usual. From there
`port_watchgame.cpp` steps through the benchmark's places, each hooked beside the benchmark's:

| Phase | Where | What |
|---|---|---|
| making | `gameloop.cpp` (`PortWatchFrame`) | at frame 1, `gameloop_init(4)`, as Quit Mission leaves; no tips (`gameloop.cpp`), no countdown (`port_intro.cpp`) |
| making | `replay.cpp` (`write_replay`) | the header's local slot made a computer's, no network id and type 1 (`PortBenchPatchLocal`), its length 0x7FFFFFF0 so 1.17's end of a replay never comes; no commands |
| making | `port_hxreplay.cpp` | no state checks or saves in it, no AutoSave copy (`PortReplayKeep`) |
| to watch | `main.cpp` (`PortWatchAfterGame`) | `LastReplay.rep` moved to the data folder's `cache\watch.rep`, which the watch plays, and the map's name kept |
| watching | `glues.cpp` (`PortWatchLaunch`), `game.cpp` (`PortWatchReplayStarts`) | the replay started in the menus' place, then Show All and `replay_set_speed` at the speed chosen |
| ended | `PortWatchFrame` | every 24 game frames, `TeamsSidesLeft`; at one side left, the replay pauses, the stats' side view opens, and `do_victory_dlg` raises the game menu's end box (`PortGameEndKind`'s `GM_END_WATCHED`): "Game Over", the winners and the time as the replay's readout counts it (`replay_dlg_elapsed_seconds`, `PortWatchResult`), Leave Game, which leaves as Exit Replay does (`PortQuitToMenu`), and Keep Watching, which closes it and plays on (`PortGameEndChoose`) |
| over | `main.cpp` (`PortWatchAfterGame`) | `LastReplay.rep` written from the watch's copy with its length the last frame the watch reached (`WriteWithLength`: the first compressed block's bytes, the header compressed again, the rest as it was), and kept in AutoSave under the map's name (`PortReplayKeep`), so the match plays again from the replays screen as any game's replay does |

The front end's skirmish flag stays set through the replay, so leaving it (the end box's Leave
Game, or F10, End Mission, Exit Replay) goes back to the skirmish screen with its set-up. Up to
v0.6.14-beta's first build the made replay stayed in `LastReplay.rep` with its open length, and
a copy in `maps\replays\Observed`, so the replays screen showed a game of some 3 years
(the user, 2026-10-25: "see latest reply with insane length reflected"); and the end was a
message line on the map. `HYPERION_FRONT_WATCH` starts a
watched game from the set-up for a check without a person (`front-end.md`). `TeamsSidesLeft` (`port_teams.cpp`) is the
benchmark's count of the sides with units, a team once, now shared by both; it also counts
1.17's teams in a team game.

The HUD knows the game as watched: `game.observer` and `replay.live` are true
(`PortWatchLive`), the position reads all of the game so far, and the stats show each
computer's level after its race (`../modules/hud.md`). `game.victory` and `game.defeat` do not
fire in a replay, so the recorded seat's result is not the watcher's.

### The session

The choices live in one record, `PortSession` (`port_session.h`), from the launch until the
game is left: a row's team, start, level, handicap, colour and mod's race, the computers past
seven, the rules and the mutators. The owners' `Choose` functions write it, and the game reads it as it starts:
`TeamsSeat` and `AiSeat` as the players are seated, `RulesForGame`, `ModRacesForGame`,
`AiForGame`, `HandicapForGame` and `MutatorsForGame` in `game_init`, `PlayersChosenColoursApply` in `new_game`. None of them clears
it, so a restart (game mode 5: `sub_443C70` runs `new_game` again) plays the same set-up.
`SessionAfterGame`, in `main_game_run` after `free_game`, clears it when the game ends any
other way, and `LaunchDone` when a launch fails, so the menus always hold an empty session
and a scenario, a campaign mission, a replay, a save or a LAN game starts from none. The
benchmark and the trainer choose colours or rules before they call their launch, and clear
the session themselves when it does not start.

What a game makes of the choices (each slot's team, level, race and colour) stays with the
owner that applies it, and so does what a replay or a save recorded; both are set again at
every game's start, from the session or from the file.

### Slots past eight

The flag is `g_hxPlayers`, and it is set only by a map whose `HXPL` section names players
past 7, or by a Hyperion save that carries one. While it is clear, every player table reads
1.17's twelve entries exactly as 1.17 did, out-of-range trigger reads included. With it set,
`g_hxSlots` is the game's slot count, one past the last slot the map gives an owner and never
fewer than twelve, and loops run to `PlayerSlots()` or `PlayerLobbySlots()` rather than to
the build's maximum, so a game plays and hashes the same in a build with more slots.

Of a Hyperion map's slots past 7, a melee game seats players in its seats alone
(`PlayersMapSeat`): the slots the map opens to a human or a computer that have a start
location, which `PlayersMapUnit` notes from the map's UNIT sections as the map is looked at
before its game. `seat_computer_player` passes over the others, `ShuffleStartSlots` leaves
them out of its mask, so an owner no one plays (rescuable, unused, neutral) keeps its place
and its record, and the map list counts the seats. Slots 0 to 7 keep classic's shuffle. A
replay and a save take their slots as recorded, so neither is changed by it.

A per-player global keeps its 1.17 address and type: it is declared as a `PlayerTable`,
`PlayerGrid` or `PlayerMatrix`, whose `a` is 1.17's array in the data block and whose
`Extra()` is one static block a tag for the new slots. `PlayerExtraIndex` decides between
them, an index past the last slot still reads 1.17's block as 1.17 did, and each extra block
registers itself with the trainer's snapshots at its first use (`PortSnapStatic`).

Colours for the slots from 8 up come from `PlayersColorsApply`: `tunit.pcx`'s sixteen ramps
by number, then `kRamps`, built from palette entries that are the same in every tileset, with
a minimap entry each in `kMinimap`; a slot whose map names no colour takes one from
`kDefaultColors` in order, and `HXRG` or a chosen RGB value lays a full colour over the ramp
through `PortTeamColorSet`. The same 65 are what a set-up's row may choose
(`PlayersChooseColour`, `PLAYER_COLOURS`): `PlayersColourRamp` gives any of them as the game
takes it, 1.17's twelve with `tminimap.pcx`'s dots and the rest with their ramp's or
`kMinimap`'s, and `PlayersChosenColoursApply` lays it on the player's slot. A seat with a
colour in full RGB, a team's shade or a row's own colour, takes it through
`PlayersChooseColourRgb`, and the other seats keep theirs.

### The computer player's boundary

The engine never reaches into the AI. It calls `port_ai.h`, and each call is given 1.17's own
value and hands it back unchanged for a slot at Classic, so a game whose computers are all
Classic runs exactly 1.17's code. The seams are `AiFrame` (1.17's `sai_update`, from
`gameloop_update_game`), `AiMeleeScript`, `AiThinkFrames`, `AiDifficulty`, `AiScriptWait`,
`AiAttackCount`, `AiAttackAllowed`, `AiWorkerTarget`, `AiHarvestExtra` and
`AiVisionRefresh`.

One more call is not a level's: a unit classic's AI leaves entirely alone, which `AiModeKeeps`
answers and which is false in every game without a mode. Two kinds of unit are such: one the
game's mode has taken (`hx.own`, "Game modes" below), and every unit of the player a mode plays
itself (`PortModeEnemySlot`, for a mode whose block says `"enemy_player"`; `AiMeleeScript`
returns 0 for that slot, so no script of the game's ever starts for it and it builds, trains and
attacks only as the mode says). `CUnit::DispatchComputerAI` does not think for such a unit;
`CUnit::AttachAiRecord` gives one no record at all, so no town, guard post or banker holds it;
`tai_soldier_add_to_captain` enlists none and `tai_captain_unit_is_recruitable` offers none, so
no captain's job orders one; `town_add_unit` takes none on; and the two sweeps that order units
with no record of their own, `tai_send_everything_to_attack` and `aiscript_assign_all_order`,
pass them by. A mode may take a unit the computer already holds, which it does with the wave it
has just made, so `tai_captain_service` lets its mode-owned soldiers go before any job runs and
`guard_update_posts` gives up a post whose unit the mode now owns; both through `SAI_RemoveUnit`,
which clears the captain, the town, the posts and the banker at once. What such a unit does is
its mode's to say: with no brain and no orders it stands still.

A level is a row of `kKnobs`: how long a unit waits before it thinks again, how long the
script's waits run, attack size, worker target, the minutes before the first attack, whole
map vision, and a harvest ramp. Classic and Hard are 1.17's numbers, and Classic alone plays
under classic rules. The three Cheater levels play as Elite and cheat as StarCraft II's do:
vision takes the fog off the cheater's own bits after each sight refresh, which gives sight
and not detection, and the harvest ramp rides on top of the load, rounded by where the worker
stands and when, so trips average the multiplier with no counter to hash.

A game with any level but Classic plays by Hyperion's rules with the option
`HX_OPT_AI_LEVELS`, and each slot's level and style go into the replay (`AILV`) and the save
(`HXAI`) through `AiProfilesSave`, so the game plays back and loads as it was played.
`hyperion_ai.log` names the levels each game ran with.

### Hyperion AI's command seats

Hyperion AI is a level of its own (`AI_LEVEL_HYPERION`, the letter `h`), and a slot at it is a
command seat (`h/hxseat.h`): a computer's slot with none of classic's AI, played by commands
as a person's is. `PlayerTypeClassicAi` is false for it where a new unit is given its AI record
(`CUnitInit.cpp`, `register_unit_for_ai`), where a unit's guard order chooses the computer's
(`DispatchGuard`) and where a unit changes hands (`GiveToPlayer`); `AiMeleeScript` starts no
script for it and `AiModeKeeps` keeps the computer's sweeps off its units. So its units stand
and answer as a person's do. A game with a seat plays by Hyperion's rules with the option
`HX_OPT_SEATS`, and `AiForGame` fills `g_hxSeat` from the levels, which the replay and the save
already hold.

The seat's thinking is `port/ai/port_hxai.cpp`. After a game frame `HxAiFrameEnd` makes an
observation for each seat due, every 8 frames with the seats staggered by slot: a copy, made on
the game's thread, of its units, its minerals, gas and supply, and the mineral fields it sees.
One think job a seat is posted to the worker pool, and a job reads its seat's observation and
memory and nothing of the game; it works in whole numbers and is bounded by counts, never by
the clock. Four frames later `HxAiFeed`, beside the trainer's feed, joins the jobs and gives
each seat's commands in slot order through `net_process_game_turn` with the seat's slot the
active player, as a replay's turn is given. What a job reads is fixed at one frame and its
answer is given at a fixed frame in a fixed order, so the game is the same on any number of
threads.

The commands are recorded under the source byte `0x80 | slot` (`SeatSource`), which the
replay's turn loop and the trainer's feed map back to the slot (`SeatOfSource`), so a seat
past slot 7 records and plays back. Such a seat selects in a row of its own (`SelectionRows`,
`g_ppSeatSelected` in `port_selwide.cpp`); the rows exist in a game with the wide selection
and the option, a seat past slot 7 can do nothing in a game without them, and it has no
groups. A replay of a game a person played plays the seats from their commands and none of
their thinking runs. A benchmark's or a watched game's replay is played back as it is made and
holds no commands, so there the seats think.

The seat's mind is `port/ai/port_hxai_think.cpp`, its world and observations
`port_hxai_world.cpp` and its commands `port_hxai_cmd.h`. As the first frame ends `WorldMake`
copies what every thought reads: each type's costs, supply, life, damage a second, range, size
and requirements (`TTRequirements`), and the map's bases, each group of minerals and geysers
with a place for its depot. An observation holds the seat's own units, without turrets, nukes,
interceptors and scarabs, which a person does not select; the other players' units its sight
shows, an ally's buildings alone, a burrowed one only when detected and a cloaked one
undetected marked so; the resources
it sees; the tiles in its sight, read from the fog as the player's screen shows it
(`VisionHxTileSeen`'s test, on the fog itself, whose stamps the game's thread makes before
the observations); each player's relation to it; its tech and upgrades; and the allied
seats' posts. The seats due at a frame are observed together on the threads: each player's
units walked once for all of them (`ObserveSeen`), then each seat's resources and its sight in
bands of rows (`ObservePart`). The world also holds the game's area number of each 4 by 4 tile cell, so a
thought knows which bases are on ground its army cannot walk to. A thought asks for a
building's place and the game's thread answers before the next thought (`AnswerPlaces`,
through `mtx_query_place_bldg`), since the query writes the game's scratch; a type with no
place is asked again a second later.

A thought surveys, then chooses its strategy, defends, works the economy, produces, builds,
moves its army, controls units and scouts. A style (`hxai::Style`, `AiStyle` from
`AI_STYLE_BALANCED`) sets the worker targets, when it expands and how far, the army's size by
the minute, when it attacks and falls back, the defences a base, its highest tier, its share of
air, raids, all-in and waves. Adaptive chooses from what it has scouted and keeps a style two
minutes at least; a Rush that has not ended the game by ten minutes plays on as Balanced. An
expansion due keeps its money from the army until it is placed; it goes to the nearest free
base on the main's ground, and a base with no place for its depot is left for three minutes.
Buildings go beside the main
until it has no room, then beside the other bases in turn; a zerg's nearer its hatchery, on
the creep, and a protoss's by its pylons, the next pylon when one has no room and a pylon more
after four misses. Pylons stand apart with room between them, and builders of add-ons keep the
add-on's tiles free. In a StarCraft game each unit of the expansion's in a mix is replaced by one
of the original's (`WithoutExpansion`). Defences go by its base nearest the enemy, a zerg's by a finished
hatchery. A zerg adds a hatchery while minerals pile up with no larva, at a free base after
fourteen minutes. Refineries go on the geysers of the
bases it holds, which the world remembers out of sight. Gas workers leave a refinery when
nothing the seat makes or has still to reach costs gas, or while it holds for the first waves
with gas piling up, and minerals piling up beside a mix it
cannot pay for go to the race's unit that costs none. The army is up to three squads: the
main one, a second front split from a main one of 24 or more, and raiders at the workers. A
squad gathers, advances together by the game's paths with those far ahead waiting for the rest,
forms a concave near the target (melee in front, ranged behind, siege and support last, in
groups of six), engages, falls back when the fight turns, and defends. A main squad of 20 or
more setting out for a known enemy on the same ground makes a pincer: a third of it goes round
by a flank point sixteen or eleven tiles to a side of the target, and the rest hold their line
short of the target until the flank is there or a minute has passed. While the main squad is
out, new units wait at the rally and join it as a group. Waves grow two supply a minute. Allied
seats post where they attack and where they need help on a
board each reads at its next thought. Unit control sieges and unsieges tanks, burrows lurkers,
stims, builds interceptors and scarabs and joins templar into archons. A terran puts four of
its infantry nearby in each bunker that is done and has two workers repair a hurt one while the
enemy is at its bases. A threat at home worth under a quarter of an army that is out is met by
the new units, and the army goes on. An order goes only to the units not already on it to
about the same place nor fighting on the way, and a gathering army's to those not yet standing
in the space its size takes at the rally: the order again would only have the game find their
paths anew.

The memory keeps the enemy's buildings until their place is in sight and they are not there,
and when each base and each cell was last seen; the hunt for the last buildings goes to the
bases and cells unseen longest and gives up a place it cannot reach for three minutes. An army
three times what it guesses the enemy has sweeps instead, in groups of twelve sent to as many of
those places twelve tiles apart, and a hunt turns to a building as soon as it knows of one. On a
map with bases on other ground the seat keeps a few flyers that hit the ground from ten
minutes on, and more once it knows of a building there, and the rest of its army stops at 176
supply to leave them room, unless gas has been short for two minutes. It guesses the enemy's army from the most it has seen and what a
player of its race adds a minute, and puts the army before workers and raises defences when
the guess is the stronger. From four to fourteen minutes, while the guess two minutes on
outweighs twice its army, it holds: no expansion while its bases have minerals but its second
once the first is full of workers, and no research or new tech but with 200 gas or more banked.
Adaptive's Raider, for an army ahead, is judged against the guess. With no enemy building known an army goes to the nearest start not
yet looked at, and a start where it sees an ally's depot counts as looked at. A thought finds
its units by id, and the enemy's worth near a place, through indexes it makes once, so its
work grows with its army and not with the army's square.

Every command costs an action, a selection too, from a bucket filled at the seat's actions a
minute: 600, or `HYPERION_HXAI_APM`. The selection carries over between thoughts as a person's
does, and only own units a person could click are selected. `--ai-levels h:<style>` gives a
seat a style (`adaptive`, `balanced`, `rush`, `turtle`, `boom`, `tech`, `air`, `swarm`,
`raider`) or an extreme of one: `fortress` (Turtle's, eight defences a base and out only near
a full supply), `horde` (Swarm's, its first units only, attacking from eight supply), `greed`
(Boom's, a base from ten supply and ten bases) and `armada` (Air's, all flyers). An extreme
takes its family's openings, mix and timings (`Family`). The seats' work on the game's thread
counts in the benchmark's `ai` part.

The menus do not offer it (`LevelNames` stops before it); `--ai-levels` reaches it.
`hyperion_hxai.log` names each game's seats and has a line a seat each minute: its style and
tier, money, supply, workers, bases, its army's size and worth beside the enemy's it has seen,
the threat at its bases, its squads, attacks, pincers and lost fights, actions a minute, what
it waits for, the army it ordered and why the first of its mix was not made, its placements,
its buildings and its thoughts' time. For the lab it also has each
player's units left at fifty minutes, each seat's view of the bases, and the placement test's
answers by type at fifteen and fifty minutes. `ai/tools/seatlab.py` plays seats against the
classic levels in the lab and writes the tally to the private `ai/reports/`.

### Handicaps

Handicaps bring StarCraft II's lobby option: a player
at a handicap has every unit and building at that share of its type's maximum life and shields,
100% down to 50% in steps of 10. Damage, energy, armour and speed stay the type's, as in
StarCraft II, and so does what a unit costs.

1.17 reads a type's maximums straight from units.dat's tables, `gxUnitLife` (8.8 fixed point)
and `guwUnitEnergy` (the shields, whole points), wherever it needs one: a unit made, finished,
morphed, healed, repaired, regenerating, drawn, weighed by the AI or set by a trigger. Each of
those reads that concerns a player's unit, 74 in 26 of `lang/`'s files and two in the port's
(the HUD's and the benchmark's shields), goes through `HandicapLife` or `HandicapShields` with the unit's owner (`h/handicap.h`).
Both are inline and give the table's value back unless `g_hxHandicapOn`, so a game without a
handicap runs 1.17's arithmetic. The type-only reads, a type's cost to the AI with no unit, stay
the table's. A maximum at a handicap is rounded to whole points, at least one; 1.17's own 0x100
floor for life holds.

A unit handed to another player (Mind Control, a rescue, Give Units) keeps its share of the
maximums at the new owner's handicap: `CUnit::SetPlayer` calls `HandicapOwnerChanged` with the
owner it had, which scales life and shields by the new maximum over the old.

The choice is a row's, as a level is: `HandicapChoose` from the skirmish set-up and
`--handicaps` (`HandicapChooseList`), kept in the session's `bHandicap`. `HandicapForGame`, in
`game_init` after `AiForGame`, finds each slot's row wherever the starts were shuffled to
(row 0 the local player, a computer by `PlayersSeatedComputer` or, when nothing noted its seat,
its rank among the computers' lobby slots through `PlayersCameFrom`). A room's match names
them in its launch instead, each person's by name and each computer's in the order the launch
lists them (`HandicapChooseNet`, from `PortLaunchNetGame`), which every seat reads the same; the
net values count only in a game over the network, so a launch that failed leaves nothing behind.
A replay or a save takes the recorded ones. The neutral slot is always at 100%.

A game with any slot below 100% plays by Hyperion's rules with the option `HX_OPT_HANDICAP`
(`HandicapChosenThisGame`, `port_rules.cpp`), and each slot's percent goes into the replay
(`HCAP`) and the save (`HXHC`), so the game plays back and loads as it was played.
`hyperion_handicap.log` names each slot's handicap as a game starts.

One fault in 1.17's own AI code is fixed there, since it wrote past its array:
`add_request_to_town_queue` (`SAI_Build.cpp`) read a town's request slot before testing the
bound, so a town with all 100 requests taken read the next town's `pNext`, and when that
byte's top five bits were clear it wrote the request over it, and the next walk of that
player's towns crashed. The bound comes first now. Where 1.17 read a set byte it returned, as
the bound does, and the request it wrote was outside the queue the town reads, so a game
differs only where 1.17 broke a town's link; no rules revision goes with it. The AI lab found
it, in a game of Very Hard computers 54 minutes in.

By Hyperion's rules a computer's unit fights what it meets on the way (revision 18).
1.17's `CUnit::AIPickAttackTarget` gives a captain's soldier the captain's threat, the greatest
in the captain's region, wherever the soldier stands, and `ChangeTarget` asks it again rather
than search near the unit, so an army crossing a large map passed every enemy army until one
shot at it. `HxMeetOnTheWay` (`CUnitCombat.cpp`) puts `FindAttackTarget`'s pick against a
target more than 16 tiles off and out of range, through 1.17's `tai_pick_better_target`: an
armed enemy near wins, a building near loses to an armed target. The AI otherwise stays 1.17's;
a larger rework of it is planned.

### Game modes

A game may also be played with a game mode: a mod of its own whose settings the set-up's Game
Mode tab chooses and whose scripts run the game from its first frame. The mode layer is
`data.md`, "A game mode"; what it brings to the gameplay is that a game with one plays by
Hyperion's rules with `HX_OPT_MODE`, that its records are rolled from a seed as the game starts,
and that its scripts may take units off a computer (`hx.own`: classic's AI then leaves such a
unit alone entirely, as the AI boundary above sets out, and the mode orders it through its
brain), cast, order, win, lose, reveal and say lines. A mode and a content mod play together where the mode says it needs that mod.

### Mutators

The skirmish set-up's mutators play: one set for every player of a game, chosen with it on
the set-up's Mutators tab (`front-end.md`, "The Mutators tab").

| Mutator | Choices | 1.17's | Where the game asks |
|---|---|---|---|
| Mineral fields | ×0.5, ×1, ×1.5, ×2, ×3, ×4, ×8, Infinite | ×1 (1,500, the small ones 750) | a field made (`CUnitInit.cpp`) or placed with the map's amount (`maphdr.cpp`): `MutatorResource`; a harvest (`CUnit::GetHarvest`): `MutatorEndless` |
| Vespene geysers | the same | ×1 (5,000) | a geyser or refinery made or placed, and a harvest from a refinery, likewise |
| Start resources | 50 / 0, 500 / 200, 1,000 / 500, 5,000 / 5,000, 10,000 / 10,000 | 50 / 0 | `gametype_mutator_resources` over `gametype_init_resources`'s, from `game_init`: `MutatorStartResources` |
| Supply cap | 100, 200, 300, 400, 500, 600 | 200 | `count_init`: `MutatorSupplyCap` |
| Start workers | 2, 4, 6, 8, 10, 12 | 4 | `PlaceStartingUnits` and `TeamPlaceStartingUnits` (`placebox.cpp`): `MutatorWorkers` |
| Supply boost | None, +25%, +50%, +75%, +100% | none | the supply a unit gives as it counts (`count_unit_complete`), the computer's count of the depots it needs (`SAI_Build.cpp`) and the console's line (`statdraw.cpp`): `MutatorFoodMade` |
| Fog of war | Normal, Explored, None | Normal | the map's tiles as the map loads (`MutatorsMapLoaded`) and after each refresh of the players' sight (`MutatorsVisionRefresh`, `gameloop.cpp`) |
| Build time | ×0.25, ×0.5, ×0.75, ×1 | ×1 | the units' and buildings', upgrades' and techs' time tables as the map loads (`MutatorsMapLoaded`) |
| Tech and upgrades | Normal, Researched, No upgrades, No research | Normal | Researched: the players' tech and upgrades as the map loads; the other two: `UpgradeAllowed` and `ResearchAllowed` (`Allowed.cpp`): `MutatorUpgradesForbidden`, `MutatorResearchForbidden` |
| Rich resources | Off, Starting bases, Past the naturals, Outside a radius, Farthest only, Everywhere; a distance of 32, 48, 64 or 80 tiles or a quarter, third or half of the map; a chance of 25, 50, 75 or 100% | Off | the read and roll as the map loads (`RichBasesMapLoaded`, below); a harvest (`CUnit::GetHarvest`): `MutatorTrip`; a load taken (`SetHarvestInventory`): `MutatorCarry`; a unit's name (`CUnit::GetName`): `MutatorRichName` |

The unit limit is held with the mutators (`MutatorSet::nUnits`, the record's sixteenth value).
The set-up does not ask for it (the user, 2026-11-09: "leave to max", "remove that question as it
confuses the user"): a game by Hyperion's rules holds the most, 262,144 units, and one by
classic's the original's 1,700 (`loop.md`, "Caches for large games"). The set-up drops a limit
its settings kept from before. `--mutators units=<n>`, a room and the benchmark's set-up still
name a count, the table at least that; no preset sets it. The full table costs a game about
420 MB of memory and no time (measured 2026-11-10, four players on Lost Temple: 165 MB to
586 MB in use, the same frames a second).

The lists are the set-up's (the design's revision, 2026-10-26); a value they left, as Unlimited
supply, one worker or a build time of ×2, still plays from `--mutators`, a room or an older
replay, and the tab shows it as it is with no choice lit (`MutatorChoiceExact`,
`MutatorValueName`).

Each ask is inline (`h/mutators.h`) and gives 1.17's value back unless `g_hxMutatorsOn`,
so a game without a mutator runs 1.17's code. An amount is the map's or 1.17's times the
share, rounded, at least 1 and at most 65,535, the field's `WORD`. Infinite keeps the amount a
resource starts with, which the console shows, and a harvest takes its 8 and leaves it so; a
trigger that sets an amount sets it as written. The start resources are set for every slot in
any game type, and counted as gathered as 1.17's melee start counts its 50 minerals; at 50 / 0
the game type's own stand (none on a map's own settings). The start workers come where 1.17
puts its four, with or without a town hall; a map's own start units (Use Map Settings) and a
mod's race's own start units stay as they are. The cap is in halves, as 1.17 counts supply; a
team's captain has the team's slots times it, as 1.17 gives it 400 a slot, and Unlimited is
0x1000000 halves, past any game and with room for that product. The boost is rounded down to a
whole supply, and never gives less than without it: a depot's, a pylon's or an overlord's 8 is
10, 12, 14 or 16, a command center's 10 is 12, 15, 17 or 20, a nexus's 9 is 11, 13, 15 or 18, a
hatchery's 1 stays 1 to +75%. 0.6.9 rounded down to a half (a command center's 12.5, which the
console showed as 13, so a player could be refused a unit with a supply shown free); its
replays and saves have a record without the rules' revision and play by halves, as they were
played (`MUTATOR_REVISION`, `port_mutators.h`).

The last three change the game's own tables and map once, in `MutatorsMapLoaded`, from
`game_init` after `LoadMapData`: by then `maphdr_data_init` has read upgrades.dat and
techdata.dat again and reset the players' tech and upgrades, and `CUnit::InitUnits` has read
units.dat. Build time scales `guwUnitTimeToBuild`, which a unit's time to make and its life's
growth meanwhile (`AssignHPGain`) both read, the upgrades' base and per-level times and the
techs' times, each rounded, at least 1 frame and at most 65,535. Researched marks every tech a
player has available as researched and raises every upgrade to its top level, and gives the
units the map placed their upgrades as the upgrade cheat does; the start units take theirs as
they are made. No upgrades has `UpgradeAllowed` refuse every upgrade (as one at its top level),
and No research has `ResearchAllowed` refuse every tech as well (as one not available): the
buttons, a player's command and the computer's research (`SAI_Build.cpp`) all ask those two.
Explored clears every tile's unexplored bits for every player, and None its hidden bits too.
1.17 hides the tiles again every 100 frames (`sub_46C180`, the game loop's fog block), so
`MutatorsVisionRefresh` runs after each refresh; slots past 8 have Hyperion's own sight sets
(`VisionHxHidden`, `VisionHxUnexplored`). A save holds the tables (its `DATS`), the research and
the tiles, so a loaded game scales only a mod's unit types, which the mod gives back at each
start.

The presets are the design's (`lobby.js`'s `PRESETS`): Standard, Plenty (fields and geysers
×2; called Rich before rich bases, and `--mutators rich` still names it), Gold Rush (×4, 1,000 /
500 to start, and rich everywhere), Infinite (both endless) and Quick Start (1,000 / 500 and a
cap of 400); Custom is any other set. `MutatorsChoose` keeps the set in the session's
`mut`, from the skirmish set-up (`PortLaunchSkirmishChoices`) and `--mutators`
(`MutatorsChooseList`, a preset's name or values by name). A room's match carries the host's in
its `match` messages and its launch (`MutatorsJson`), and every seat takes the launch's
(`MutatorsChooseNet`, from `PortLaunchNetGame`); as with handicaps the net set counts only in a
game over the network. `MutatorsForGame`, in `game_init` after `HandicapForGame`, settles the
game's set before the caps and the map's units are made, and `gametype_mutator_resources` puts
the start resources over the ones `game_ui_init` gave a moment before.

A game with any mutator other than 1.17's plays by Hyperion's rules with the option
`HX_OPT_MUTATORS` (`MutatorsChosenThisGame`, `port_rules.cpp`), and the set goes into the replay
(`MUTS`) and the save (`HXMU`), so the game plays back and loads as it was played.
`hyperion_mutators.log` names the set as a game starts.

### Rich resources

Named Rich bases in the menus until v0.6.23 (the user, 2026-10-26); the code still says rich bases
(`port_richbases.cpp`, `MUT_RICH`).

The tenth mutator turns some of a
map's bases rich, as StarCraft II's gold bases: a trip to a rich mineral field gives 11
minerals and a trip to a rich geyser, or the refinery, assimilator or extractor on it, 16 gas,
where 1.17 gives 8. The amounts stay the map's, as StarCraft II keeps them, so a rich base
mines out sooner. The computer does not seek them out. `port_richbases.cpp` reads the map in
`RichBasesMapLoaded` (from `MutatorsMapLoaded`, a new game or a replay played back), in integer
maths so every machine reads the same:

1. The resources (mineral fields 176 to 178, geysers 188) in order of place, and every start
   the map has, played or not, so the set-up's picture is the game's and a base fair for every
   start is fair whichever the players get. A mineral field holding less than 50 at the
   fields' share (Heartbreak Ridge's walls hold 0) is a wall and left out.
2. Every resource within 14 tiles of a start is its main's. The other fields within 9 tiles of
   one another make a line, and a line wider than 16 tiles is split in two by its fields'
   nearer middle, again while a part is too wide (Diablo's middle). Each other geyser joins the
   line with the nearest field within 16 tiles. A base has four fields or a geyser.
3. A walk from each start over the map's minitiles (walkable as the tileset's VF4 flags say,
   8 ways, 10 straight and 14 across, never across a blocked corner) gives the distance to every
   base, in tenths of a tile; a base no walk reaches takes the straight line, as a drop goes.
   The search near a unit (`sai_get_ground_distance`) is not used: it has a budget and writes
   the computer's scratch.
4. Each start's natural is its nearest other base with a line within 60 tiles on foot that is
   nearer it than any other start (by air from an island start). Every base that is no main
   and no natural is a candidate; mains and naturals turn rich only with Everywhere, and the
   mains of the starts played with Starting bases.

Which candidates may turn rich is the choice: Past the naturals, every one; Outside a radius,
those at least the distance from every start in a straight line (32, 48, 64 or 80 tiles, or a
quarter, a third or half of the map's size, its width and height averaged; 48 tiles by
default); Farthest only, those whose walk from their nearest start is at least 800 thousandths
of the way from the nearest candidate's to the farthest's. Each turns rich at the chance as
chosen (the user, 2026-10-26, "Why not simplify the formula to a radius formula?"; 0.6.20 and
before had a Middle ground in the radius's place and a chance that grew with the distance).
With Fair on (the default) the bases roll in sets: a base and the fewest others that bring every
start's walk to its nearest base of the set within 20% of the others'; a base no such set makes
fair joins the fair set it leaves fairest when that stays within 20%. Each set rolls once, so
the players get rich bases alike or none. A base still unfair rolls alone: being far enough
from every start is what makes a base eligible (the user, 2026-10-26: on Big Game Hunters 3x3,
32 starts ringing the edge, no set of its 93 bases came within 20%, and the middle, far from
every start, should be fair game; 0.6.22 and before left such a base plain). With At least one
(the default) the set farthest out turns rich when the roll gave none. The roll is a hash of the game's seed
(`net_get_fixed_seed`, which every seat of a room shares) and the set, never the game's own
random numbers; Same every game (`richseed=map`) hashes the map's resources in its place.
Everywhere marks every field and geyser rich with no read. Starting bases (`rich=starts`) marks every
played start's own, with no roll; an empty start stays plain. The game's first frame says what
came of it on the message line, "Rich resources: 2 bases turned rich." or why none did ("No base is
48 tiles or more from every start."), unless the set's Announce at the start is off
(`MUTATOR_RICH_QUIET`, `announce=off`; the user, 2026-10-26, "so the user or host has option to
turn it off or on"); `richbases` and `hyperion_mutators.log` keep the read either way.

A unit's byte (`g_unitRich`, kept by the trainer's snapshots) holds whether it is a rich
resource and whether a worker's load came from one. A refinery is the geyser's own unit
transformed, so it keeps the byte; a unit made in the slot clears it (`MutatorUnitMade`, from
`CUnit::sub_425710`). `CUnit::GetHarvest` gives the rich trip, and below it what is left, as
1.17 does; a dry rich geyser gives 2 a trip, as 1.17's. The table is in the sync hash, a
Hyperion save's `HXST` holds it, and a replay's `RICH` chunk records the resources that turned
rich, which playback marks in place of a read, so a later change to the read never changes an
old replay. `units` on the live channel says `"rich": true`, and `richbases` gives the whole
read: the bases, mains, naturals, distances, shares, sets, chances and the outcome.

A rich field draws gold and a rich geyser, the building on it and a worker's rich load violet,
through the looks (`render.md`, "Looks"): `RichLookOf` is the looks' provider. The
minimap's dot of a rich resource takes the look's pen, and a dry geyser draws as 1.17 draws it.
The names are "Rich Mineral Field" and "Rich Vespene Geyser"; a refinery keeps its own.

### Triggers

Two separate things carry the name. A map's own triggers past 1.17's eight players live in
`victory.cpp`: `TriggersMapHxte` reads the `HXTE` section, a quad word
a trigger naming the slots past 11 it runs for; `TriggerHxCodes` turns a condition's,
action's or Give Units' `0x100 + slot` code into a tagged slot so slot 13 is not read as the
group 13; and `TryAddTriggerHx` adds the trigger to those slots' lists. A 1.17 game reads no
Hyperion map and so never sees a code.

`port_trigrun.cpp` is the other: it runs 1.17's trigger actions from outside a trigger, so
the live channel's spawn, order and clear (`port_control.cpp`) and the cutscenes'
steps (`port_cutscene.cpp`) make the changes a trigger would. It places the map's last two
locations, 254 and 255, as scratch regions, names the player as the current player when the
slot is past 11 (`TriggerAs`), calls `act_create_unit`, `act_order` or `act_remove`, and
tells the live channel the game changed. Single player only; the callers check.

### EUD maps

An EUD map's Deaths and Set Deaths reach memory through the death table's
unchecked index, `0x58A364 + 4 * (player + 12 * unit)` in 1.16.1's address space. Hyperion
serves that space from its own data, as Remastered does, in `port_eud.cpp`:

- `maphdr_TRIG` hands each trigger to `EudMapTrigger`, which tests it as Remastered does (a
  Deaths condition or Set Deaths action with player 12 or past 26, or unit past 232); a map
  with one makes a new game an EUD game, `HX_OPT_EUD` in its rule record, so its replay and
  save play it the same way. `EudGame()` is the test everywhere else.
- In an EUD game `death_count` and `set_deaths` (`TrigEnum.cpp`, `TrigAct.cpp`) call
  `EudDeaths` and `EudSetDeaths`, every count, in range or not; `cond_deaths` and
  `act_set_deaths` set the mask a condition's or action's `SC` mark carries.
- The address map is a sorted list of items, built at each game's start and again once the
  map's triggers are loaded: twins (a 1.16.1 range and the 1.17 global at the same place in
  1.17's layout, read and written through `PortDataField`, so a 64-bit field or pointer is
  translated), plain ranges, buffers at new 1.16.1 addresses from 0x6DE000 (the trigger
  nodes, the string section, GRPs, the map's tiles, the scripts), and ranges kept for the
  map. 1.16.1's memory as a game starts, which Remastered serves for 64 ranges, is read from
  the stream in the player's Remastered `x86_64\StarCraft.exe` (`StreamRead`, logged in
  `hyperion_eud.log`); without one those ranges are zeros, read only.
- `triggers_loop` (`victory.cpp`) walks each player's list by 1.16.1 addresses
  (`EudTriggersFirst`, `EudTriggerNext`) and runs each trigger in place
  (`trigger_parse_eud`), then calls `EudTriggersDone`, which applies what Remastered applies
  once the triggers have run: a pool's free list rebuilt (euddraft's unlimiter grows the
  pools to Hyperion's storage), a card's buttons rebuilt (`StatcmdEudButtons`,
  `statcmd.cpp`).
- An access no item serves stops the triggers for the rest of the game (`g_eudHalted`) and
  is logged; tables a map wrote are put back at the next game's start (`StaticRestore`):
  the requirement trees, cards and panels, every .dat table and `iscript.bin`, the ones 1.17
  loads once for the program's run, saved as the map's triggers mark the game an EUD game
  (`EudMapTriggersRead`).
- An image on a frame its GRP does not have is neither drawn nor clicked (`GroupHasFrame`,
  `grp.h`), where 1.17 reads the bytes past the frame table as a frame; an EUD game logs
  the image once (`EudFrameMissing`).
- `CanSaveGame` (`save_dlg.cpp`) is false in an EUD game whose map writes memory, so Save
  Game is greyed out, as in Remastered.

### The trainer: sessions, snapshots and the tape

A session is one game played as a set of lines. A line is the commands its game was given,
frame by frame, from frame 0, the same commands the replay recorder takes, caught in
`PortTrainerCommand` from `net_record.cpp`. The game is always at the playhead. Going back
calls `PortSnapRestore`, which puts the line's latest snapshot at or before the frame back in
place in the same game, and the loop then plays the line's own commands on, frame after frame
with nothing drawn, which is the `TRAINER_SEEK` state. `PortTrainerFeed` gives each frame's
commands at the top of the loop as a replay's turns are given; `PortTrainerFrameEnd` closes
the frame, snapshots every `TRAINER_SNAP_EVERY` frames, samples the player's figures each
game second (`TrainerSecond`), makes the automatic marks, and holds the frame to its state
hash every `TRAINER_CHECK_EVERY` frames.

A line played before its end is `TRAINER_WATCH`: its commands are given at their frames, and
the first order of the player's starts a new attempt from that frame. At a line's end the
game is `TRAINER_LIVE` and the player's commands are the line's. A branch copies its parent's
commands up to the split and shares its snapshots to there (`PortSnapShare`), so each line
plays on its own, and the parent is kept to draw the tree.

A session set up on the trainer's entry screen (`port_front_trainer.cpp`, which hosts the
skirmish set-up) arrives as a `TrainerSetup` through `PortTrainerFromMenus`, which arms it
and launches its game or its replay. It is saved as the game ends, to
`Trainer\Sessions\<name>.hxtrain` in the data folder, as JSON: the set-up with its seed and
rules, and each line's commands, marks, figures, build order and checks. Leave asks what to
save: every line, retries too, the timelines only, or nothing; a game ended any other way
saves every line. Opened again, the same game is made with the same seed, every line starts
from its snapshot at frame 0, and the recorded hashes say whether this build plays it as the
build that made it (`PortTrainerDiffered`, `hyperion_trainer.log`).

The screen is `port_trainerview.cpp` and draws after the game in the GPU presenter. While the
game runs the keys take Ctrl, so 1.17's own command keys stay the player's: Ctrl+Space pauses,
Ctrl+R retries, Ctrl+Q sets a retry point, Ctrl+K keeps, Ctrl+B branches, Ctrl+M marks,
Ctrl+T takes over a watched line. Paused, the Tape is up and the keys take no modifier.

### Hotkeys and keys

What each key does in a game is the player's scheme, `PortControls` in `port_controls.cpp`: one list of
actions (`PORT_ACT_*`, `kActs`), each with any number of keys (Settings shows two), the command buttons'
layout, and the commands given a key of their own. There are three ready-made ones
(`PortControlsReady`): Classic, the default, whose keys are classic's; Grid, with the command buttons
on `Q W E / A S D / Z X C`; and Map on W A S D, with the command buttons on `R T Y / F G H / V B N`, the
idle worker on Q, the army on E, everything on screen on Ctrl+A and Shift to scroll faster.
Hyperion's own keys (art, view, zoom, following, replay TV, the debug overlay, and those of its
selection, `hud.md`) are actions in the same list.

- **A key in a game.** `WndProc` hands every key to `PortControlsMsg`. A key that does what it does in
  classic goes on to classic's own code. Any other is done there, with the character it types taken too.
  A key of classic's whose action has others now does nothing. While a dialog or the chat line is open,
  letters type, and only keys that make no character are taken.
- **Scrolling.** `scroll_get_shift` adds `PortControlsScroll`, the keys held, to classic's arrows, and
  `PortControlsFast` doubles the step while Shift is held.
- **Command buttons.** `PortCardKeys::Key` gives a button's key: the player's own for that command, else
  its place's, else classic's letter. A command whose letter moves the map gets another, worked out over
  every card in the game (`PortCardsRead`, `PortCardFreeKey`) so that no card has a letter twice; Attack
  is placed first. The Grid's buttons go to `R T Y / F G H / V B N` while W A S D moves the map. A replay's buttons
  keep their letters. `PortCardTooltip` names the key when it is not the string's own.
- **Classic's accelerators.** `accel_apply_profile` in `event_Win.cpp` builds classic's three tables again
  without the entries the player changed (`PortAccelRemap`).
- **The file.** `PortControlsSet` writes the profile's `hotkeys.json` whole: the scheme, and the actions
  that differ from it. A file from before `binds` is read as it was meant, and so are the keys
  `settings.json` once held.

`port_hotkeys.cpp` and `port_keys.cpp` are views of the scheme for the code that asks for a button's key
or for the key of one of Hyperion's functions. The tab that edits it is `port_front_controls.cpp`
(`front-end.md`). The subgroup key acts only under Hyperion's selection; there classic's own Tab toggle
of the terrain is off, and in a classic game Tab toggles the terrain.

### Controllers

`port_pad.cpp` plays with a controller, SDL's gamepads. It moves the window's own pointer and presses the
mouse's buttons, and does the rest by the keyboard's actions (`PortControlsDo`) and the command card's
buttons (`PortHudPress`), so the menus, the dialogs and every HUD work with it and a game records the
commands it always did. Plugging one in is enough; there is no setting to turn it on.

- **A step.** `Pump` (`port_winmsg.cpp`) calls `PortPadStep` each time it takes the window's input, which
  may be while a game frame runs on another thread. So a step reads the buttons and moves the pointer,
  and what a press does is posted as `PORT_PAD_MSG` and done by `PortPadMsg` with the window's other
  messages, in their order. Only a step at rest (`bRest`) looks at the units.
- **The rules.** `PortPadScheme::rules`: a button, pressed, held or pressed twice, alone or while another
  is held, and an action (`PAD_ACT_*`, `kActs`). A press acts at once unless the button also has a job
  held or is held for others; then it acts on the release, or, when its job is a drag such as a box, as soon
  as the pointer or the map moves (`DragBegins`), from where the pointer was at the press. Start held for a second always opens the menu.
  Hyperion's own menus take the buttons first (`PortFrontPadButton`; `front-end.md`, "A controller in the
  menus"). Elsewhere outside a game's keys (`EventKeysFree`: a dialog, the chat line) they are fixed: the
  bottom one is the left button, the right one and Start are Escape, the d-pad the arrow keys, the right
  stick the wheel.
- **The sticks.** The pointer goes slowly and then fast once its stick has been right out for 0.4 s, slows
  over a unit and goes to one it is let go near (`PortHudUnitNear`: only units the player sees). A stick
  that moves the map moves it as far as it is pushed, at any zoom: `PortPadPan`, asked by
  `scroll_update` and, while a frame is on another thread, by `PortViewTickScrollStep`.
- **Orders.** "Send them" is the right button, or the left while an order waits for its place, since the
  right would drop it. The wheel (`PortPadRing`) has the card's buttons round the pointer by their places;
  the order picked is given where the wheel was opened, and a builder's page keeps it open. While its button
  is held the button that selects (`GiveButton`, its picture on the order picked) gives the order and the
  wheel stays for more; letting go then only closes it. A building to place moves the wheel aside until it
  stands or is dropped. An order that asks for its place leaves the card only Cancel for a moment, so the
  wheel goes on showing the card from before it (`RingKept`). A button of the
  card acts a frame or more after its press, so the place an order takes is given once it asks (`g_fAimUntil`).
- **The ready-made schemes.** One job a button, the default; Order panel, with a light on the card that the
  d-pad moves; Like a mouse. The profile's `controller.json` keeps the scheme, the sticks, the feel, and
  the buttons when any differ. `port_front_pad.cpp` edits it (`front-end.md`).
- **Letters and places.** SDL names a controller's buttons by their places, but on Android by the letters
  on them, so the Thor's A, at the right, is `PAD_SOUTH`. With Nintendo's names chosen `PortPadPlace` gives a
  button's place, for its name and the drawn controller; the menus go by the letter on every controller.
- **Tests.** The live channel's `pad` sets a controller's state (`tools.md`); a background window takes it
  with `HYPERION_TEST_MOUSE=1`, and a hidden one.
- **The menus' buttons** (`PortPadMenus`, `menus` in `controller.json`) are the player's to set: which button
  presses, goes back, is the gold button and so on. `PortPadMenuButton` gives the button that does the work of
  the one a menu asks for, and the icons follow it. Off, the pointer, A and B are left.

### Touch

A finger that comes down on the map, clear of the HUD, or on one of the touch HUD's tiles is the game's own
(`port_touch.cpp`); on another HUD, in a dialog and in the menus it stays the mouse SDL makes of it.

**The ways to play** (`port_touchset.h`, `PortTouchSet`) are four, and each touch of one can be set to do something
else (`PortTouchChoices`):

| Way | A drag | Press and hold |
|---|---|---|
| `map`, what a player starts with | moves the map | then a drag draws a box |
| `box` | draws a box | then a drag moves the map |
| `wheel` | moves the map | the order wheel round the finger (`PortPadRingTouch`) |
| `tools` | what the tool chosen does | then a drag moves the map |

- **A tap** on the player's own unit or building selects it, found within 3 mm (`PortHudTouched`) and selected
  itself, not by a click where it stands, which may find what is drawn over it; a second tap takes all of its
  type on the screen. Anywhere else it sends what is selected, as the right button does; with nothing of the
  player's selected it selects what is there. While an order is aimed the tap is the place.
  Workers tapping a gas building are sent into it, and units tapping a bunker or a transport with room for one of
  them (`PortHudTarget::bInto`): it is then found before the units round it. With no room it is selected.
- **Moving the map**: the map point under the fingers is held there (`PortViewGrip`, `PortViewGripMove`, the
  wheel's anchor); two fingers zoom it too.
- **Placing a building**: it goes with the finger, its middle under it, and stays where that lifts, until Yes, which
  stands under it with Cancel; with "Ask before a building is placed" off it is put down as the finger lifts. While the
  finger is down a box above it, or beside it near the top edge, shows the ground it covers and says whether the
  building fits (`PortTouchLensAt`, `PortTouchPaintLens`, `PortPresentLens`). A finger may also pull a building off its
  button onto the map. `placebox.cpp`'s `PlaceboxNow` gives the building's box and `PlaceboxTake` builds it.
- **The tools** Choose, Move, Attack and Look are buttons, one lit at a time.
- **The feel** (`kPortTouchFeels`): how long a hold and a second tap may take, how far the map goes, a tap's reach, the
  slip before a drag, and how far above the finger it aims, which a ring shows.

**The touch HUD.** On a device, while fingers play, the game wears the player's own layout in place of the HUD
design (`PortTouchHudOn`, `port_touchlay.cpp`): the minimap, orders, chosen units, portrait, control groups,
resources, clock, prompt and action buttons, each a plate that can be moved, sized, shaped and left out. A place is
in millimetres from the nearest edge, so it keeps its size on any screen, and a layout is kept for a wide screen and
another for one near square. The plates are a generated HUD design (`PortTouchHudText`, written to `cache\` in the
data folder, two names in turn so a change is another file); what is on them is drawn by `PortTouchPaint`
(`port_touchdraw.cpp`), which Settings' picture shares. Three layouts are ready-made (`PortTouchReady`: Standard, Pods,
Few parts), packed for the screen and the frames when they are worn. A controller's or a mouse's button brings the HUD
design back, and a lower screen in use keeps it. Beside another HUD, as on a PC with a touchscreen, the same tiles are
four buttons at the lower left and five groups at the upper right (`LayBeside`), and give way to its panels.

- **An order's price** stands under its icon, minerals and gas or a spell's energy, what the player is short of in red
  (`PortHudPrices`; `StatcmdCosts` reads it, which the tooltip shares). The lower screen's orders show the same.
- **A tile** is a part's button: an order, a kind of the chosen units (once for its orders, twice for it alone), a
  group (a hold makes it), the key that turns groups 1 to 5 to 6 to 0, Clear or Cancel, Yes.
- **Attack Box**, one of the ready-made layouts' four buttons, is the PC's group attack: the next drag draws its red
  box, whatever the `groupAttack` setting, which is the mouse's (`GroupAttackPress`). In a game by the classic rules
  they go to the box's middle and fight there. A box that selects is a hold and a drag, or a button set to Draw a box.
- **A grey order** pressed shows its name and what it needs, in classic's words (`PortHudNeeds`,
  `PortTouchPaintNeeds`), while the finger is on it and 2.5 seconds after, and orders nothing. The lower screen does the same.
- **Rally and Patrol** can be pulled off their buttons onto the map, as a building can: the line follows the finger
  (`PortTouchCarries`) and the order is given where it is let go, or called off over the HUD. With a building chosen a
  tap on the map only selects (`PortHudCanGo`): by touch a rally point is set by its own button alone.
- **A button** does any action a controller's can. One that needs a place takes the next touch on the map; it works
  once, while it is held, or until it is tapped again (`TOUCH_WORKS_*`). Queue holds Shift.
- While fingers play (`PortTouchOn`) no pointer is drawn and the screen's edge does not scroll. A finger lifted from
  the HUD leaves the pointer at the map's middle, so no tooltip stays.
- The events are kept as they come and gone through at rest, as the window is also pumped while a game frame runs
  on another thread.

`touch.json` in the profile keeps the controls, the two layouts, the screens they were seen on and the saved setups.
A setup's code is `HYT1-` and its text in base64 (`PortTouchCode`); one read is checked and made anew
(`PortTouchFromCode`), so a code can hold nothing but a setup. The live channel's `touch` puts a test's fingers on a
hidden window (`tools.md`); `HYPERION_TOUCH_MM` gives a computer's window its pixels a millimetre.

### The score

The score screen (`front-end.md`, `port_front_score.cpp`) shows every player of a game, and
1.17's own score dialog keeps eight rows, so the game's numbers are read for it here
(`port_score.cpp`), by 1.17's formulas:

- Overview: the units score (`glGameCounts_g` [5] and [6]), the structures score ([12] and
  [13]), the resources gathered (gas and minerals); its score their sum.
- Units: produced ([2]), killed ([4]), lost ([3]); its score [5] and [6]. Structures:
  constructed ([9]), razed ([11]), lost ([10]); its score [12] and [13]. These follow
  `sub_462C10` and `sub_462B20`, whose comments in the source have the two tabs swapped.
- Resources: gas, minerals, and spent, what was gathered less what is on hand, at least 0
  (`sub_462BB0`); its score what was gathered.

`PortScoreGameEnd`, in `main_game_run` before `free_game`, keeps the players of the lobby's
slots (types 1, 2, 10 and 11, neutral left out) with their names, races, colours (the chosen
RGB, or 1.17's colour through the palette), computer levels and teams, and the numbers. A
team comes from the set-up's teams (`HX_OPT_TEAMS`), else 1.17's team game (its captains'
numbers, `GetTeamName`), else a scenario's forces while one holds more than one player.
`ScoreRead` adds what `do_score_dlg` knows at the end (`ScoreEnd`): the result of each slot
from `gbVictoryState` (3 a win, 2 a loss, 5 a draw, 1 dropped), the local player's as
`sub_477270` gives it, the elapsed time, and whether Save Replay is allowed.

1.17 does not keep when a player went out. `PortScoreFrame`, each frame in `gameloop.cpp`,
notes the game's clock the first time a slot's victory state leaves 0, and `PortScoreLeft`
that the local player left (Quit Mission), whose time `PortScoreGameEnd` reads: 1.17's clock
takes a pause back out only when the pause ends, so read in Quit Mission's menu it would
count the menu's own pause. `PortScoreGameStart` forgets them. These only read the game, so
they change no frame.

The screen's order is 1.17's (`score_row_rank`): winners, then the rest, then losers, each by
the tab's score and then by slot (`ScoreBefore`). The count-up is 1.17's too (`sub_4629F0`,
`sub_462F70`): a value counts up at 16 times itself up to 28, 8 times up to 128 and once above
(`ScoreScaleOf`), so a small number does not finish at once, and every 20 ms the count moves
an eighth of what is left, at least 4 (`ScoreStep`).

## Simulation or presentation

Changes what a game frame does, and so plays by Hyperion's rules and is carried in the
replay and the save:

- Players past 7, with the pools, positions and tables that follow: revisions 1 to 9 in
  `src117/h/hxsim.h`. Turned on only by a map's `HXPL` or a Hyperion save. The pools sized
  for the game and unit ids past 2,047 are revisions 4 to 6. A game takes its players over 8,
  rounded up, times 1.17's pools, 8 times for 64 players; the 64-bit build's storage holds 13
  times (`POOL_SCALE_MAX`: 22,100 units and 65,000 images, the most the save's 16-bit counts of
  a pool's slots hold), which only a benchmark's stress run takes (`--bench-pools`,
  `HX_OPT_STRESS`).
- Maps past 256 tiles a side, with their pathing and search budgets: revisions 9, 11 and 13.
- 25,600 paths in a game past 1.17's limits, where 1.17 has 1,024 (`POOL_PATHS_HX`,
  `SaiPathPoolForGame`): revision 15. Past 1,024 units moving at once a unit found no
  path, gave its order up and stood.
- Triggers that name the slots past 11, the leaderboard a record a slot, objectives as a
  player table, Give Units and Set Alliance: revision 10.
- Chosen teams: the option `HX_OPT_TEAMS`. The players are allied by `nTeam` as the game
  starts, with allied victory and shared vision; the replay keeps `nTeam` in its slot records
  and the option in its rule record.
- Computer levels other than Classic: the option `HX_OPT_AI_LEVELS`, with each slot's level
  recorded. Classic is 1.17's AI to the frame.
- Handicaps: the option `HX_OPT_HANDICAP`, with each slot's percent recorded. A game
  where every slot is at 100% records neither and plays 1.17's maximums.
- Mutators: the option `HX_OPT_MUTATORS`, with the game's set recorded. A game with
  1.17's values records neither.
- Formations: the option `HX_OPT_FORMATIONS` (`port_formations.cpp`).
  Every new game of more than 8 players takes it; a smaller game takes it when the set-up's
  Movement chose it (Formations, or Pathing and formations; a room's is the host's, sent to every
  seat as the match's and the launch's `movement`, bit 2, `FormationsChooseNet`), or for a
  launch with no set-up, `--formations on`, `HYPERION_FORMATIONS=1` or the `formations`
  setting, which is also where the Movement pulldown starts.
  A group's move, attack on the ground, attack-move or patrol to a point then gives each unit a
  slot of a block at the point, in place of classic's one point for a group wider than 192
  pixels. The ground block is laid out on the ground its units can reach, so a cliff or a wall
  reshapes it; the flyers' block is clipped to the map (`CUnit::sub_49C5A0`). Each faster unit
  of a block is held to its slowest unit's top speed while its order is still the command's
  (`g_unitPace`, applied in `CFlingy::SetSpeed`; hashed, kept by snapshots and saved in HXST),
  so the group arrives together; one whose way to its slot trails the slowest unit's by more
  than 48 pixels takes its own speed until it is back (`g_unitPaceRec`, kept likewise). Units
  keep classic's paths, except in a game that also has Hyperion's pathing (below).
- A formed group's one route: the option `HX_OPT_FORMATION_WAY`, which a new game with formations
  and Hyperion's pathing takes. A formed command to a point that is not queued searches the
  regions once, from the ground block's middle unit to the point, and from the point to each
  slot's region off that chain (`FormationsRoute`); while a unit's order is the command's and its
  move target its slot, its own region search from a region on the route, or beside one, is
  answered by the route to its slot's region (`FormationsAreaChain`, in `sub_491300`), so the
  block walks one way and searches about a quarter as often. The routes (`g_wayRing`) and each
  unit's (`g_unitWay`) are hashed, kept by snapshots and saved in HXST.
- The movement walk in cells: the option `HX_OPT_CELLS` (`port_cells.cpp`, `h/cells.h`,
  `docs/overhaul/cells.md`). A new single-player game with Hyperion's pathing takes it when it
  is past classic's limits, more than eight players or a map past 256 tiles a side, which is
  where one thread's walk falls behind (`CellsChosenThisGame`). `HYPERION_CELLS=1` or `0` says
  so for any game, then `--pathing cells` (`hyperion` for none), then the `cells` setting; a
  run under the replay harness has cells only when asked. The map is cut
  into cells of 512 pixels, four colours, and `CellsWalk` (from `CUnit::EntityUpdate`) steps
  the units a colour at a time, the cells of one colour on the worker threads, then does what
  the steps put off (the finder's orderings, draw rows, animations, path nodes, sight) and
  steps the tail: the units too large or too fast for a cell, and those whose step came to a
  state a cell does not walk or a search past the cell's reach. A re-path is asked from the
  cell (the region search has a workspace a thread, `sai_PathFindArea.cpp`) and joins the path
  batch at the walk's end. The order is the game's whatever the threads, so a replay recorded
  on 16 plays the same on one (an hxsuite entry's `"workers"`). After the movement the quiet
  part of each unit's order step, what changes nothing but the unit and its sprite (timers, an
  order that counts down, the images' scripts as far as an opcode that reaches further), is
  made ahead on the threads (`CellsQuietSteps`, `CUnit::UpdatePrimaryQuiet`), and the orders'
  walk does the rest of each step (`UpdatePrimaryFrom`). What is quiet is told from the game's
  state alone: the view's part of a step (a selected unit's bars, a circle's flash, the
  circles' and bars' images) is done in the orders' walk, or a game and its replay would step
  differently. The circle walk between the two is decided on the threads
  (`VisionHxCirclesOwed`): it steps only the units whose sprite's seen slots have changed and
  the cloaked ones, the same game as stepping every unit.
  While a thread walks a cell, the step's working globals are that thread's (`h/cellglobals.h`,
  included after the globals' declarations by each file that names them: a file that names one
  without it reads the game's own, which is how the flyers' drift once raced), a draw of a
  random number is the unit's own (`CellRand`: the generator's state as the walk began, the
  frame, the unit's slot, the draw's count), and finder queries come from the grid in the
  orderings' order (`FinderCell*`, `CUnitBounds.cpp`). `HYPERION_CELLS_LOG=1` writes
  `hyperion_cells.log` (units in cells and in the tail, where steps joined the tail, each
  part's time); `HYPERION_CELLS_CHECK=1` tests every unit a cell's query returns against the
  cell's reach, and each sight's stamp and detection search the threads made against the
  walk's own. After the quiet steps the threads also make the attack-target searches of
  the units whose order is to run (`CellsSearchTake`, `CUnit::FindAttackTarget`), which the
  orders' walk takes while the target would still be filed, and a turret's step is quiet
  with its unit's (`CellsQuietTurret`). On the 71,000-unit stress game the units' part of a
  frame went from 62.5 to 25.0 ms and the game's work to 37.2 ms, under a frame at Fastest
  (`docs/overhaul/progress.md`).
- Lanes: the option `HX_OPT_LANES` (`port_pathing.cpp`). A new game that walks in cells
  unasked takes it; `--pathing lanes` asks for cells with lanes and `--pathing cells` for cells
  alone, and `HYPERION_LANES=1` or `0` says so for any game of Hyperion's pathing
  (`PathingLanesChosenThisGame`). Classic walks a ground unit to the middle of the region two
  on along its way, then two further, until its target is three regions off
  (`LocalPathAdvance`). Over open ground the regions are a grid and a way across it is steps
  straight and steps diagonal in any order; each unit's search orders them its own way, so of
  two units side by side one walks down while the other walks across it, and each stops for
  the other. With lanes a unit whose target lies in a straight line over the ground of its
  own area (`PathingLaneClear`: every 16 pixels of the line's first 2,048 with 12 pixels to
  either side, every 32 of the rest) walks the line: its own walk's way is the regions the
  line crosses (`LaneChain`, in `sub_491210`; the computers' searches of the map keep the
  regions' own ways) and its waypoint a point 1,536 pixels on (`PathingLaneWay`), not the
  target itself, since a unit stopped on its way to its target takes that as having arrived.
  Where the line is not clear, or the target nearer than that, the unit walks as classic
  does. The line is read from the map's regions alone, so the walk is the same on any number
  of threads, and the answers are kept in a table by the line's two points
  (`PathingLaneClear`, 32,768 entries, an entry held while read or written): a path's request
  asks of the same line four times, for its regions and its waypoint as the request is made
  on a cell's thread and both again when its unit moves with the answer, and a unit that
  stands asks again the next frame. The table is the map's for as long as its regions are not
  written again (`g_dwRegionsWritten`). On a map of 1,024 tiles an army of 1,250 marched at 55 to 70% of its units'
  speed with a sixth of them standing, and with lanes at 81 to 94%
  (`docs/overhaul/progress.md`).
- Group attack: the option `HX_OPT_GROUP_ATTACK` (`port_groupattack.cpp`), which every new game by Hyperion's rules records. The command 0x8E
  names up to 255 enemies, in chunks as a selection's 0x8C is; every selected unit that can hit
  one of them holds the list, and `GroupAttackFrame`, before the units' frame, gives each its next
  target when its own is dead or gone. The choice (`Pick`) counts the pixels to walk, what the
  weapon loses on the target's size and the units already enough to kill it, with what can fight
  back before workers and the unarmed, and those before buildings that cannot. `CUnit::sub_420770`
  leaves an order whose target died alone while its unit holds a list (`GroupAttackHolds`, which
  only reads, as the walk may be on several threads). A selected unit with nothing it can hit
  attack-moves to the box's middle, and workers are left out unless only workers are selected. A
  queued box waits its turn in the unit's queue, and any other order given without shift ends it. The
  lists and records are hashed, kept by snapshots and saved in HXST. The box itself is
  `usel.cpp`'s (`usel_attack_start`, from the right button's press on the map): it draws and
  gathers, and a box with no enemy in it is an attack-move to its middle. The setting
  `groupAttack` decides whether the player's right button makes a box, and makes a new
  single-player game one by Hyperion's rules.
- Crowds: the option `HX_OPT_CROWDS` (`port_pathing.cpp`, `CUnit::PathCheckIllegal`). A new
  game that walks in cells takes it, and `HYPERION_CROWDS=1` or `0` says so for any game of
  Hyperion's pathing (`PathingCrowdsChosenThisGame`). A unit that finds itself standing on
  another (a lurker surfaced under it, a unit made where one stands) looks for a free place
  beside the other and steps there (path states 0xC and 0xD). When the other is itself moving
  off, or no place is free, it stays, and classic then starts its walk to its target again: a
  search over the regions and one round the units by it, for a path the next frame's step
  drops, since the unit still stands on another. In an army packed solid each such unit sets
  off those it steps onto, and with lurkers among 90,000 units 11,000 were in those two states
  every frame, each searching for a path none of them walked: the units' part of a frame rose
  from 47 ms to 120 ms while the armies fell from 82,000 to 37,000. With crowds the unit that
  stays waits in state 0xC and looks again the next frame, without the path, and the two
  states are walked in the cells: what they read lies by the unit, the one-step path to the
  free place is made at the walk's end in the walk's order (`CellPathStep`), and a step that
  would reach further joins the tail (the search round a unit wider than a cell's own, a new
  move target that asks the computer's transports or lets go of a unit followed). The same
  battle then keeps the units' part at 36 to 44 ms, with the tail at 1 ms a frame.
- Pathing: the option `HX_OPT_PATHING` (`port_pathing.cpp`, `docs/overhaul/README.md`,
  "Paths"). A new game takes it when the set-up's Movement chose it (Hyperion pathing, or
  Pathing and formations; a room's by the host, bit 1 of `movement`, `PathingChooseNet`), or
  for a launch with no set-up, `--pathing hyperion`, `HYPERION_PATHING=1` or the `pathing`
  setting. A unit's search for a way round a collision
  (path states 0x13, 0x17 and 0x18) then has 100 entries and a queue of 60 in place of the
  map's budget (`PathingLocalNodes`, read by `LocalPathSearch`); it ends on its best step, and the
  next waypoint searches again. About 45% more game frames a second in the 50,000-unit
  stress game (`docs/overhaul/README.md`, "Paths"). Under Hyperion's pathing every local
  search a handler's `PathFollow` would make in the movement walk is answered with the others
  after it (`port_pathbatch.cpp`): a unit at that point, its turret then moving with it when it
  moves again (`PathBatchStood`; the re-path handlers,
  `PathFollowPath`, `PathStartPath` and path state 0x16) makes its request as `PathFollow`
  and `sai_path_waypoint` would without changing anything and stands; after the walk the requests are searched on the worker threads against the units
  as the walk left them, each thread in a storage of its own (`port_pathwork.h`), and the
  units that stood move again in the walk's order, each handler taking its answer where its
  search runs (a request that no longer matches searches there). Each moves again with the
  resolver's unit (`sgpResolveCollisionUnit_g`) as it found it when it stood: a unit with no
  path searches with the one an earlier unit of the walk left there. Nothing waits past the
  frame, and the answers do not depend on the threads: a game recorded on 16 threads plays
  back the same on one. `HYPERION_PATH_BATCH_LOG=1` counts where the searches went. The
  region searches (`sub_491300`) a request made as it was taken are kept, and the same
  searches as its unit moves again take their answers instead of searching again: the
  search reads only its two points and regions and the map's fixed regions.
  In any pathing each unit's last two region searches are kept by its slot too
  (`PathAreaLast`, cleared by `game_init`), and a search with the same points and regions takes
  the answer: on the 75,000-unit game half a frame's searches repeat one their unit made before.
  Not while the AI's choke search (`choke.cpp`) has taken regions out of their neighbours' path
  lists, from `TAreaFixup::CreateNodes` to `realize_fixups` (`g_bAreaFixupsOpen`): the map's
  regions are fixed only outside it.
  `HYPERION_PATH_AREA_CHECK=1` searches anyway and compares.
  The path's scout predicts each unit near a mover 30 steps ahead (`PredictMovement`), and a
  unit moved by its script runs its walk script dry at each step. Run dry, a script reads only
  its bytes, its cursor, whether its image is its sprite's main one and the unit's speed
  modifier at each move, so the move bytes it gives and the cursor it ends at are kept by the
  cursor it starts from (`PathStepsSlot`, cleared by `game_init`) and shared by every unit
  starting there; a run that draws a random number (`randcondjmp`) is not kept.
  `HYPERION_STEPS_CHECK=1` runs the script as well and compares.
- EUD maps: the option `HX_OPT_EUD`, revision 16. A new game on a map whose triggers reach
  memory takes it; every death count then goes through the address map.

Changes the game that is played but is not a rule, because the result is set up before frame
0 and is already recorded where a replay reads it: the chosen start locations (`--starts`, the
skirmish screen's by-slot starts, which steer `ShuffleStartSlots`), and which races and how
many computers a launch seats.

Presentation only, and compatible with vanilla replays:

- Player colours: 1.17's twelve, the ramps past them and full RGB colours (`HXRG`, `COLR`
  version 2, `PlayersChooseColourRgb`).
- The controls, since a key picks a button or a command and the command is what the replay
  records; and Hyperion's own function keys for art, view width, zoom,
  following a unit, replay TV and the debug overlay.
- The whole trainer. A line is a command stream, so each line is a game Hyperion plays
  ordinarily; the snapshots are raw copies of state put back into the same game, and the
  replay the game records is the line it ends on. The screen draws over the frame.
- `port_pathstats.cpp`'s counters, which the game never reads.
- The score's numbers and the times players went out (`port_score.cpp`), read from the game
  and never written into it.

## Settings and environment variables

| Name | Where | What |
|---|---|---|
| `rules` | `settings.json`, `hyperion` | `classic` (or `1.17`) makes new games play by 1.17's rules; anything else, or none, Hyperion's, the default since 2026-10-22. `--rules` overrides it; a game past 1.17's limits plays by Hyperion's whatever it says, and a game over the network by the rules its room's launch names (`src117/h/hxrules.h`) |
| `keyArt`, `keyView`, `keyZoomOut`, `keyZoomIn`, `keyZoomReset`, `keyZoomFit`, `keyFollow`, `keyTv`, `keyDebugView` | `settings.json`, `hyperion` | where Hyperion's own keys were kept before; read only while the profile's `hotkeys.json` has no `binds` |
| `scheme`, `layout`, `fast`, `card`, `binds` | `profiles\<name>\hotkeys.json` | the scheme (`classic`, `grid` or `wasd`), the command buttons' layout (`classic`, `grid` or `right`), Shift to scroll faster, commands' own keys by `stat_txt` id, and the keys of each action that differ from the scheme's; `accel` and `keys` of older files are still read (`port_controls.cpp`) |
| `scheme`, `names`, `sticks`, `feel`, `buttons` | `profiles\<name>\controller.json` | a controller's scheme (`onejob`, `panel` or `mouse`), the names its buttons go by (`auto`, `xbox`, `nintendo`, `playstation`), what each stick does (`pointer`, `map`, `aim`, `none`), the times, speeds, dead zone and pull, and the buttons' rules when they differ from the scheme's (`port_pad.cpp`) |
| `HYPERION_TRAINERTEST=<period>,<back>` | environment | the trainer's self-test: at every period'th frame first reached, go back that many frames and watch the line again; every frame played twice must hash alike (`trainertest.txt`) |
| `HYPERION_TRAINER_SEAT=<slot>` | environment | with `--trainer --replay`, the recorded seat the player takes over |
| `HYPERION_EUD=continue`, `trace`, `map`, `dat` | environment | in an EUD game: go on past an access no item serves, dropping it (`continue`), also log each trigger node run (`trace`), log each item of the address map and any bytes of it Hyperion's data does not cover (`map`), or read every .dat field as the map would as its triggers first run and log those that differ from their files (`dat`: a map's unit settings, 1.17's own rewrites such as units.dat's target range, the sound and portrait tables 1.17 turns into pointers; a column of ids Hyperion keeps in 16 bits reads as its low byte); `hyperion_eud.log` |
| `formations` | `settings.json`, `hyperion` | `on` starts the set-up's Movement with formations, and gives a launch with no set-up of 8 or fewer players formations; `--formations on\|off` and `HYPERION_FORMATIONS=1\|0` override it. A game of more than 8 always has them |
| `pathing` | `settings.json`, `hyperion` | `hyperion` starts the set-up's Movement with Hyperion's pathing, and gives a launch with no set-up Hyperion's pathfinder. Without it a game has classic's, but for one past classic's limits (`HxLimits`: more than 8 players, or a map past 256 tiles a side), which has Hyperion's unless its Movement says Classic; `--pathing classic\|hyperion` and `HYPERION_PATHING=1\|0` override it |
| `groupAttack` | `settings.json`, `hyperion` | 1 makes a right-button drag a group attack (Settings, Gameplay features), and a new single-player game one by Hyperion's rules; off by default |
| `cells` | `settings.json`, `hyperion` | `on` or `off`: whether a new single-player game of Hyperion's pathing walks its movement in cells on every core; without it, a game past classic's limits does. `HYPERION_CELLS=1\|0` and `--pathing cells\|hyperion` go before it |
| `HYPERION_PATH_BUDGET=117` | environment | keeps 1.17's search budgets on a map past 256 tiles, for `pathbench`'s comparison; recorded as `HX_OPT_PATH_BUDGET_117` |

Trainer sessions are written to `Trainer\Sessions` in the data folder; the logs are
`hyperion_ai.log`, `hyperion_trainer.log`, `hyperion_keys.log`, `trainertest.txt` and, for
an EUD game, `hyperion_eud.log`.

## Integration points

- `glues.cpp`, `RunGlues`: `PortLaunch`, once, where 1.17's mission skip starts a campaign
  mission. `game.cpp`, `game_init`: `RulesForGame`, `TeamsAlliances`, `ModRacesForGame`,
  `AiForGame`, `PoolsForGame`, before the pools are built; `game_minimap_init` calls
  `PoolsForGame` too.
- `main.cpp`, `main_game_run`: `PortScoreGameEnd` before `free_game`, and `SessionAfterGame`
  after it, before the other after-game hooks. `game.cpp`: `PortScoreGameStart` after
  `sub_461E00`. `gameloop.cpp`: `PortScoreFrame` after `PortLabFrame`. `opt_dlgs.cpp`,
  `quit_to_menu_respond`: `PortScoreLeft`.
- `game.cpp`, `SinglePlayerMeleeInitGame`: `PlayersSeatsBegin`, the extra computers,
  `TeamsSeat`, `AiSeat`. `uiSingle.cpp` notes each computer's seat with `PlayersSeatNote`,
  `net_slot.cpp` the start shuffle with `PlayersShuffleNote` and `TeamsStartFor`.
- `gameloop.cpp`: `PortTrainerFeed` at the top of each turn, `AiFrame` inside
  `gameloop_update_game`, and at a frame's end `PortSnapFrame` then `PortTrainerFrameEnd`;
  `PortTrainerSeeking` is what makes the loop run frames at once and draw nothing.
  `net_record.cpp`: `PortTrainerCommand`, one call a recorded command.
- `maphdr.cpp`: the `HXPL`, `HXRG` and `HXTE` handlers, and the size refusal above
  `MAP_SIDE_MAX`. `event_Win.cpp`: `accel_apply_profile` and the trainer's key handler.
  `statcmd.cpp`: `PortCardKey`. `game_evt.cpp`: `PortKeyGroup`.
- `port_rules.cpp`: `TeamsThisGame`, `AiChosenThisGame`, `HandicapChosenThisGame` and
  `MutatorsChosenThisGame` decide the rules and the options a new game records.
  `port_hxsave.cpp` and `port_hxreplay.cpp`: `PlayersSaveSetUp`, `PlayerTablesSave`,
  `AiProfilesSave`, `HandicapsSave`, `MutatorsSave` and the trigger lists of the slots past 7.
- `game.cpp`, `game_init`: `HandicapForGame` after `AiForGame`. `CUnitInit.cpp`,
  `CUnit::SetPlayer`: `HandicapOwnerChanged`. Every read of a player's unit's maximum life or
  shields in `lang/` (marked `Hyperion: a player's handicap` at its include):
  `HandicapLife`, `HandicapShields`.
- `game.cpp`, `game_init`: `MutatorsForGame` after `HandicapForGame`, then for a new game or a
  replay `gametype_mutator_resources`, since `game_ui_init` sets the start resources before the
  rules and the mutators are known. The mutators' reads, each marked ``: `count.cpp`
  (`count_unit_complete`, `count_init`), `SAI_Build.cpp`, `statdraw.cpp`, `placebox.cpp`,
  `gametype.cpp` (`gametype_mutator_resources`), `CUnitInit.cpp`,
  `maphdr.cpp` and `CUnitHarvest.cpp` (`CUnit::GetHarvest`).

## Gotchas

- `HXTE` has one quad word a trigger, bit n for slot n, so a trigger can be given slots up to
  63. Slot 64, the last of `PLAYERS_MAX`, cannot be named there, and `TryAddTriggerHx` skips
  it; it is still reached through the groups.
- The set-up's rows are not slots. Row 0 is the person and row `1 + k` the k-th computer
  seated, and the start shuffle moves the records afterwards, so every lookup from a slot back
  to a row goes through `PlayersSeatedComputer`, which returns -1 in a multiplayer team game
  because that seats by team.
- `port_session.h` includes `playerlimits.h` and nothing else, so `main.cpp` can include it:
  `main.cpp` declares 1.17's `fopen`, `fclose` and `fputc` itself, which clash with the
  standard headers `port_ai.h` brings. A row keeps its computer's level and style as two bytes
  for that reason, not as an `AiProfile`.
- `--computers` accepts up to `PLAYERS_MAX - 1`, that is 63, on a map with the slots for
  them; `../hyperion-exe.md` still says 15, which was true when `PLAYERS_MAX` was 16. With no
  `--computers` at all, `PlayersSetExtraComputers(-1, ...)` means one computer in each slot
  past 7 the map opens, of the race the map gives it, which is not the same as asking for
  zero.
- `AiVisionRefresh` clears the square map's bits for slots 0 to 7 and the port's hidden and
  unexplored sets for the slots past 7; the two halves are separate code paths, so a change to
  one needs the other. `AiAttackAllowed` measures the first-attack delay in
  `g_dwElapsedTime` ticks, which are 16 frames, converted with the Fastest frame time, so at
  another speed the delay is the same number of game frames, not the same minutes.
- A sprite's sight is in two parts, the byte of the slots 0 to 7 (`bVisibilityFlags`) and the
  set of the slots past 7 (`VisionHxSpriteSet`), and `CSprite::SetMask(0)` empties the set
  with the byte. The three that work a sprite's sight out (`CThingy::CalcVisibility`,
  `UpdateVisibility`, `sub_417C10`) put the set back after a `SetMask(0)`: without that a
  sprite the first eight slots had just lost sight of was seen by no slot until its next
  step, and at each refresh of the sight (every 100 frames, `sub_46C180`) some hundreds of a
  large game's units were not drawn for one frame. The sets are part of the state a replay
  is checked by, so this is the option `HX_OPT_SPRITE_SIGHT` (`hxrules.h`), which every new
  game records; a replay or save without it empties the set as it was recorded.
- A trainer seek drops what the player ordered while it runs (`PortNetKeepSyncs` keeps only
  the sync bytes), and `PortTrainerCommand` ignores commands during a seek. Code that assumes
  every local order reaches the game must check `PortTrainerSeeking`.
- The trainer's snapshots cover the port's own game state only where a static has been
  registered with `PORT_SNAP_KEEP` or `PortSnapStatic`. New port state that the simulation
  reads has to be registered, or a rewind will not put it back.
- `port_trigrun.cpp` writes map locations 254 and 255, so a map that uses all 255 loses those
  two. `PoolsForGame` sets `g_posShift` with the pool sizes, so the position width and the
  pools change together.

## Open items

- Play styles for the computer player (stage D) and the improvements of stage E; the
  menus list styles but `AI_STYLES` has one entry.
- Text, sounds, the view and the other trigger actions aimed at a person still act for slots
  0 to 7 only, briefings run for those slots, and the leaderboard dialog shows its first eight
  records ("Not done"); the alliance and vision dialogs keep eight rows, still to come.
  The score screen shows every player.
- Maps past 1,024 tiles, and the pathing that would scale rather than coarsen, are not
  planned; 512 tiles and 32 players are the scope
  held today. The AI's areas stay 2,500 a nation. Its six pools grow with the unit table in a
  game past 1.17's limits or table (`h/aipools.h`), and each AI frame plans a nation
  and serves 333 captains for each 8 slots (`PlayerAiTurns`, revision 17), so a computer keeps
  1.17's pace with up to 64; its decisions are 1.17's.
- Multiplayer is rebuilt separately; nothing here crosses to another client.
- EUD maps: all 794 of StarCraft: Remastered's ranges are served; for 7 of them,
  Remastered's own state that Hyperion has no counterpart for, a map's bytes are kept for it
  and may read differently than in Remastered. 1.16.1's memory as a game
  starts needs a Remastered install. Map text in UTF-8 and CP949 is drawn, in the game and on
  the skirmish screen (`render.md`, map text).

## Further reading

- Engine docs: `../maps.md` (maps and players, and what differs past 256 tiles),
  `../hyperion-exe.md` (the program and every command-line option), `../replay-test.md` (the
  gate), `front-end.md` (the screens that set a game up).
