# The front end: Hyperion's own menus

## Overview

Everything outside a game is Hyperion's own code, drawn by the port at the window's own
resolution: the home screen, the campaign screen, the skirmish set-up, the replays list,
Settings, the Mods library, the player card, Patch Notes, and the benchmark, trainer and AI
lab screens the mods add. None of it is 1.17's dialogs. It sits in 1.17's glue state machine by
standing in for the screens that machine would run: a port function is called where a glue
screen would load its `rez\*.bin` dialog, runs its own loop until the player chooses, and
gives back the result 1.17's dialog would have given, so everything downstream is the game's
own code.

Three layers:

- `port_ui.cpp`, the drawing layer: primitives for the graphics card (`UiPrim`), text out of
  one glyph atlas, pictures out of a picture atlas, Clay for layout, and per-element motion.
- `port_frontkit.cpp` and `port_frontlobby.cpp`, the kit: the themed colours, StarCraft II's
  controls drawn by hand, the frame's input, and the pieces the lobby-style screens share.
- `port_front.cpp` and the `port_front_*.cpp` screens: the loop that runs them, the home
  screen, Settings and Mods, and the screens themselves.

Presentation only. Nothing here reaches the simulation: a game the front end sets up is made
by the same game functions 1.17's own screens call, so the replay suite is unaffected.

## Status

Built: the UI layer, the
home screen (the "Orbit hub" design), Settings and the theme, single player
(campaign, skirmish, replays, Load Game), and the motion. The front end is the default; the
setting "Hyperion's menus" (`hyperion`/`menus`) or `HYPERION_FRONT` turns it off, and it needs
the GPU presenter, without which 1.17's menus run instead (a browser build has none).

1.17's own screens still show for the title screen at start, the mission briefings, the
multiplayer ID screen, and 1.17's own multiplayer screens, reached from Multiplayer's The
Original's Screens. The score screen after a game is Hyperion's since 2026-10-21, and
the game menu over a game since v0.6.12-beta: its End Mission, Help, Tips and Mission
Objectives, Settings in Options' place, Save Game and Load Game, Victory and Defeat, and
Alliances and Messaging.


## Screens

| Screen | File | How it is reached |
|---|---|---|
| Home (nav bar, hero, world plate, notifications, taskbar) | `port_front.cpp` (`Home`), `port_front_home.cpp` (`NavBar`, `Hero`, `Plate`, `News`, `Taskbar`) | `do_main_dlg` calls `PortFrontMainMenu` |
| The Menu (F10) | `port_front_home.cpp` (`MenuPanel`, `kDrop`) | F10, the taskbar's Menu button |
| Settings | `port_front_settings.cpp` (`SettingsDialog`, `kSettings`, `kTabs`) | the Menu's Settings (O) |
| Settings' menu colours and their picker | `port_front_theme.cpp` (`ThemeGroup`) | Settings, Menus and language |
| Settings' HUD tab: the designs, the chosen one's settings and its live picture | `port_front_hud.cpp` (`HudTab`); see the HUD's doc | Settings, the HUD tab (H) |
| Settings' Controls tab: the schemes, the keys, the command buttons | `port_front_controls.cpp` (`ControlsTab`) | Settings, the Controls tab (O) |
| Mods | `port_front_mods.cpp` (`ModsDialog`) | the nav bar's Mods (D) |
| Patch Notes | `port_front_notes.cpp` (`NotesDialog`) | the Menu's Patch Notes (P), or a notification |
| Player card, Create a Profile, the profiles dialog, Import StarCraft IDs | `port_front_profile.cpp` (`ProfileScreen`, `ProfilesOpen`) | the avatar, the card tab or Y; `ProfileGate` before Campaign, Skirmish or Replays |
| Campaign: the episodes, then an episode's missions | `port_front_campaign.cpp` (`CampaignScreen`) | `do_cmpgn_dlg` and `do_xcampaign_dlg` call `PortFrontCampaign` |
| Load Game | `port_front_load.cpp` (`LoadGameDialog`) | L or Load Game on the campaign screen; over a game, the game menu's Load Game and Save Game (`GameSavesOpen`) |
| Skirmish: Choose a Map, then the set-up | `port_front_skirmish.cpp` (`SkirmishScreen`) | `do_create_dlg` calls `PortFrontSkirmish` in Play Custom's place |
| Replays | `port_front_replays.cpp` (`ReplaysScreen`) | `do_create_dlg`'s replay mode calls `PortFrontReplays` |
| Multiplayer: the rooms, the host's console, a room, a match's lobby | `port_front_lan*.cpp` | the nav bar's Multiplayer (M); see the LAN doc |
| The benchmark's set-up and runs | `port_front_bench.cpp` (`BenchScreen`) | the home screen's button while the benchmark mod is active |
| The trainer's entry and sessions | `port_front_trainer.cpp` (`TrainerScreen`) | the home screen's button while the trainer mod is active |
| The AI lab: its farm and its games | `lab/port_front_lab.cpp` (`LabScreen`); see the lab's doc | the home screen's button while the AI lab mod is active |
| The score screen | `port_front_score.cpp` (`ScoreScreen`) | after a game, `do_score_dlg` calls `PortFrontScore` |
| The game menu over a game: End Mission and its confirms, Help, Keystroke Help, Tips, Mission Objectives; Settings, Save Game and Load Game; Victory and Defeat; Alliances and Messaging | `port_front_gamemenu.cpp` (`GameMenuPanel` and the other panels; Settings' and Load Game's own code for those three); a layer over the game (`render.md`) | F10, Alt+M, the console's or a HUD's Menu button, Alt+Q, Alt+X, Alt+H, F1, Alt+O, Alt+S, Alt+L, the tips at a game's start, the game's end, and the buttons beside the minimap: every way 1.17 opens those dialogs (`modeless_dlg_startup`) |

Home, campaign, skirmish, replays, multiplayer, bench, trainer, lab and score are screens: one
of them is up at a time (`g_nScreen`), under the same nav bar. Settings, Mods, Patch Notes, the player
card, the profiles dialog and Load Game are panels and dialogs over the screen that is up.
The nav bar and the Menu work on every screen but the score screen, which has only the Menu's
Exit Game (`Enabled`; the user, 2026-10-26): Settings and Patch Notes open over the screen
that is up, and a section's tab goes to that section. Skirmish, replays and the campaign run
in loops of their own inside 1.17's screens, so `Choose` ends that loop as its Home would and
names the section in `g_pszSwitch`; `PortFrontMainMenu` chooses it before it draws a frame of
home, so the bar goes from one section to the other with no home between. Bench, trainer,
Multiplayer and the lab are inside home's loop and just set the screen. The bar's underlined
letters work on home alone; past it those keys are the screen's own. They are left out of a
frame that has its choice (`g_nChoice`): the last frame of a section left for another is home's,
and the presenter keeps it up.
A switch between sections is one motion (the user, 2026-10-26: it felt "like a webpage changing
a page"). The bar's choice (`NavPick`) fades what the screen shows out over 0.12 s before
`Choose` takes it; 1.17's screens on the way from one loop to the next stay unseen behind the
last frame, since `FrontHandBack(true)` has the presenter keep it (`PortPresentFrontKeep`, until
the next `PortPresentFrontBegin`, 1.5 s at most), where they showed a frame or two of black; and
the screen that comes up fades in and rises 10 units over 0.25 s (`SwitchIn`). The nav bar, the
profile's card, the taskbar and the world stay as they are throughout. The fades step by at most a
30th of a second a frame, so a screen's slow first frame (83 ms for the campaign's art, the first
time) does not take them in one step. The log says how long 1.17's screens took ("back from
1.17's screens in N ms", 1 to 6 ms) and the first two frames' times.
The Menu holds Remastered's main-menu entries in Remastered's order, and the home screen has
the world's name bottom left and the notifications bottom right. The game menu is not one of
the screens: it is drawn over a game, outside the screens' loop ("The game menu" below).

## Key files

