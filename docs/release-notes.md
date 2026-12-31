# Hyperion release notes

What changed in each version of Hyperion, newest first. The game shows the same under Menu,
Patch Notes. Versions are numbered as `docs/versioning.md` says; this page is written from
`engine/notes/release-notes.json` by `engine/tools/release_notes.py md`.

## v0.8.0-beta, 2026-12-30

**New Settings, controllers and support for Android devices.** Hyperion now runs on Android devices. Settings laid out again, controller support, new ways to command your army, and much faster large battles.

Hey all, Happy Holidays. I had some time to do some more updates to this recently and implement some latest engine updates done for future expandability, some updates for security measures, and also begin branching onto devices like Android phones and gamepad devices like numerous snapdragon or similar consoles lately. Also added in support for secondary screen devices as well to utilize that extra window. Also took some time to really think on how to make it work for mobile device. Foldable devices work well with this like the Galaxy Fold. If enough interest I can look into ios for iphones and the Duo.

Also took some inspiration from the latest DoW4 game to consider other control schemes possible and use of an attack box selection for right click. Purely optional but it's in Settings, under Gameplay features. Also as mentioned revamped customization of controller input support for gamedevices. Controller support is not perfect but I did the best with how I think it can work, while letting you have more flexibility on what buttons and actions do. Any feedback always helps.

Lastly, as mentioned in old discord which is now closed, my time is very limited now due to changes. However, every now and then as I have time I'll do some more updates on game modes to add to the game as a whole, while making it purely optional or as separate mod or game mode. The project remains open so should anyone wish to do their own custom thing you're more than welcome to as long as it stays open as well. Hope to have another update sometime end of next month. By then I'll integrate proper update notification support as well as currently you would have to be aware of github page or follow to stay updated. Something for next time!

### New

- **Android devices.** Play on Android phones, foldables and handheld game devices, by touch or with a controller. The menus are laid out for small screens, and on a device with two screens the lower one shows the map, your orders and your army. The README has the steps to install it and add your StarCraft files.
- **Your controls.** Settings has a new Controls page. Start from a ready-made keyboard layout (Classic, Grid, or W A S D to move the map), then change any key. Each action can have two keys, and you can set the keys for a unit’s command buttons. Classic’s keys stay the default.
- **Controllers.** Plug in a gamepad and play, in the menus and in a game. Pick one of three layouts: one job for each button, an order panel on the d-pad, or like a mouse. Then change what each stick and button does, including when you hold it, press it twice or combine it with another. Set the pointer and map speed, stick dead zone and more. Orders can open as a wheel around the pointer, and button pictures match Xbox, PlayStation or Nintendo controllers.
- **Touch controls.** Tap to select and send units, and pinch to zoom. Choose from four ways to play: drag to move the map, drag to draw a box, hold for orders, or tool buttons. Then change what each touch does, and how long a hold is or how close a tap must be.
- **Your own touch layout.** Move, resize, reshape or remove any part of the touch screen’s HUD, and add buttons for the actions you use most. Folding devices keep a layout for each screen. Save your setups by name and share them as a code.
- **Group attack.** Drag a box with the right mouse button and your units attack every enemy in it. Off until you turn it on in Settings.
- **Rally and patrol lines.** See where a building’s units will gather and where a patrol walks, on the map and minimap.
- **Control groups show their units.** Each group shows pictures of its units and how many there are.
- **StarCraft or Brood War.** Choose which one each skirmish or room plays.
- **Rich starting bases.** A new choice for the Rich resources mutator.
- **Hyperion’s pathing and formations.** Optional ways for units to move: pathing keeps crowds moving, and formations march a group together. Normal games use classic pathing unless you choose Hyperion’s in Settings or a game’s setup. Games with more than 8 players, or on maps past 256 × 256, start with Hyperion’s.

### Improved

- Settings is grouped by purpose, with clearer wording.
- Large battles run much faster and use more of your processor.
- Realistic planets behind the menus, and a new match countdown.
- Scrolling responds at once at any zoom.

### Changed