| File | What it holds | Key functions |
|---|---|---|
| `src117/port/front/port_front.cpp` | the screen loop, the nav's dispatch, the keys, the entrance and leaving motions, the menus' planet quality, the front end's log; the window's input and a frame's start and end, which the game menu shares | `PortFrontMainMenu`, `PortFrontSkirmish`, `PortFrontReplays`, `PortFrontCampaign`, `PortFrontStartMode`, `PortFrontWndMsg`, `FrontOn`, `FrontInputMsg`, `FrameBegin`, `FrameEnd`, `RunScreen`, `Home`, `Keys`, `Choose`, `ScDialog` |
| `src117/port/front/port_front_home.cpp` | the home screen's pieces and their custom draws, and the panel the Menu and the game menu share | `NavBar`, `Profile`, `Taskbar`, `MenuPanel`, `ScPanel`, `ScMenu`, `Hero`, `Plate`, `News` |
| `src117/port/front/port_front_gamemenu.cpp`, `port_gamemenu.h` | the game menu over a game: its panels, its layer, and what 1.17's code calls; the header is what `lang/` includes | `PortGameMenuFor`, `PortGameMenuDrop`, `PortGameMenuStep`; in `lang/`: `PortGameMenuRead`, `PortGameMenuDo`, `PortObjectivesText` (`opt_dlgs.cpp`), `PortHelpOpen`/`Line`/`Close` (`help.cpp`), `PortTips*` (`tips.cpp`), `PortGameEnd*` (`VictDlg.cpp`), `PortAllies*` and `PortMessages*` (`filters.cpp`) |
| `src117/port/front/port_front_settings.cpp` | Settings: the rows, what each reads and writes, the dialog and its controls, its keys, the live channel's settings; over a game, what it greys and its Accept out of the frame | `kSettings`, `ReadSetting`, `WriteSetting`, `SettingsOpen`/`Accept`, `SettingsDialog`, `SettingsKeys`, `Locked`, `SettingsGameStep`, `PortSettingsLiveJson`, `PortSettingLiveSet` |
| `src117/port/front/port_front_controls.cpp` | Settings' Controls tab: the scheme being edited, its keyboard, the key rows and their capture, the command buttons of a unit, what a change took and its Put it back | `ControlsTab`, `ControlsTabOpen`, `ControlsTabAccept`, `ControlsTabKeys`, `ControlsTabChanges` |
| `src117/port/front/port_front_pad.cpp` | the Controls tab's Controller half: the scheme being edited, the drawn controller, the feel, the sticks and the buttons' rows, a row added | `PadTab`, `PadTabOpen`, `PadTabAccept`, `PadTabKeys` |
| `src117/port/front/port_front_low.cpp` | the Controls tab's Lower screen page: the three layouts as cards, how the orders stand, the button that turns the page | `LowTab`, `LowTabOpen`, `LowTabAccept` |
| `src117/port/front/port_frontfocus.cpp` | a controller in the menus: the selected element and the d-pad's moves, the button each control wears, the icons, the ring, the line of hints | `PadSee`, `PadClicked`, `PadLayer`, `PadStart`, `PadWears`, `PadIconDraw`, `PadDraw`, `PadFrameEnd` |
| `src117/port/front/port_front_touch.cpp` | the Controls tab's Touchscreen half on a device: the way to play, what each touch does, the feel | `TouchTab`, `TouchTabAccept`, `TouchTabTake` |
| `src117/port/front/port_front_hudlay.cpp` | its HUD layout page: a picture of the screen whose parts are moved and sized, their rows, and Edit full screen | `HudLayPage`, `HudLayWideDraw`, `HudLayAccept`, `HudLayTake` |
| `src117/port/front/port_front_setups.cpp` | the saved setups: the layouts and the controls under a name, copied and added as a code | `SetupsBox`, `SetupsAsk`, `SetupsAccept` |
| `src117/port/front/port_fronttouch.cpp` | a finger in the menus: a drag scrolls the page or list under it, a flick goes on a moment | `TouchMessage`, `TouchFrameBegin`, `TouchPixels`, `TouchRows` |
| `src117/port/front/port_front_load.cpp` | Load Game over the campaign screen, and over a game the game menu's Load Game and Save Game; `lang/save_dlg.cpp` sends what they choose | `LoadGameOpen`, `LoadGameDialog`, `LoadGameKeys`, `GameSavesOpen`, `GameSavesStep`; in `lang/`: `PortGameSave`, `PortGameLoad` |
| `src117/port/front/port_front_mods.cpp` | the Mods screen | `ModsOpen`, `ModsDialog`, `ModsKeys` |
| `src117/port/front/port_front_internal.h` | what those four share, in `namespace Front`: `SCREEN_*`, the nav's and Settings' tabs, the screens' state, the functions one calls in another | |
| `src117/port/front/port_ui.cpp`, `port_ui.h` | primitives, the glyph and picture atlases, Clay's draw, the per-element motion, the eases | `UiBegin`, `UiLayoutBegin`/`End`, `UiFill`/`FillAdd`/`Gradient`/`Ring`/`Line`/`Blur`, `UiText`, `UiPictureSet`, `UiPicture`, `UiMotionSet`, `UiEase`, `UiSpan`, `UiPrims` |
| `src117/port/front/port_clay.cpp` | Clay's implementation, compiled once as C++20 | (`CLAY_IMPLEMENTATION` only) |
| `src117/port/front/port_text.cpp`, `port_text.h` | Hyperion's text in the player's language: the catalog for the language chosen, the plural rules, the slots | `PortText`, `PortTextC`, `PortTextN`, `PortTextF`, `PortTextNF`, `PortTextFill`, `PT_`, `PTC_`, `PortTextLocale`, `PortTextLanguages` |
| `src117/port/front/port_frontkit.cpp`, `port_frontkit.h` | the themed colours, Clay without its macros, SC2's controls, the frame's input, the theme solver | `Open`, `Close`, `Text`, `TextGlow`, `Over`, `Clicked`, `DoubleClicked`, `Key`, `Custom`, `FileDate`, `Thousands`, `Elide`, `GameTypeName`, `kDot`, `Sc`, `Fs`, `Box`, `Spacer`, `DialogTitle`, `WheelRows`, `WheelPixels`, `ScButton`, `ScCheck`, `ScMini`, `ScMiniTab`, `ScEdit`, `ThemeApply`, `ThemeShow`, `LayoutCheckBegin`/`End` |
| `src117/port/front/port_frontlobby.cpp`, `port_frontlobby.h` | what the lobby-style screens share: boxes, pulldowns, segments, tips, dialogs, the slot colours, a map's picture; the set-up screens' panels, option rows and players' rows, their Team and Quick layout choices, and a map's team layouts | `InnerBox`, `At`, `Well`, `BoxTitle`, `Pulldown`, `PulldownCloseOutside`, `PulldownKeys`, `Segments`, `TipOn`, `DrawTip`, `DialogOpen`, `MapPictureRead`, `MapPreview`, `kSlotColours`, `InBox`, `OptionRow`, `OptionName`, `SlotGround`, `SlotNumber`, `SlotShade`, `TeamChoices`, `QuickLayoutChoices`, `MapLayouts`, `LevelNames` |
| `src117/port/front/port_frontscreens.h` | what each screen offers the loop, the `FRONT_*` results, `SkirmishGame` and `SkirmishHost` | (declarations) |
| `src117/port/front/port_front_skirmish.cpp` | the map browser and the set-up: slots, colours, teams, game options, rules | `SkirmishOpen`, `SkirmishScreen`, `SkirmishKeys`, `SkirmishResult`, `SkirmishGameNow`, `StartGame` |
| `src117/port/front/port_front_colours.cpp`, `port_front_colours.h` | the colours a row may take: the game's 65, how the game draws a colour, the clash rule, the Any colour field | `ColourName`, `ColourRgb`, `ColourOrder`, `ColourLookOf`, `ColourGap`, `ColourCloseOn`, `ColourAnyField`, `ColourAnyValues`, `ColourAnyTyping` |
| `src117/port/front/port_front_mutators.cpp`, `port_front_mutators.h` | the set-up's Mutators tab, its tabs over the right column and the options' word on the mutators | `MutatorsViewTabs`, `MutatorsTab`, `MutatorsSummary`, `MutatorsTabKeys` |
| `src117/port/front/port_front_modes.cpp`, `port_front_modes.h` | the modes in the set-up: their entries in the Game type list, the chosen one's own tab with the map beside it, and Game Options' card of what it changed, drawn from a mode's declaration alone (`../data/port_mode.h`) | `ModesTypes`, `ModesWhyNot`, `ModesChoose`, `ModesTab`, `ModesTabBox`, `ModesSummary`, `ModesTabKeys`, `ModesChanged`, `ModesChosen`, `ModesChosenName`, `ModesTypeName`, `ModesRulesNote`, `ModesAny`, `ModesRemember` |
| `src117/port/front/port_front_campaign.cpp` | the episode cards with 1.17's Smacker figures, an episode's missions and cinematics | `CampaignOpen`, `CampaignScreen`, `CampaignGluesMode`, `CampaignWatchStart`, `CampaignDone`, `CampaignReread` |
| `src117/port/front/port_front_replays.cpp` | the replays list | `ReplaysOpen`, `ReplaysScreen`, `ReplaysResult`, `ReplaysKeys` |
| `src117/port/front/port_front_score.cpp` | the score screen after a game: the head, the tabs, the rows and their densities, the team modes, the count-up and its sounds, the sort and the mark, Save Replay; the numbers are `port_score.cpp`'s (`gameplay.md`, "The score") | `ScoreOpen`, `ScoreScreen`, `ScoreKeys`, `ScoreResult`, `ScoreClose`, `PortFrontScore` (in `port_front.cpp`) |
| `src117/port/front/port_front_load.cpp` | Load Game, over the campaign screen | `LoadGameOpen`, `LoadGameDialog`, `LoadGameStarted`, `LoadGameKeys` |
| `src117/port/front/port_front_profile.cpp` | profiles: the card, the forms, the profiles dialog, importing 1.17 IDs | `ProfileCurrent`, `ProfileGate`, `ProfileToggle`, `ProfileScreen`, `ProfileKeys`, `ProfilesOpen`, `ProfileCountGame`, `ProfileSetLastRace` |
| `src117/port/front/port_front_notes.cpp` | the build's release notes: the home screen's toasts and the Patch Notes window | `NotesToasts`, `NotesToast`, `NotesOpen`, `NotesDialog`, `NotesKeys`, `NotesVersionLine` |
| `src117/port/front/port_front_theme.cpp` | Settings' theme presets and the custom colour picker | `ThemeGroup`, `ThemePickerReset`, `ThemePickerTyping` |
| `src117/port/front/port_front_bench.cpp` | the benchmark mod's screen | `BenchOpen`, `BenchScreen`, `BenchResult`, `BenchTake`, `BenchCameBack` |
| `src117/port/front/port_front_trainer.cpp` | the trainer mod's screen, hosting the skirmish set-up | `TrainerOpen`, `TrainerScreen`, `TrainerResult`, `TrainerTake`, `TrainerCameBack` |
| `src117/port/lab/port_front_lab.cpp` | the AI lab mod's screen, in the lab's folder with the rest of the lab (`lab.md`) | `LabOpen`, `LabScreen`, `LabKeys`, `LabResult`, `LabCameBack`, `LabPanelId` |
| `src117/port/front/port_world.cpp`, `port_world.h`, `port_world_table.h`, `port_planet_table.h` | the planet behind every screen, the camera's views, each world's name and one fact, and the numbers of the realistic planets; the two tables are written by `tools/gen_worlds.py` and `tools/gen_planets.py` from the design | `WorldSetPlanet`, `WorldSetView`, `WorldStep`, `WorldParams`, `WorldReal`, `WorldIntroBegin` |
| `src117/port/front/port_intro.cpp` | the countdown of a skirmish or a LAN room's match, drawn over the map before its first frame with 1.17's countdown beep at each digit; the game loop does not run a frame while it holds | `PortIntroGameStarts`, `PortIntroHolds`, `PortIntroArmed`; a layer over the game (`render.md`) |

`port_motion.cpp` and `port_motion.h` are not the front end's: they are the game picture's
motion (the skirmish start, the cutscenes, a map load), read by the presenter and the camera.
The front end's own motion is `UiMotionSet` in `port_ui.cpp`.

## How it works

### Standing in for 1.17's menus

`do_main_dlg` (`src117/lang/gluMain.cpp`) calls `PortFrontMainMenu` first. With the front end
off, or without the GPU presenter, that returns -1 and `do_main_dlg` loads `rez\gluMain.bin`
as before. Otherwise it runs the home screen's loop and returns the result 1.17's main-menu
dialog would have returned (3 single player, 4 multiplayer, 2 exit, 8 the intro, 9 the
credits, `0xFFF0` when the window closed), plus two of the port's own: `PORT_FRONT_MODE`, the
active mod's own mode, which `PortFrontStartMode` starts, and `PORT_FRONT_LAN`, a LAN match,
left with the same fade to black as a skirmish's start, after which 1.17's chat room comes
(unseen with the GPU presenter, `lan.md`). `do_main_dlg`'s switch is unchanged.

The other screens stand in the same way, each returning the glue mode to go on to or -1:
`PortFrontSkirmish` in `do_create_dlg`'s Play Custom, `PortFrontReplays` in its replay list,
`PortFrontCampaign` in `do_cmpgn_dlg` and `do_xcampaign_dlg`, and `PortFrontPassProfile` in
`do_login_dlg`, which passes 1.17's ID screen when the chosen profile still has its character
file.

### A frame

Every screen runs in `RunScreen`. One pass: pump the window's messages
(`WinMsgPeek`/`WinMsgDispatch`, `port_winmsg.cpp`), the live channel (`PortControlPoll`) and
the LAN client (`LanFrontFrame`); step the planet and camera (`WorldStep`) and the entrance,
return and leaving clocks; `PortGpuUiBegin` for the size to lay out at, `UiBegin` for the
stage scale, `UiPlanet` behind everything; `Keys` for the frame's key presses; then
`UiLayoutBegin` and `Home`, which opens the root element, draws the nav bar, the avatar and
card tab and the taskbar, and then either the home screen's content or the screen that is up,
with the dialogs last so they lay out over it; the screen's result (`SkirmishResult` and the
rest) into `g_nChoice`; `UiLayoutEnd`, which lays Clay out and turns its commands into
primitives; `PortGpuUiEnd`, which draws the planet and the primitives in one pass and
presents; and a sleep to the display's pace (`SDL_DelayPrecise`).

The loop ends when `g_nChoice` is not 0. `FrontHandBack` then gives the window back to 1.17's
screens and forgets the last glue palette, so a 1.17 screen shown next fades in properly.

### Layout and drawing

The design's stage is 1080 units high and at least 1920 wide: `UiBegin` takes the scale from
the window's height, or from its width when the window is narrower than 16:9, so the nav bar
always fits. `UiPx` turns stage units into pixels. The design measures in StarCraft II's units,
0.9 of a stage pixel: `Fs` (FrontKit) turns them into the stage units Pad, Gap, Border and Text
take, and `Sc` into pixels.