- New installs start at Fastest game speed.
- Release notes on the home screen close by themselves.
- The Frames ahead and Game timing settings are gone. Hyperion now handles both by itself, with no visible difference.

### Fixed

- Menu music starts again after you leave a game.
- The mouse no longer jumps to Multiplayer when you open Campaign or Skirmish.
- Units no longer blink out for a moment in games with more than 8 players.
- Fixed a crash in very large games.
- Other bug fixes and improvements.

## v0.7.4-beta, 2026-11-10

**Saved games fix.** Fixes saved games that would not load after restarting Hyperion.

### Improved

- The map format guide for editor authors is rewritten to explain each change from StarCraft’s own format.

### Changed

- Games saved in this version do not load in earlier versions.

### Fixed

- Saved games load again after Hyperion is restarted, including saves made in v0.7.3-beta.
- Saved games are much smaller again.

## v0.7.3-beta, 2026-11-10

**Map and mod groundwork, and fixes.** Groundwork for larger maps and deeper mods, and fixes for games with more than 8 players.

### Changed

- **Groundwork for maps.** Hyperion’s map format is documented for map editors: maps up to 512 by 512 tiles in any width and height, and up to 64 players. A map can also say it keeps the original’s limits.
- **Groundwork for mods.** Mods can run scripts, mark areas on the map and minimap, add statuses and change the unit panel. Tools for making such mods come in a later release.

### Fixed

- Melee games with more than 8 players no longer start a player with nothing.
- Replays of games with more than 12 players seat a player who was destroyed before the end.
- Building placement previews no longer draw over attack overlays, nor health bars over selection circles.
- Some early-format maps load again as Use Map Settings.
- Screenshots save the window as shown, with the HUD design and full colour.
- Safer reading of sound files from mods and maps.
- Various other bug fixes.

## v0.7.2-beta, 2026-11-04

**Start-up and campaign scene fixes.** Hyperion now starts on PCs where the graphics driver hangs or fails, and campaign scenes that move the camera now always start.

### Fixed

- **Starting on some graphics drivers.** On some PCs, laptops with two graphics chips in particular, Hyperion stopped at a black screen while starting. If the graphics driver hangs or fails, Hyperion now restarts by itself after 20 seconds and draws another way, down to one that needs no graphics driver at all. You can also choose one yourself: Hyperion.exe --renderer sdl, or --renderer software as the last resort. The start-up report now names your graphics card and its driver.
- **Campaign scenes that didn't start.** A scene that moves the camera to a place on the map sometimes never started, which held up the mission. This sometimes happened if you had scrolled while zoomed in or out, or dragged the map with the middle mouse button.

## v0.7.1-beta, 2026-10-30

**Language support, mod system updates and security fixes.** Hyperion and the game in 13 languages, groundwork for mods to bring their own sounds, art and video, better help when Hyperion can't start or crashes, and security fixes.

### New

- **Language support.** Hyperion and the game can now be played in 13 languages: English, German, French, Italian, Spanish (Spain), Spanish (Mexico), Portuguese (Brazil), Polish, Russian, Japanese, Korean, Chinese (Simplified) and Chinese (Traditional). Hyperion uses your StarCraft's language by default. You can change it in Settings, Interface, Language. You can type chat and names in your language, including Japanese, Korean and Chinese. If you spot a mistake, let us know.
- **Mod system updates.** Groundwork so mods can do much more later. Mods can bring their own sounds and music in common formats (MP3, OGG, FLAC), and their own unit portraits, buttons and unit pictures. Mods can use regular image files (PNG and others) for unit art, drawn sharp and in full colour, with larger and smoother-turning units. Mods can bring their own videos and cinematics in common formats (MP4 and others), up to 4K. The game's own cinematics play in full colour, and the campaign screen lets you watch them again. Mod makers can check a mod for problems before anyone plays it. Maps that go past what a classic map can hold (larger than 256 by 256, more than 8 players, triggers for more players, or a mod's own units) now carry their own version number in the map's header, so map sites and editors can tell them apart from classic maps. Classic maps keep their own version and play as before.
- **Better start-up and crash handling.** If Hyperion can't start, or crashes, a window explains what happened and gives you a short report to copy and send us, for example on Discord. Hyperion keeps a log of each start and a report of each crash in its folder, to help us find the problem.

### Changed

- **The music player, for now.** The music player is out of Hyperion for now. It will come back as an add-on, once Hyperion supports add-ons that anyone can make and turn on.
- **Programs that control Hyperion.** Debug Tools' live channel now only accepts programs that have the key Hyperion makes each time it starts, and turning on a mod that uses the channel asks you first. The tools that come with Hyperion find the key themselves. More changes to how programs and AI tools connect to Hyperion are planned.

### Fixed

- **Changing the HUD during a game.** Changing the HUD design during a game left the old HUD on screen and still in control. The new HUD didn't respond, and in campaign missions the map stopped taking clicks.
- **Portraits after changing the HUD.** The unit portrait stopped animating after changing the HUD during a game.
- **StarCraft in other languages.** StarCraft installed in other languages would not start due to an incompatibility.
- **Campaign screen.** On the campaign screen, pressing Escape just as a mission was starting could change the screen underneath it.
- **Security: files.** As a precaution, Hyperion now checks replays, maps, saved games, mods and videos more carefully, so a damaged or deliberately made file can't crash Hyperion or run code on your computer.
- **Security: rooms on your network.** As a precaution, a room and its browser page only accept what they should, and passwords and keys no longer show in the list of running programs or in crash reports.
- **Watching a room's match.** Watching a match in a room could freeze for good when a lot happened at once.
- **Damaged replays.** A damaged replay could make Hyperion stop responding.

## v0.6.29-beta, 2026-10-27

**Initial release.** Hyperion's first public build: StarCraft and Brood War on an engine of its own, played from the free StarCraft on Battle.net or a classic install. New menus, the game drawn on your graphics card at any size, bigger games, rooms on your network and more.

### New

- **Plays from your StarCraft.** The free StarCraft on Battle.net or a classic install is all Hyperion needs; no StarCraft.exe. Settings, Data and mods, Game files chooses which.
- **New menus.** Home, Campaign, Skirmish, Multiplayer, Replays and Settings, new, with Remastered's settings: mouse sensitivity, voices and subtitles, console skins and the chat filter.
- **Drawn on your graphics card.** Full colour at any resolution through Vulkan or Direct3D 12. Games fill a wide screen, or keep 4:3 or 16:9, and the camera zooms out over a battle.
- **HUD designs.** Mech and Classic, Mech across the foot or down a side, full or small, in three materials, lit in a colour you choose, with a live picture in Settings.
- **Bigger games.** Up to 32 players on maps up to 512 by 512 tiles, and 64 players as an experiment. Selections and control groups of up to 255, and buildings selected together with subgroups to Tab through.
- **Skirmish.** Team matches, computer players from Very Easy to Elite and three Cheater levels, a handicap for each player, mutators, and a new score screen.
- **Hyperion's rules.** New games play by Hyperion's rules, with Remastered's order fixes; the classic rules are a choice. Replays always play as they were recorded.
- **Replays.** Every classic replay plays frame for frame as it did. Replay TV plays replays one after another, and big games can be saved and loaded.
- **Rooms on your network.** Host a room and others join from Hyperion or from a browser on a phone or PC. Watch matches live, a few seconds behind.
- **Your hotkeys.** A profile's own keys, and the command card's keys as Classic or Grid.
- **The music player.** Ctrl+F9 in a game: the game's soundtrack, your own music, or what your other apps play. Off until you turn it on in Settings, Sound.
- **Mods and maps.** Mods add units, races and spells as data. Hyperion's own map format holds bigger maps and more players, and maps from Remastered's editor and EUD maps play as Remastered plays them.
- **Windows, Linux and Mac.** 64-bit Windows, Linux on x86-64 and ARM64, and the Mac on Apple silicon with macOS 13 or later.
- **Works in progress.** The benchmark and the trainer are included to try, and say so.