`UiZoom` makes `UiPx` larger, and `UiWidth` and `UiHeight` stay in pixels, so a screen laid out from
them has fewer units to use. `MenuZoom` (FrontKit) is what the menus are drawn at: 1 on a computer,
and by the screen's density up to 1.3 on Android; `HYPERION_MENU_ZOOM` fixes it, to see a small
screen's menus on a computer. `ZoomIn` draws a small dialog larger again while the menus are. Each
element keeps the zoom it was opened at (Clay's `userData`), which its drawing uses. A screen that
needs the units it lost scrolls or drops a part. Campaign, Load and Save Game, Skirmish, the benchmark and
Settings have layouts of their own there ("A device's screens"). The trainer's screen and a LAN room's
set-up have no room to give and keep the computer's size (`ZoomNone`).

A label too long for its button is drawn smaller (`FitSize`), from the button's width in the last
frame.

A list the wheel scrolls adds `WheelRows(Over(id))` to its first row (three rows a notch, one
for tall rows) or `WheelPixels` to its offset, then clamps. A screen with pulldowns ends its
draw with `PulldownCloseOutside` and starts its keys with `PulldownKeys`, which gives Esc to
an open pulldown.

Layout is Clay, called without its macros: a screen fills a `Decl` (a
`Clay_ElementDeclaration`) and calls `Open`, then its children, then `Close`. `Id("name", n)`
names an element, `Over`, `Clicked` and `DoubleClicked` ask about the pointer (a list's double
click is the same row clicked again within 450 ms), and `Floating` attaches a panel
to an element or a corner. Text goes through `Text` or `TextGlow`, which measure with
stb_truetype and rasterize each glyph once at the size it is drawn.

A fill covers what is under it. `UiFillAdd` adds its light instead, so two of them overlapping
are brighter than one and neither hides what is beneath: it is what a mark's look asks for with
`field.add` (`docs/mod-data.md`). The renderer draws the list in runs of like blend, one run and
one draw where nothing adds, so a frame of the front end costs what it did before there were
two blends. An adding fill gives no alpha of its own, which is what lets the light pile up, so
it shows only where the pixels under it are already opaque: over the game (`GpuUiOverlay` loads
the swapchain) and on the front end's own frame (cleared opaque) it draws as meant, and on a
texture cleared clear -- a HUD layer through `GpuUiDrawInto` -- its colour is multiplied away
when that texture is composited unless something opaque is under it in the same layer.

Anything SC2 draws with art is drawn by hand instead: `Custom` hangs a draw function
(`DrawScFrame`, `DrawScRaised`, `DrawScCheck`, `DrawScSlider`, `DrawScQuery`, `DrawScBox`) and
an `ScLook` on an element, and `ClayDraw` calls it in place. Images that are not geometry are
pictures: `UiPictureSet` puts RGBA into one of 32 slots of the picture atlas and `UiPicture`
draws a slot. `port_ui.h` says who owns which slot.

Motion is per element: `UiMotionSet` gives a Clay id an opacity, an offset and a scale for the
frame, and each draw takes the smallest element with a motion whose box holds its centre. The
timelines are `Enter` (the first home screen coming in), `Return` (coming back from a game),
`SwitchIn` (a section coming in from another, and the bar's choice fading out first) and `Leave`
(going to a game, with `LeaveBlack` over it); `UiEase`, `UiEaseEven` and `UiSpan` are the
design's curves.

### Input

While the loop is up, `PortFrontActive` is true and 1.17's window procedure
(`src117/lang/event_Win.cpp`) hands the window's mouse and keyboard messages to
`PortFrontWndMsg`, which fills `g_mouseX`, `g_mouseY`, `g_bDown`, `g_bPressed`, `g_bReleased`,
`g_keys` (one entry a press, Backspace repeating), `g_typed` (printable `WM_CHAR`) and
`g_nWheel`, and says the message was taken; Alt+Enter stays the window's. Clay gets the
pointer in `UiLayoutBegin`. The keys go through `Keys`, which gives them to whatever is
innermost: a profile form, the Menu while it is open (`MenuKeys`, on every screen), the screen
that is up, Patch Notes, Settings, Mods, then the home screen's own. `Key(vk)` reports a press
without taking it; an edit box with the keyboard (`ScEdit`) takes the frame's typing and
Backspace, so only one box gets them.

`PortFrontTabStep` is a controller's shoulder buttons: the front-most tabs step, Settings' own, the
set-up's, a room's, else the bar's screens (`BarStep`), and none while a dialog is up
(`DialogIsUp`). An edit box asks for the screen's keyboard where a device has one
(`WinMsgTextWanted`): a dialog's at once, a screen's when pressed. While that keyboard covers part
of the window, `KitFrameEnd` raises the whole layout (`UiLayoutLift`) until the box is above it.

### A finger in the menus

A finger is the mouse SDL makes of it, except on something that scrolls (`port_fronttouch.cpp`). There its press
is held back until it is known: 3 mm up or down is a scroll, and nothing under it is pressed; along is a drag, a
slider's; lifted before either, it is a click. What scrolls is whatever asks `WheelPixels` or `WheelRows` with its
element, so a new list needs nothing more; where the column under the finger has nothing more to show, the one beside
it that has moves (`PadListAt`). A list of rows goes by its own rows' height. A flick goes on and slows, and a touch
stops it. While a finger scrolls `g_nWheel` is `TOUCH_WHEEL`, so what keeps the wheel from a list keeps the finger
too. Over a held game the game menu asks for the next picture itself (`TouchBusy`).

### A controller in the menus

`port_frontfocus.cpp`. Every element that asks `Clicked` is one the d-pad can select: `Clicked` tells
`PadSee` its place each frame, so a screen has no list to keep. While a controller was used last, the
selected element stands in for the pointer: `Over` is true for it and A is its click.

- **Moving.** `Next` takes the nearest element in the pressed direction, one of the same list first
  (`PadList`). To the side it takes only what stands level, or another column of the same list. A move
  scrolls its list or column to show what it selects. Up and down keep to their column while it has more. Left and right change a slider (`PadTurn`), and
  LT and RT page a list.
- **Layers.** A dialog or an open list calls `PadLayer`; the front-most layer alone has the d-pad and the
  icons, and each layer keeps its selection. `PadStart` names where a layer begins, else its gold button.
- **Buttons.** `Decl::nPad` is the button that presses a control, and its icon is drawn on it: X for the gold
  button without being told, B for Back, Cancel and Close, Y for the second. `PadOn` sets another. The first
  control of a layer to ask for a button has it. LB and RB step the tabs that wear them, View opens the
  profile, Menu the Menu.
- **Hints.** What has no button of its own is in a line at the foot, with the verb the element gives
  `PadSee`. `PadHintsAt` moves the line where a dialog has a place for it.
- **The icons** are drawn by code in three makes, Xbox, PlayStation and Nintendo, by the controller
  (`PortPadMake`) or by the names chosen in Settings.
- **The pointer.** The stick still moves it, and a move the window tells of within 0.3 s of the stick's last is
  the stick's, not a mouse's (on Android they come late); the mouse, a touch or the stick puts the ring away, and the
  d-pad brings it back at what the pointer was over. B does nothing on the home screen, where Escape exits; on a device
  Escape, which Android's Back is, asks first (`CONFIRM_EXIT`).

### Themes

The kit's colours are variables, not constants. `ThemeApply` writes them from the saved
setting when the front end starts and when Settings closes; `ThemeShow` writes them from a
theme not saved yet, so the Settings dialog shows a theme while it is open. A theme is three
colours (accent, second accent, panels) from one of five presets or Custom. The solver walks
the standard palette in OKLCh: greys keep their own hue, blues follow the accent, golds the
second accent, and the colours that say what a thing is keep theirs; a custom theme with its
own lightness remaps each family's lightness, then lightens any colour that would stop
reading on the new panels. `ThemeReportOf` reports what the result draws, for the picker.

### Text in the player's language

Every text Hyperion shows goes through `port_text.h`, with its English as the key:
`PortText("Back")`; `PortTextF("{0} of {1}", {a, b})` for a text with values in it, whose slots a
language may put in its own order; `PortTextN`/`PortTextNF` for a count, which picks the
language's plural form; `PortTextC("context", "Open")` when one English means two things. A
table's text is marked `PT_("...")` (or `PTC_`), which does nothing at run time, and is passed
through `PortText` where it is shown. A missing translation shows the English. `PortText`'s
pointer lives as long as the process, so `Text` takes it without `Keep`.

The catalogs are `engine/locale/<locale>.po`, gettext's format, one per Remastered language;
`docs/translating.md` (the repository's) is the translators' guide. `tools/locale_catalog.py`
finds the marked text (`extract` writes `hyperion.pot` and merges each `.po`), checks that a
translation keeps its slots and its `|` choices (`check`), counts what each language lacks
(`report`), and writes `locale_catalogs.h` into the build folder (`header`), which every build
does and `port_text.cpp` compiles in; an entry that fails the check is left out. The
language is `PortLanguageChosen()` (`data.md`, "The install's language"), decided once at the
start; Settings' Language, under Menus and language, sets it, and a restart applies it. In any
language but English the row's label adds the English word ("Язык · Language") and each choice
is in its own language, so a player who picked one they cannot read finds the way back.

What keeps English: the live channel's names and the settings file's keys (a Settings row's
label is translated where it is drawn, its English stays the key the channel uses), log lines,
error details a player copies for us, file names, and the game's own words that come from the
game's tables, which the install has already translated. A function whose result is compared
or saved stays English and its display sites translate: `MutatorsText(m)` is the key the
benchmark saves, `MutatorsText(m, true)` the line a player reads.

The kit is ready for any script: `Upper` (`UiUpper`) upper-cases Latin, Greek and Cyrillic;
`KeyAt` finds a label's key letter by character; `ScEdit` and `g_typed` take UTF-8 and Backspace
removes a whole character (a save's name keeps ASCII, as file names must); `FileDate` and
`Thousands` take the month names and the thousands separator from the catalog. A button of
fixed width (`ScButton`, `ScMini`) draws a label longer than its room smaller, down to 60% of
its size (`FitSize`). Clay wraps
text only at spaces, so the build patches its measuring (`fetch_clay.py`, `build.md`) to make
each CJK character a word of its own. A glyph none of the menus' faces has is drawn from the
game's fallback faces (`MapTextFace`, `render.md`): Remastered's, then Hyperion's Noto faces,
which draw every language's menus with no Remastered install, then the system's. The glyph
atlas starts over when it fills, the next frame drawing every glyph again.

### The Settings table

`kSettings` in `port_front_settings.cpp` is the whole list, one row a setting: its tab
(`kTabs`), its group, a box on the tab (`pszGroup`), its name, its label, its control
(`CTL_TOGGLE`, `CTL_SLIDER`, `CTL_STEPS`, `CTL_CHOICE`, `CTL_MENU`, `CTL_KEYS`, `CTL_PATH` or
`CTL_THEME`), its choices as a `|`-separated list, its default, where it comes from (Classic, SC:R
or Hyperion), when it applies, its `Bind`, its read and write, its settings-file key, a line under
its label for a gameplay feature (`pszLine`) and the note the help line shows. The group, the
label, the choices, the line and the note are marked `PT_` and translated where they are drawn.
The name (`pszName`) is never drawn: it is what the live channel, the tools and these documents
call the row, and stays when the label changes. The channel takes either (`Named`).

The nine tabs stand at the left under three headings: Playing has Game, Gameplay features and
Controls; Picture and sound has Screen, HUD and Sound; Hyperion has Accessibility, Menus and
language, and Files and system. A tab's count is how many of its settings the player has changed
and not yet accepted (`Rail`), and the foot says how many there are in all (`PendingLine`).
Gameplay features (`Features`) lists what adds to play or changes it, each with a line on what it
does and an Off and On switch: those only a game by Hyperion's rules has, then those any game has.
The Controls tab (`ControlsTab`) edits a copy of the player's scheme (`gameplay.md`, "Hotkeys and keys") that
Accept writes: three ready-made schemes, a keyboard coloured by what each key does, two keys an
action, and a unit's command buttons. A key pressed for one action is taken from the one that had
it; a line says which, with Put it back. Its other half, Controller (`PadTab`, `port_front_pad.cpp`),
edits the controller's scheme the same way: three ready-made ones, a controller drawn with the buttons
lit as they are pressed, the feel's sliders, and a pulldown of actions for each stick and press. The tab
opens on it when a controller's button opened Settings. The other tabs put their groups in two columns (`TwoColumns`). A tab longer than the well scrolls,
and so does each side of the HUD tab. The headings are translated under the context "settings
heading", since "Playing" is also what a player is doing.

On a device Settings takes the whole screen (`BigDialog`, when `SettingsBig` finds the menus drawn larger),
with larger rows and choices as buttons (`SettingsSize` gives both sizes). Its Controls tab is Controller or
Keyboard and mouse, each a strip of pages that LT and RT step (`BigTab`, `Pages`): Layout, Lower screen
where there is one, Buttons, Feel and In the menus for a controller; Layout, Lower screen, Map, Keys and Mouse
for a keyboard. Touchscreen, on a device, is two pages (`gameplay.md`, "Touch"). HUD layout is a picture of the screen with the parts
on it, drawn by the game's own painter over a HUD design drawn as on the HUD tab: a part is dragged to its place,
where it catches on the others' edges, sized by its corner, and its rows are beside the picture. Parts that cover one
another are marked in red. A ready-made layout is laid out again for its frames; one the player has changed stays
where it is. A folding device has a layout for each of its screens once both have been seen. Edit full screen gives
the picture the whole screen, with the rows in a panel away from the part. Touch controls has the four ways to play,
what each touch does and the feel. The saved setups are beside it on a wide screen and on its page on another; a code is
added from the clipboard. The HUD tab says that its designs are for a controller or a keyboard and mouse, with a button
to the layout.
On Android the rows that mean nothing there are left out (`Hidden`): the screen's mode and
resolution, folders, Discord, and what needs an install of StarCraft: Remastered.
The line at the well's foot tells what the setting pointed at does (`SettingsHelp`); a row that
waits for the next game or a restart says so beside its label, and one that cannot be changed now
says why under it (`SettingsWhy`).

A row's read and write are the whole of its plumbing, in the functions above the table.
`ReadSetting` calls the row's read for its `SetValue` when the dialog opens, and
`WriteSetting` calls its write: 1.17's own settings go into 1.17's globals (`gOptions`, the
scroll rates, the option bits, `set_gamma`, `set_playback_option`), and Hyperion's go into
the settings file's `hyperion` section through `PortSettingSetNumber`/`SetString` and are
applied at once by their owner's setter (`PortGpuHdSet`, `PortGpuVsyncSet`,
`PortFrameRateSet`, `PortCoresSet`, `PortConfineSet` and the rest). A write
returns true when its change waits for a restart. Rows of one kind share a pair: the on-or-off
settings `ReadFlag` with a write such as `WriteFlag` or `WriteConfine`, under the row's
`pszKey`; the two volumes `ReadVolume`. A tab lists only what works. A row that acts only on
Remastered's paid content is left out while that is held (`Hidden`): Art, HD lighting, Unit voices,
and Console layout. The live channel still lists them, and `ReadSetting` shows them
at their default whatever the settings file keeps. `Bind` names only the rows the dialog draws,
applies or checks its own way (the display, the paths, the theme, the HD art);
`BIND_LAST_FIRST` draws a row's choices from the last, whose stored numbers stay. Game speed is
`gOptions`, which is also the speed of the game being played: `PortSpeedKeep` (`gds_inifile.cpp`)
holds the player's own, Fastest on a new install where classic has Fast, and puts it back after a
replay or a multiplayer game, whose speed is not the player's to keep. The rest are
`BIND_NONE`.

Nothing applies until Accept. `SettingsOpen` reads every row twice, into `g_set` and
`g_setOpened`; `SettingsAccept` writes only the rows that differ, inside one
`PortSettingsHold`/`Release` so the file is written once, then calls 1.17's own savers
(`snd_set_options`, `ini_file_close`, `exit_video_opts`). Cancel and Escape just close, and
`ThemeApply` puts the saved theme back. A row that needs a restart raises that confirmation,
with Restart now and Later: Restart now starts a new copy through `PortInstanceRestart`
(`port_instance.cpp`), with this copy's command line and `--after` naming it, and leaves as
the menu's Exit does; the new copy waits at the single-instance check for this one to end;
Display and Monitor are shown at once and kept only if the player says so, with a 15-second
revert. `SettingsRestoreTab` resets the open tab to the table's defaults after asking.

### A player's colour

A row's colour tile opens the picker (the design's `teams.js` picker), with two tabs. The
game's colours are the 65 the game draws, 1.17's twelve, Remastered's and Hyperion's
(`PlayersColourRamp`, `gameplay.md`), round the hue wheel from red with the greys last. A
colour another row has shows that player's number, and one that reads as another's swaps
with it; one close to another's has a warning rim, and the line under the grid names the
colour pointed at and why. The key under it, to the numbers and to the rims, shows each line
only while a cell has one (the user, 2026-10-26: the rim's line stayed with no rim to explain).
The tile is 150 wide (`kSwatchW`, and a team's shade, `SlotShade`, with it) and its name on one
line, a size smaller down to 12 before it is cut short (`TextFitted`); a tile close to another
player's has its rim in warning and a "!" on its corner, floating so the name keeps the width,
and a tip naming the player and how to part them. The names carry no mark of whose colour they
are: Hyperion's own of a name 1.17 has are numbered as Remastered's are ("Yellow 7", not
"Yellow (Hyperion)"; `kNames`, `tools/hxmap/names.py` keeps its `_hx` keys). Any colour is the theme picker's field and hue strip, for one
colour: a saturation and brightness field, the hue beside it, Hex, R, G and B to type in, and
what the game draws from it, the units' eight shades and the minimap's dot, fitted as
`port_teamcolor.cpp` fits them. A colour that reads as another player's cannot be used there,
and Use This Colour (U) takes it. `port_front_colours.cpp` keeps the model: the 65's names
(`tools/hxmap/names.py`'s), their swatches, shades and dots read from a tileset's palette
(the team colour entries are the same in every tileset), the clash rule (`ColourGap`: the
nearer of the dots and the shades in OKLab; under 0.04 the same, under 0.08 close), and the
field (`ColourAnyField`, `ColourAnyValues`; the picture atlas's slots 25 and 43). At the set-up's foot, beside Back, the rules' mark, HYPERION RULES (or MOD RULES), shows
only when a choice requires Hyperion's rules (`ForcedWhy`: a mod, more than 8 players, a map
past 256, teams, a computer level, a handicap, mutators), with the reason in its tip; the rules
chosen in Game Options, Classic or the default Hyperion, leave the place empty (the user,
2026-10-26). A row's own
colour goes to the game as an RGB seat (`SkirmishSeat::rgb`, `PlayersChooseColourRgb`), as a
team's shade does; Distinct Colours and a newly seated row still take from 1.17's eleven
first, Distinct Colours the 65 once none of the eleven is clear of those taken. Every row
chooses, the rows past 8 too (the user, 2026-10-26: they had none to choose): a row past 8
starts with the colour Hyperion gives a slot past 1.17's (`RowColour`, `PlayersDefaultColour`),
and `PortLaunchSkirmishChoices` hands each computer's to the game by the order they are seated,
as teams and levels go (`PlayersSeatNote`).

### The Mutators tab

The skirmish set-up's right column is tabs, the design's take A2 (2026-10-26, the design
center's `11-front-end`, `lobby.js` `viewTabs`, `mutBrief` and `mutSummary`, `mutators.js`):
Game Options (O) with the map, the game mode's own tab (M) where a mod's mode is the game type
(below), and Mutators (U), which takes the column
(`port_front_mutators.cpp`). A host's own box, a LAN room's or the trainer's, stays under the
options and the map, which are then 462 high; with none they take the column, and the options say
at their foot which mutators are on, with a button to their tab (`MutatorsSummary`). The strip
over the column counts the mutators on and names what is on: "No mutators · as Classic", or the
mode's name and the mutators' preset or "Custom set", with Hyperion rules. A game mode is a game
type in the options' own list, with a tab of its own for its settings, below.

The tab is the presets (the engine's five, Custom lit for any other set and never a choice),
the list of the ten by group, and the briefing of one: what it does, a picture of Classic
beside this game, its choices as chips, and what the choice does in a sentence. Pointing at a
row briefs it until the pointer leaves the list; pointing at a chip shows that choice in the
picture and the sentence, dashed, before it is taken. Nothing a chip pointed at shows moves the
chips: the sentence's box keeps the height of the longest of the choices' sentences (and the
distance's and the chance's, for rich resources), wrapped as Clay wraps it (`EffectHeight`, `WrappedLines`), and never
shrinks while the same mutator is briefed. Without it a choice whose sentence wrapped to fewer
lines moved the chips from under the pointer, which ended the peek, which moved them back. A
choice harder than Classic (less in a
field or a geyser, fewer workers, a cap under 200, upgrades or research taken away;
`MutatorHard`) is marked in a dark red where any other is the theme's gold, and Classic's chip
has a blue dot. Rich resources (Rich bases before v0.6.23) has its choices as pulldowns, not
chips, each under its name, so its picture keeps its room in a narrow window (the user,
2026-10-26: the chips had left the picture a sliver): Where, then side by side the distance (32
to 80 tiles, or a quarter, a third or half of the map), greyed but for Outside a radius, and
the chance, greyed for Off, Starting bases and Everywhere, which roll nothing, neither marked as Classic's,
since Classic has no rich resources. An item pointed at in an open list shows in the picture as
a chip does (`skmutwhere_item` and the others, `ChipPointed`). The picture's bases are the map's
read (`RichBasesPreview`), made on a thread of its own, one at a time, while the picture says
"Reading this map..." (in turn in the browser's build, which has no threads); the read keeps the
map's bases and walks for the next choice, so only a choice's sets are made again. The effect
box's height, the longest line of any choice, takes a choice not read yet as 99 bases rather
than reading it (the user, 2026-10-26: on Garden of Aiur 2x, 384 tiles and 16 starts, pointing
at the row read the map eighteen times, half a second each, and the set-up hung). Then a check, Announce at the
start (`MUTATOR_RICH_QUIET` off), greyed for Off. Its NEW tag in the list shows until it is
chosen, where its choice takes the room. Its picture
is the map with the bases the choice may turn rich, read from the map file as the game will read
it (`RichBasesPreview` over `MapWalkable`'s minitiles, the fields' amounts from the map's units
for its walls), kept a map and a choice at a time. Up
and Down move through the list, Left and Right through the briefed one's choices, Esc goes back
to Game Options. A guest sees the host's set and chooses nothing.

The pictures are drawn in a space 240 high and at least 340 wide, in the console's wireframes
(`wirefram.grp`), lit in Classic's blue, the option blue, or this game's gold, with the command
card's icons (`cmdicons.grp` through `ticon.pcx`) and the console's resource icons
(`game\icons.grp`): the player's own art, read as the tab is first shown into the picture
atlas's slot 41; the fog's two masks are slot 42.

On a device's screen near square the mutators have a layout of their own (`MutatorsSquare`): the list of the ten down
the whole height, and beside it the one chosen, its picture above and its choices large below.

### StarCraft or Brood War

A skirmish and a room's match are each played as one of the two games, whose units, rules,
computers' scripts and maps it then has. The map step has the two as segments at its right, and the
set-up's Game button changes from one to the other, E in both (`ChooseGame`). The choice is the
set-up's own (`g_bStarCraft`, held with it), Brood War at first, and stands in `gbIsExpansion`
while the screen is up: `SkirmishOpen` sets it, as the other screens leave the flag their own way.
A map the game chosen cannot read, a `.scx` for StarCraft, is given up and the map step comes back
saying so. Both are offered only with Brood War installed, no mod's data loaded and no game mode
chosen (`GameChoosable`); the modes are made with Brood War's units, so StarCraft's Game type list
leaves them out. A guest sees the host's choice (`SkirmishRoomSetUp::bExpansion`), and the trainer
keeps Brood War. Load Game in the menus lists the saves of both games, each named, and loads a save
in its own (`AddSaves`, `LoadSave`).

### A game mode as a game type

A game mode is a game type (the user, 2026-11-05: a tab of its own "makes no sense"). The
set-up's Game type list is the classic types, then one entry for every mode installed, each
named as the mode's own declaration says (`typeName`), with the mod it comes from at its right --
"from Holdout mod", the declaration's `typeTag` -- and its line in its tip (`ModesTypes`,
`PulldownRows`). One of Hyperion's own (`bOwn`, from the data folder's `modes\`: Defense) is listed as
the classic types are, with no mod named, and the Mods screen does not have it (`ModsListed`):
choosing it is all there is to do. An entry is greyed, saying why on the row and in its tip, when
the mode says its needs are not met (`needsMet`, `whyNot`) or when the set-up seats fewer
players than `playersMin` or more than `playersMax` (`ModesWhyNot`). A classic type is the
default and means no mode; choosing one turns the mode off, and choosing a mod's turns it on
with the settings that mode was last set up with (`ModesChoose`, `ModeFromType`). An entry plays
on the template of the classic type the mode names (`typePlays`, Melee unless its `game_type`
block says another), so the rest of the set-up and the launch read it as they read that type
(`AddModeTypes`). A map that offers no template of that type is played as Melee instead, which
every map has, rather than leaving the mode off the list; nothing says so, since the fallback is
the set-up's and not the declaration's, so a mode asking for use map settings on a melee map is
listed and played as a melee game.

Nothing here knows a mode by name: everything drawn comes from the mode's declaration
(`../data/port_mode.h`, `PortModeList`), so a mode written by anyone needs no work here.

#### The mode's own tab

The mode's settings are a tab of its own, named for the mode, between Game Options and Mutators
(the design's Option E in its list layout, `design/58-mode-mods/options.js` `takeE`, `tabHead`,
`kitRow`, `sumCard`, `topTabs`; the user's pick, 2026-11-05). The strip carries it only while a
mode is the game type (`MutatorsViewTabs`'s `pszMode`): a mark where the mode is a mod's,
the mode's own name, and a badge counting the settings off the mode's own. Its key is M, which
goes to the tab and back, and the key is in its tip rather than underlined in its name, since a
mode's name need not hold an M. A classic type means no tab and no card.

Game Options itself keeps the classic rows, with a card of what the mode has changed under the
Game type row (`ModesSummary`): the mode's name and its mod's tag, then a chip for every setting
off the mode's own, in the mutators' summary's own look -- "As the mode sets it." with nothing
changed, the preset's name where the set is a preset's -- and the way to the tab ("The ‹type›
tab", M). With the card the column can hold more than it is tall, so everything under the title
scrolls together (`skoptsclip`), and the mutators' word stays at the box's foot. The Rules row
is held at Hyperion's for a mode that changes what the game computes, with "Required by ‹type›"
as its note (`ModesRulesNote`); the reason is `ForcedWhy`'s, so the foot's mark names it too.

The tab is the Game Options box's place and width, with the map's box beside it where the map's
own is (`ModesTab`, `ModesTabBox`, `port_front_modes.cpp`). Its head is the mode's name and
version, a tag naming its mod with the declaration's `about` in its tip, the mode's line, and,
where the mode has presets, a Preset row whose pulldown lists the mode's own set first (marked
"the mode's") and says "Settings of your own" for a set that is no preset's. Then the settings by
`group`, each drawn as Game Options draws its own rows: the name at the left and the control at
the right -- a choice as a pulldown of its choices, a number as a pulldown of its steps (the
mode's own marked; a number with more steps than a pulldown can list keeps the slider), a toggle
as the check box, which the row's own click turns over, a list as a pulldown of all of them or
Choose, which opens its things as check boxes under the row, and a seed as the number typed in,
empty for one drawn as the game starts. A row off the mode's own default is marked in the theme's
gold and a `hard` choice in the mutators' dark red. A setting the mode does not show
(`PortModeShown` false: one another setting makes meaningless, or one the mode keeps for a tool,
as a wave to start a test at) is left out, so nothing a player never chose is named to them. The
rows scroll in the tab (`skmodeclip`), and the foot says how many of them are off the mode's own
with Mode Defaults (R) beside it, greyed until something has changed.

The box beside it is the map the game is played on, as Game Options' own box draws it, with its
name, its starts and its size, and then the setting the player is on: its group, name and `gist`,
the value (", the mode's own" where the player has not changed it), the mode's sentence for that
value (`PortModeEffect`), what the mode works out for this map ("On this map: ...",
`PortModeRead`, given the map's own file), and the mode's `notes` at the box's foot. The row
pointed at is briefed until the pointer leaves the rows; otherwise it is the row the keys are on.
The picture is the map and its starts, not the mode's own reading of it: a mode hands the set-up
words, through its `read`, and no shapes, so there is nothing of its marks to draw there.

Up and Down move through the settings, Left and Right step the one they are on, and a setting the
arrows take is brought into sight (`ModesTabKeys`). Esc goes back to Game Options. Each of the
mode's three calls runs its Luau, so the answers are worked out once for a set of values and
asked again only when the values, the mode or the map change, never once a frame. A guest sees
the host's mode and chooses nothing, with every control locked: a room's match is played in the
host's mode, which reaches every seat with the room's settings (`lan.md`, "Starting a match").

What the set-up keeps is a `PortModeChoice`: the mode's id, the settings that are off the mode's
own defaults as a JSON object (the rest left out), and the run's seed in its own field, 0 for one
the game draws. `StartGame` hands it to `PortModeChoose` before the game is made, and refuses
with the mode's own reason where the game no longer fits it (players seated since the type was
chosen), which the mode's block says as well. The choice is also kept in the settings file
(`hyperion`/`gameMode`, `gameModeSettings`, `gameModeSeed`), so the set-up opens on the mode last
played and its type is the one chosen in the list (`TypeFromMode`); `--mode` outranks it, and a
mode no longer installed comes back as no mode. A mode that changes what the game computes is a
reason for Hyperion's rules (`ForcedWhy`), so the foot's mark names it.
`HYPERION_FRONT_MODE=<n>[:<id>]` chooses the mode by id, opens its tab and takes the nth of its
settings, for a check without a person; `-` for the number leaves Game Options up.

### Starting a game, and coming back

A choice that starts a game is not acted on at once: `Launches` says whether the result starts
one, and if so the screen plays the leaving motion for 1.1 seconds and goes to black before
`g_nChoice` is handed back (the screens keep giving their result each frame until then).

- Skirmish's `StartGame` makes the game where Play Custom's Ok did: `CreateNewGame`, the race
  bytes `InitSinglePlayerCustom` sets, and the set-up's choices (teams, levels, starts,
  colours, mod races, computers past 8, the rules) through `PortLaunchSkirmishChoices` into the
  session (`gameplay.md`, "The session"). `PortFrontSkirmish` returns 0x0C and
  `do_create_dlg` goes on as before. With the player's own seat a computer's ("Computer" in its
  list, Skirmish's own set-up only), the game is made the same way and then watched as its
  replay, at up to Fastest ×16 (`gameplay.md`, "Watching a skirmish of computers"); the
  skirmish flag stays set through the replay, so leaving it comes back to the set-up.
- A replay or a save is made ready on the screen and started once it is black
  (`PortLaunchStart`, after `PortLaunchReplayFile` or `PortLaunchLoadFile`).
- A mission goes 1.17's own way: the campaign screen names the glue mode
  (`CampaignGluesMode`), so the briefing and the mission are 1.17's.
- An episode lists its cinematics between its missions, where they play: the history list's
  rows with a flic (`wFlic`), named from `gluHist.tbl` without "Cinematic: ". One is seen once
  the mission after it is reached, since its row carries that mission's number; the counts,
  pips and next mission leave them out. Watch Again, once the screen is black
  (`CampaignWatchStart`), sets the row up as the history list does (`sgSavedFlic`, game mode
  10), and the main loop's mode 10 goes back to the glue screens rather than on to the next
  mission when `PortFrontCinematicWatched` says the campaign screen asked; `CampaignOpen` then
  selects the cinematic's row again. Once a choice is made the screen takes no keys while it
  fades out.
- After any game, a mission's too, 1.17's `do_score_dlg` works out the results and plays the
  music, and `PortFrontScore` runs the score screen where it ran its dialog: the players and
  numbers `ScoreRead` gives (`gameplay.md`, "The score"), with a skirmish's map, game type and
  team names as its set-up named them (`SkirmishPlayed`). OK returns 7, 1.17's OK, and 1.17
  goes on to its campaign screen, which `AfterGame` turns into the way back below; Exit Game
  in its Menu exits after it. After a skirmish or a replay, OK hands straight over to its
  screen (`g_bFromScore`, `PortFrontScoreToScreen`): the screen comes up as it is, with no
  `Return` motion, and `do_score_dlg` fades the score's music into the menus' track 0x16 on the
  window's timer (`PortMusicChange`, `music.cpp`) where 1.17 stopped it with `stop_music`,
  whose fade waits about a second and held the screen still (the user, 2026-10-26). Leave Game in a skirmish the menus set up goes to the score
  screen as a defeat (`PortFrontScoreAfterLeave`, in `quit_to_menu_respond`), where 1.17 goes
  back to its menus. While the score screen is up `gwGameMode` is 6 or 7, not 4, so
  `RunScreen` takes the window as closed when the mode changes from the one it started in.
- A mod's mode returns `PORT_FRONT_MODE`, and `PortFrontStartMode` starts the run (`BenchTake`
  into `PortBenchFromMenus`, `TrainerTake` into `PortTrainerFromMenus`, or
  `PortLaunchCanvas`); a trainer session's game is remade from a `SkirmishGame` record by
  `PortLaunchSkirmishGame`. A game the lab watches (`FRONT_LAB_WATCH`) goes the same way, its
  replay started by `PortLabWatchLaunch`.

After a game 1.17 goes to its campaign screen however the game ended. `AfterGame`, in
`PortFrontCampaign`, turns that one visit into a return to the screen the game came from: 0x0B
for a skirmish, 0x0C for a replay, and home for a trainer session, a watched LAN match or a
game watched from the lab, where the lab opens again on the view it was left from. The
screen comes back as it was left, and plays the `Return` motion, unless the score screen was
up before it, which it takes over from as it is.

### The Mods screen

The home screen's title, line and planet are those of the game the profile's episode is in while the
base game is active (`Hero`, `HomeWorld`), and its first button names that episode and opens the
campaign screen in it (`CampaignAt`, `CampaignContinue`): the last episode begun and not finished,
else the first not finished after the last that is.

The library (`port_front_mods.cpp`): a card per mod, the base game first, its page (what it changes, what it is built
on, its folder), Activate and Open mods folder. Activate saves the `"hyperion"/"mod"` setting.
Hyperion's own game types are not in it (`ModsListed`), and a mod that is a game mode has no
Activate (`ModsCanActivate`): its page says to choose it under Game type.
A mod's units, weapons and rules load only as Hyperion starts (`ModDataStartUp`), so activating
a mod whose chain has data, or leaving one, asks for a restart, as Dawn of War's mod manager
does: Confirm's `CONFIRM_MOD_RESTART` with `ModsRestartText`'s words, and Restart now starts
Hyperion again without the `--mod` it may have started with (`PortInstanceRestart`). A mod that
depends on others lists them under BUILT ON, each "or later"; when one is missing or too old
the page says which and Activate is greyed (`ModsMissing`, the A key too). A mod whose
`mod.json` asks for the live channel says so under WHAT IT OPENS, and activating it asks first
(`CONFIRM_MOD_CHANNEL`, `ModsChannelText`): Allow stores the mod's folder in
`modChannel.<id>` (`PortModAllowChannel`), so a mod later put in that folder under the same
id asks again.

The skirmish set-up names the mod while a mod's data is loaded (`ModDataName`): its line reads
"<mod> on Brood War" and its Game button "Mod: <mod>". A campaign's mission never has a mod's
data (`RulesForGame`, `port_rules.cpp`); it keeps Hyperion's own improvements, such as the wide
selection.

### A device's screens

`FullMenus` is true where the menus are drawn larger than a computer's. The screens with a layout for it fill
the space between the nav bar and a bar of buttons, with rows a finger can press: `SkirmishScreen`'s
`FullScreen`, `EpisodesFull` and `EpisodeFull` (campaign), `SavesFull` (load and save), `ModesFull` (a game
mode's settings), the benchmark's `NewRunFull`, `PictureFull`, `RunsFull` and `ScenariosFull`, `ReplaysFull`,
`ModsFull` and Multiplayer's `MultiplayerFull` (`lan/port_front_lan.cpp`). They share the
computer's state and pulldowns; only the layout is theirs. Mods is a section there as the others are, where a
computer has it as a dialog over home. `port_frontdevice.h` has the parts: `FullUnits`
sets the units to 1/1080 of the screen's height, `FullSheet` is a page over everything, `FullTabs` tabs that
LB and RB step through, `FullPick` one of the computer's pulldowns at a finger's size (`PullHigh`). A list with
all of the one picked beside it is `FullList`, a `FullRow` for each row, and `FullSideBody` to `FullSideEnd`,
written with `FullState`, `FullFact`, `FullHead` and `FullPara`.

A room's process cannot be started by an app, so on Android Host a Room only says so (`HostRoom`).

**The second screen.** On a device with two (`LowShown`), `LowBegin` and `LowEnd` stand around a frame's
layout, and one `LowPane` in it, laid out last, is drawn on the lower screen. `LowFocus(true)` gives it the
controller. `Low` (`port_front.cpp`) asks the section for what goes there:

| Section | Below |
|---|---|
| Home, and a section with none of its own | four large buttons: Campaign, Skirmish, Multiplayer, Replays |
| Skirmish, the map list | the map chosen, or what a folder holds (`LowMap`) |
| Skirmish, the set-up | the mutators (`MutatorsLow`) |
| Campaign | the mission chosen and its words (`CampaignLow`) |
| Benchmark | the parts of the run chosen (`BenchLow`) |
| Multiplayer | the two ways to play, and what a room asks of this copy (`LanLow`); in a room, home's buttons |
| Replays | the map of the replay chosen (`ReplaysLow`) |
| Mods | the active mod (`ModsLow`) |
| A dialog or a page over all | a line that sends the player to the upper screen |
| The game menu | its entries, with the game in view above (`LowMenu`) |

A paused game draws no frames of its own, so `GpuLowFrame` asks for one while the lower picture is being
read back. `HYPERION_MENU_ZOOM=1.3` with `HYPERION_LOW_SCREEN=1240x1080` shows all of it on a computer.

### The game menu

The menu a game opens over itself is the main menu's Menu panel (`ScMenu`, over the same
blackout) and its confirm (`ScDialog`), in the theme chosen in Settings,
which `ThemeApply` reads again as it opens, so a game started with `--map` has it too. It
shows in a single-player game, a LAN room's match and a replay, on the GPU presenter with
Hyperion's menus on (`Available`); a streamed seat, which sends the game's 8-bit frame only, the
SDL renderer and the browser build keep 1.17's dialogs, as does `HYPERION_FRONT=0`.

**One way in.** `modeless_dlg_startup` (`lang/modeless.cpp`) is where every one of 1.17's
in-game dialogs is loaded, so it asks `PortGameMenuFor` with the dialog's file first. For the
files in `kTemplates` (`gamemenu`, `abrtmenu`, `restart`, `quit2mnu`, `quitrepl`, `quit`,
`helpmenu`, `help`, `tips_dlg`, `objctdlg`, `options`, `spd_dlg`, `snd_dlg`, `video`, `netdlg`,
`savegame`, `loadgame`, `wmission`, `lmission`, `allyfltr`, `teamfltr`, `msgfltr`) the menu opens
on that panel instead, and the dialog is never loaded.
The five option dialogs are all Settings, each on its tab (Speed and Network on Game, Sound on
Sound, Video on Screen). So F10, Alt+M, the console's and a HUD's Menu button, Alt+Q, Alt+X,
Alt+H, Alt+O, Alt+S, Alt+L and F1, the tips at a game's start, the game's end
(`do_victory_dlg`, `do_loss_dlg`) and the Alliance and Messaging buttons beside the minimap, all
land here with no change to their callers. A panel opened by its own key is alone, so its Previous closes the menu, as
1.17's does at level 0.

**1.17's state.** Opening the menu runs `modeless_dlg_enter`, the first half of
`modeless_dlg_startup`: the single-player pause, the cursor kept, the accelerators saved and set
to the sound's alone. Closing it is `modeless_dlg_shutdown(0)`, as 1.17's dialogs close. 1.17
has one slot for the saved accelerators, so another dialog opening over the menu (victory,
defeat, the fatal box) or the game's end (`free_game`) must
put the menu away first: `modeless_dlg_enter` and `modeless_dlg_shutdown` call
`PortGameMenuDrop` where they would have closed 1.17's dialog, and give the accelerators and
the cursor back the same way.

**What it shows and does.** `PortGameMenuRead` (`lang/opt_dlgs.cpp`) gives the entries by
`gamemenu_activate`'s rules, read every pass so they change as the game does: Save Game (in
single player, and for the host of a multiplayer game that is not a ladder game; greyed while
`CanSaveGame` says no, which 1.17 never did in single player), Load Game (single player),
Pause Game or Resume Game (multiplayer, while the player has pauses left), and End Mission's
Restart Mission (single player), Exit Program (not on Battle.net) and its quit, captioned as
`abortmenu_update_timer` captions it (Quit Mission, Surrender, Victory, Quit (Draw) or Exit
Replay). `PortGameMenuDo` makes each choice with the calls 1.17's handler makes: the pause and
restart commands, `PortQuitMission` (`victdlg_quit`, then the score screen as a defeat or the
way back to the menus, `quit_to_menu_respond`'s body), `PortLeaveForMenu` for a replay,
`PortExitProgram` (`quit_respond`'s). Mission Objectives is `objective_activate`'s text,
Keystroke Help is `help_txt.tbl`'s lines in two columns, and Tips is `tips.tbl`'s with 1.17's
Previous, Next and Show Tips at Startup, which steps and keeps them as `set_tip_text` and the
tips dialog do.

**Options is Settings.** The panel draws the main menu's `SettingsDialog`, `SettingsKeys` and
`Confirm` as they are; `SettingsOpen(true, tab)` marks it as over a game (`SettingsInGame`),
and closing it, by Accept, Cancel or Escape, goes back to the menu. Over a game `Locked` greys
what a game cannot take: every row that applies on a restart, Display, Monitor and resolution,
the Remastered install, and the game speed in a multiplayer game or a
replay, which shows the replay's own speed (`replay_get_initial_game_speed`). A greyed row's ?
says to change it in the main menu. The game speed changes in single player by
`send_net_cmd_SetSpeed`, as 1.17's Speed dialog sends it, so the replay keeps it; the scroll
speeds read and write the multiplayer copies in a multiplayer game, as 1.17's Speed dialog does;
Network latency is live in a multiplayer game (`net_get_latency`, `netmgr_set_latency`, which
changes it for every player) and greyed elsewhere. Accept waits for `SettingsGameStep`, from
the menu's step, so no setter runs inside the GPU frame; after it a restart's word has OK alone,
as there is nothing to restart into mid-game. The HUD tab's live picture is the menus' alone
(`PortGpuUiEnd` draws it and shares the console's caches), so over a game the tab says the
console takes the design on Accept, and `HudTabAccept`'s `PortHudReload` shows it.

**Save Game and Load Game** are the campaign screen's Load Game dialog (`GameSavesOpen`): the
saves of the kind the game makes (`GetSaveExtension`: `.snx` in single player, `.mlx` in
multiplayer), Delete and its confirm, and Cancel back to the menu. Save adds a name box of 27
characters (1.17's), which drops what a file name cannot hold and takes no letter keys; a row
picked gives its name, Enter or a double click saves, a name that is there asks Replace first,
and the name saved under comes back next time. What they choose waits for `GameSavesStep`,
which calls `PortGameSave` or `PortGameLoad` (`lang/save_dlg.cpp`): 1.17's checks (the 128 saves,
`is_bad_filename`, `sub_498B30` for a replaced save), then `send_net_cmd_SaveGame` or
`send_net_cmd_LoadGame`, and the menu closes as 1.17's does after a save or a load. The layer
types the characters `WM_CHAR` gives into the kit's `g_typed`, and redraws a paused game at
each blink of the caret.

**Victory and Defeat** are the confirm's box. `PortGameEndKind` (`lang/VictDlg.cpp`) gives
the text `victory_activate` and `loss_activate` choose (Victory, Victory in a multiplayer game,
Draw, Disconnected, the end of a replay, Defeat) and whether Continue Playing shows (a
multiplayer victory, not in a replay). `PortGameEndSound` plays the sound those two play as
they open, `sound\Misc\youwin.wav` or `youlose.wav` (sfxdata 0x15 and 0x16), which the
panel left out until 2026-10-27. A watched skirmish's end is Hyperion's own kind,
`GM_END_WATCHED`: "Game Over", who won and when (`PortWatchResult`), Leave Game and Keep
Watching (`gameplay.md`, "Watching a skirmish of computers"). The choice goes to `PortGameEndChoose`, which sets
`gnDlgReturnVal` as the buttons do and runs `victory_dlg_cmd` or `loss_dlg_cmd`: the score screen,
or the game going on. A defeat left 20 seconds ends the game as `loss_dlg_fcn`'s timer does
(`PortGameEndTimeout`). F10 and Escape do not close them; Enter is OK.

**Alliances and Messaging** read and stage what 1.17's dialogs do (`lang/filters.cpp`).
`PortAlliesOpen` copies the alliance row and the vision mask as `do_ally_filter_dlg` does and
gives the rows by `sub_442320`'s and `sub_442490`'s rules: the other people of a melee game, or
the teams with their members in a team game, each with Allied and Shared Vision, greyed where
1.17 greys them (a computer, a game without alliances, `CanChangeVision`), and Allied Victory.
The toggles change the staged copy as the dialog's check boxes do, and Accept is
`teamfilter_dlg_cmd`'s body, `AlliesCommit`, which sends the alliance and vision commands. In a
replay the panel is Replay Players: Vision for every player and Reveal Entire Map (control 0x19's
box), committed to the replay's own vision mask. Messaging lists the people (or teams), Allies
and Everyone as `sub_4429A0` fills the list, and its Accept is `msgfilter_dlg_cmd`'s body,
`MessagesCommit`. The colour swatch beside a name is the score screen's (`ScoreColour`).

**A pass.** The panels are a layer over the game at 850 (`render.md`, "The layers over the
game"), over the other layers and under nothing but the cursor. Its Draw is a frame of
the kit's (`FrameBegin`, `UiLayoutBegin`, the top panel, `UiLayoutEnd`, `FrameEnd`); its Mouse,
Key and Wheel feed the kit's input (`FrontInputMsg`) and take every message while the menu is
up, as 1.17's modeless dialog does, but for the modifiers, the sound's Ctrl+M and Ctrl+S and
Alt+F4. What a panel chose waits for `PortGameMenuStep`, in `RunGameLoop` after
`PortConsoleUpdate`, so no game call runs inside the GPU frame. The layer frees the cursor and
hides the game's: Windows' arrow is the pointer, as in the menus.

## Settings and environment variables

The settings file is `settings.json` in the player data folder (`port_settings.cpp`); the
front end's own settings are its `hyperion` section. Those the front end owns:

| Name | Effect |
|---|---|
| `menus` | "Hyperion's menus": off, 1.17's dialogs run from the next start |
| `colourTheme` | the theme, 0 to 4 a preset, 5 Custom |
| `themeCustomAccent`, `themeCustomAccent2`, `themeCustomPanel`, `themeCustomLight` | Custom's three colours as `#rrggbb`, and whether its lightness is the player's |
| `menuQuality` | the planet's resolution behind the menus: 0 Auto, 1 High (the window's lines, 1440 at most), 3 Medium (three quarters of them), 2 Low (half, with a realistic planet's maps at half size). Auto begins at High, on Android at Medium, and goes down when frames come late. While the camera stands (`WorldStill`) the planet is drawn twenty times a second and shown again between (`PlanetKept`): its turn is a few pixels a second |
| `profile` | the profile chosen |
| `notesDismissed` | the release-note ids whose notifications were closed, by the player or after their four seconds (`NewsLeave`, `port_front_home.cpp`) |
| `language` | the menus' and the game's language: `install` (the default, the install's own) or a locale such as `deDE`; read at the start (`port_language.cpp`), so it waits for a restart |

Every other row of `kSettings` belongs to the module whose setter its write calls; the key is
in the row's `pszKey` or in its read and write.

| Variable | Effect |
|---|---|
| `HYPERION_FRONT` | 1 or 0 overrides the "Hyperion's menus" setting |
| `HYPERION_FRONT_SIZE=WxH` | sizes a hidden or background window for a check (`port_present.cpp`) |
| `HYPERION_FRONT_SNAP=<file.bmp>` | saves the frame drawn after the snapshot time |
| `HYPERION_FRONT_SNAP_AT=<seconds>` | when to save it (2 by default) |
| `HYPERION_FRONT_SNAP_SCREEN=<screen>` | which screen the snapshot is taken on (`home` by default) |
| `HYPERION_FRONT_EXIT=1` | leaves through Exit once the snapshot is saved |
| `HYPERION_FRONT_OPEN=<screen>` | goes on from home to `skirmish`, `campaign`, `replays`, `multiplayer`, `lanhost` (`lanhost-match` goes on to a new match's lobby), `bench`, `bench-runs`, `trainer`, `trainer-sessions`, `lab` or `lab-games`, once; `score-<preset>` opens the score screen with stand-in players (`1v1`, `ffa8`, `4v4`, `ffa16`, `4x8`, `ffa32`; `ScoreStandIn`), and its OK goes back home |
| `HYPERION_FRONT_MAP=<folder>\<file>` | then opens the set-up of that map, under `maps` (`port_front_skirmish.cpp`) |
| `HYPERION_FRONT_WATCH=<speed>[:<level>,...]` | with `HYPERION_FRONT_MAP`: the player's seat made a computer, the speed 0 to 10 (7 to 10 Fastest ×2 to ×16), the seats' levels in order (`port_ai.h`, 0 Classic to 7 Elite), and Start Game, to watch the game (`gameplay.md`, "Watching a skirmish of computers") |
| `HYPERION_FRONT_MUTATORS=<n>[:<list>]` | with `HYPERION_FRONT_MAP`: the Mutators tab with the nth in its list briefed (0 Mineral fields to 9 Tech and upgrades), or Game Options for `-`, and `--mutators`' list as the set |
| `HYPERION_FRONT_MODE=<n>[:<id>]` | with `HYPERION_FRONT_MAP`: the mode of that id chosen as the game type, with the nth of its settings taken by the arrows (Up and Down's order); an id no mode has leaves the mode as it was |
| `HYPERION_FRONT_SETTINGS=<tab>` | opens Settings on that tab (`kTabs`) |
| `HYPERION_FRONT_WORLD=<slug>` | shows that world behind the screens (`port_world_table.h`) |
| `HYPERION_FRONT_ENTER` | 1 plays the entrance when a check would leave it out, 0 never |
| `HYPERION_GAME_MENU_OPEN=<panel>` | opens the game menu on a panel three seconds into a game, once, for a check: `menu`, `end`, `restart`, `quit`, `exit`, `help`, `keys`, `tips`, `objectives`, `options`, `speed`, `sound`, `video`, `network`, `save`, `load`, `victory`, `defeat`, `allies` or `messages` (the last four for their look: what they choose ends or changes the game) |
| `HYPERION_FONT`, `HYPERION_FONT_WIDE`, `HYPERION_FONT_BOLD`, `HYPERION_FONT_MONO` | font files in place of the ones in the exe (`HYPERION_FONT_MONO` the score screen's numbers) |
| `HYPERION_FONT_PETCH`, `HYPERION_FONT_PETCH_MEDIUM`, `HYPERION_FONT_PETCH_SEMI`, `HYPERION_FONT_PETCH_BOLD` | Chakra Petch's four cuts in place of the exe's, the HUD tooltips' face (`hud.md`) |

`hyperion_front.log` in the data folder records the window and refresh, which font each face
came from, the screen's state as it changes, the layout's complaints, and at the end the
frames shown, where a frame's time went and the planet's share; every line also goes to the
crash report's notes (`FrontLog`, `Log`).

## Adding a screen or a setting

A setting: add a row to `kSettings` under its tab and group, naming its read and write. An
on-or-off setting in the settings file takes `ReadFlag` and `WriteFlag` (or a write of its own that
calls `StoreFlag` and then its owner's setter) with its key in `pszKey`; anything else gets a read
and write pair above the table, the write calling its owner's setter so Accept applies it live.
Say in the row when it applies ("live", "next game", "restart"). It needs a `Bind` only when the
dialog must treat it its own way. A row goes in when the engine does what it says, not before. Write
the label and the note for a player who does not know how the game is made: what they will see or
hear, not how it is done. Once released, a row's name stays as it is. Mark the row's text `PT_`
and run `python tools/locale_catalog.py extract`.

A screen: put it in its own `port_front_<name>.cpp`, declare its `Open`, `Screen`, `Keys` and
`Result` in `port_frontscreens.h`, and give its result a `FRONT_*` value there. Add a
`SCREEN_*` (`port_front_internal.h`), name it in `ScreenId` (`port_front.cpp`), give it its branch in
`Home`, `Keys` and `Choose` (home is the step back from it), and read its `Result` in
`RunScreen`. Lay it out with the kit, and with `port_frontlobby.h` for anything lobby-shaped.
If it starts a game, say so in `Launches` so it fades to black first, and give its panel an id
`Return` can fade in. If the planet should move for it, call `WorldSetView`. Its text goes
through `PortText` and its kin, never English joined with `+`; then run `locale_catalog.py
extract` and commit `hyperion.pot` and the `.po` files with the code.

The skirmish, the benchmark and the trainer build their set-ups from the same pieces in
`port_frontlobby.h`, each with its own sizes: the option rows are 54 high in the skirmish,
46 in the benchmark and 48 in the trainer. Each screen keeps its own rule for when teams
exist, its colours (the skirmish's are the game's 65 and any colour, below; the benchmark's its
32), and its computer levels' tip, whose wording differs. `MapLayouts` keeps one map's
layouts at a time, which is enough while one set-up shows at once.

## Integration points

- `src117/lang/gluMain.cpp`, `gluCreat.cpp`, `gluCmpgn.cpp`, `gluExpCmpgn.cpp`,
  `gluLogin.cpp`: the five places a port function stands in for a glue screen.
- `src117/lang/gluScore.cpp`, `do_score_dlg`: `PortFrontScore` in the score dialog's run;
  `opt_dlgs.cpp`, `quit_to_menu_respond`: `PortFrontScoreAfterLeave`.
- `src117/lang/event_Win.cpp`: `PortFrontWndMsg` in the window procedure.
- The game menu: `modeless.cpp` (`PortGameMenuFor` in `modeless_dlg_startup`, which is split
  into `modeless_dlg_enter` and the load), `dlgFatal.cpp` (`PortGameMenuDrop` in
  `modeless_dlg_shutdown`), `gameloop.cpp` (`PortGameMenuStep`), `opt_dlgs.cpp` (what it shows
  and does, in bodies 1.17's handlers now share), `help.cpp` and `tips.cpp` (their tables),
  `VictDlg.cpp` (Victory's and Defeat's text and choice), `filters.cpp` (Alliances and Messaging,
  whose commands are `AlliesCommit` and `MessagesCommit`, shared with 1.17's handlers).
- `port_gpu.cpp`: `PortGpuUiBegin`/`PortGpuUiEnd` draw the frame; `shaders/ui.hlsl` is the one
  pass (`render.md`). `port_present.cpp`: `PortPresentFrontBegin` and
  `PortPresentFrontEnd` hand the window between the game and the menus, and `PortDisplay*` are
  the display settings.
- `port_settings.cpp`: the settings file, which also holds 1.17's own preferences.
- `port_launch.cpp`: `PortLaunchStart`, `PortLaunchReplayFile`, `PortLaunchLoadFile`,
  `PortLaunchMapFile`, `PortLaunchCanvas`, `PortLaunchSkirmishGame`.
- `port_mods.cpp`: the active mod gives the home screen its name, world, main button and mode.
- `port_control.cpp`: the live channel reads and sets settings through `PortSettingsLiveJson`,
  `PortSettingLiveWord` and `PortSettingLiveSet`, asks for snapshots, and can push a map or a
  canvas into `PortFrontLaunchNext`.
- `port_casc.cpp`, `port_smacker.cpp`: the Remastered install Settings points to, and 1.17's
  campaign clips the episode cards play (with a Remastered install alone, its `.webm` of the
  same name, whose clear ground is keyed out as 1.17's black is: `ClipOpenWebm`).
- `port_front_lan*.cpp`: the LAN screens run inside this loop (`LanOpen`, `LanScreen`,
  `LanResult`); they are the LAN doc's.

## Gotchas

- Every `Open` needs its `Close`. A `Close` with nothing open would close Clay's root and
  corrupt the layout from there on, so `LayoutCheckEnd` refuses it and logs the caller once;
  a frame that leaves elements open says so in the log.
- Clay keeps scroll offsets for only ten clipping elements and releases those not laid out in
  `Clay_UpdateScrollContainers`, which `UiLayoutBegin` calls every frame. Cut text to fit
  (`Elide`) rather than clipping every cell, or a panel that does need to scroll gets no
  record.
- `g_strings`, `g_draws` and `g_customs` are deques because Clay holds pointers into them
  until the layout is drawn: keep a string alive with `Keep`, never a pointer into a local.
- A dialog takes keys only from the frame after it shows (`g_nFrameNo`), so the key that
  opened it does not also answer it.
- Settings' values are not live: `g_set` is the dialog's copy, and only `SettingsAccept`
  writes. A row with a read and no write draws as a setting that cannot be changed.
- Accept runs inside the menus' frame, which holds a swapchain image until it is shown, so a
  setter it calls must not change the swapchain there: `PortGpuVsyncSet`
  holds its change for the next frame (`GpuSwapchainWaiting`, `render.md`). Over a game it
  waits for `SettingsGameStep` instead.
- `HYPERION_FRONT_SNAP`, `_OPEN` and `_SETTINGS` suppress the entrance, so a check sees the
  screen settled; `HYPERION_FRONT_ENTER=1` brings it back.
- If `PortGpuUiBegin` fails ten times on the first frame the front end gives up, logs why and
  lets 1.17's menu run for the rest of the session.
- `AfterGame` consumes the one visit to the campaign screen per game, so an early return out
  of `PortFrontCampaign` must not skip it.
- A game in a background window stops while it has no focus unless the live channel is open
  or Settings' Run in the background is on (`hyperion-exe.md`), so a check of the game menu passes `--control`, or the menu asked for by
  `HYPERION_GAME_MENU_OPEN` never opens. A window capture that waits for a new frame gets none
  while the menu holds a single-player game; `PrintWindow` takes the last one.
- A table or picture 1.17 loads with `load_game_data` must be there: a missing file is 1.17's
  fatal file error, which ends the game with no crash report. Check a Remastered install's
  files too, which serve 1.17's tables only where `port_remastered.cpp` makes them (Keystroke
  Help's `help_txt.tbl` was missing until 2026-10-25); `PortHelpOpen` looks for its table first
  and the panel says so when it is missing.
- A real victory or defeat comes a few seconds after the last building goes (`victory_update`'s
  check), not at once. A check that removes a player's units through the live channel (`clear`,
  single player only) waits for the panel before it answers it, or its key reaches the game.
- 1.17's own dialogs answer a letter by its character (`WM_CHAR`); the game menu, like the
  menus, by the key going down. A script driving both posts both. A posted click reaches a
  background window only with `HYPERION_TEST_MOUSE=1` and `PORT_TEST_MOUSE` (0x1000) in its
  `wParam`; a posted Alt key does not reach 1.17's accelerators, which read the keys' state.

## Open items

- Collections and Hotkeys in the Menu are greyed (`Enabled`'s `kNotYet`).
- The mission briefings, 1.17's title screen and the multiplayer ID screen are still 1.17's.
- Over a game, Settings has no CPU throttle row (1.17's Speed dialog's): Performance's "Rest
  between frames" covers it, and Remastered has none.
- Victory's Continue Playing, in a multiplayer game, has not been tried: the live channel's
  `clear`, which a check ends a game with, is single player only.
- The score screen has the mockup's StarCraft II look; its Remastered look is to come. A LAN
  room's game ends on 1.17's score dialog's way home, which has not been tried with the native
  screen up.
- Three Settings rows have no read or write yet, each with its `pszNeeds`: smooth unit turning, the language and text size. Unit voices, Cinematic
  subtitles and the Mature language filter are the data layer's (`data.md`, "Sound" and
  "Video"), Classic, on and on unless set, and need the Remastered install as the HD art does.
  Art's Remastered HD, HD lighting and Unit voices' Remastered are Remastered's paid content,
  held by the user's decision of 2026-10-21: greyed, with the reason (`PaidSetting`,
  `PortRemasteredOwned`, `data.md`). Mouse sensitivity and Hardware cursor are the present
  layer's (`render.md`, the settings it reads), both off unless set: the cursor from half
  Windows' speed to twice it while it is held in the window, and the game's cursor drawn by the
  system with the original's art. Master volume,
  Sound in the background and Sounds at once are the mixer's (`data.md`, "Sound"); they start as
  the original plays, at full, silent behind another window and eight at once. Classic art filtering is the presenter's
  (`render.md`, the frame's steps), Sharp unless set; Console skin and Console layout are the
  console's (`render.md`, "The console and the overlay"), by race and to the edges unless set;
  Player colours is full colour's (`render.md`, "Full colour"), Exact unless set.
- The skirmish set-up greys computer personalities and locked teams, the game chooser and team
  columns past 24 players. Its observers' frame has one observer's slot in Skirmish's own set-up,
  the player or empty (`ObserverRow`, `gameplay.md`, "Watching a skirmish of computers");
  observers of a multiplayer game wait for multiplayer.
- Online, Leaderboards and Replay TV on the replays screen wait for online play.
- Hyperion's menus do not draw in a browser build.

## Further reading

- `../hyperion-exe.md`: the program, the data folder and the rest of the environment.
- `render.md`: the GPU presenter and the one UI pass.
- `loop.md`: the game loop and the settings the Performance tab binds to.
- `../../../docs/versioning.md`: the release notes the home screen's notifications come from.
- `../../src117/port/front/port_frontscreens.h`: the contract every screen implements.
