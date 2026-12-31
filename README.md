# Hyperion

A source port of **StarCraft: Brood War**: a native 64-bit program for Windows, Mac, Linux and
Android that plays the game as the original engine does, with better performance and room to grow.
Your maps, classic replays and saved games play as they always have. Expanded unit tables
make room for new units and races, and mutators add new twists to skirmish and local
multiplayer matches.

Hyperion is an early beta. Builds are on the [Releases](../../releases) page.

## What it adds

- **Bigger games.** Maps up to 512 × 512 tiles and up to 32 players. Support for map editors
  to come.
- **Modern controls.** Select up to 255 units, with StarCraft: Remastered's order fixes. Play with
  keyboard and mouse or a controller, and change what each button does.
- **Android.** Phones, foldables and handheld game devices, by touch or with a controller, with
  on-screen buttons you can move and resize.
- **Any screen.** Widescreen and ultrawide, camera zoom, and HUD designs across the bottom or
  in a column at either side. Players can make their own HUD designs
  (`engine/docs/hud-format.md`), and more tools for it are planned.
- **Skirmish options.** Computer levels from Very Easy to Cheater, handicaps, mutators, and a
  wider range of colours for every player.
- **Replays.** A replay HUD with every player's figures, a slider through the game, and
  computer games to watch.
- **Your network.** Host a room on your local network and play with friends.
- **13 languages.** The game and Hyperion's menus in English, German, French, Italian, Spanish
  (Spain and Mexico), Portuguese (Brazil), Polish, Russian, Japanese, Korean, and Chinese
  (Simplified and Traditional). Hyperion uses your StarCraft's language unless you choose
  another in Settings.

## Planned

- **Mods.** Mods with their own sounds, music, art and video in common formats
  (`docs/mod-data.md`). The framework to make this easier is in progress.

## You need your own game files

Hyperion contains none of StarCraft's files. It reads them from your own install, either
**StarCraft: Remastered** from Battle.net (free) or a classic **Brood War** install with its MPQ
files.

## Installing on Android

Android 10 or later on a 64-bit ARM device with Vulkan. You need a computer with
StarCraft on it, Remastered or classic, and a USB cable.

1. On the device, download the `.apk` from [Releases](../../releases) and open it. Allow installs
   from the app you opened it with, then tap Install. If a Samsung phone refuses, turn off Auto
   Blocker (Settings, Security and privacy) for the install, and turn it back on afterwards.
2. Open Hyperion once, so it makes its folder, and close it.
3. Connect the device to the computer by USB and choose File transfer on the device.
4. From your StarCraft folder, copy the game's files into
   `Android/data/dev.hyperionhq.hyperion/files/StarCraft` on the device:
   - from StarCraft: Remastered, `.build.info` and the `Data` folder (about 5.5 GB);
   - from a classic StarCraft, `StarDat.mpq`, `BrooDat.mpq`, `StarCraft.mpq`, `BroodWar.mpq`,
     `patch_rt.mpq` and `Local.dll` (about 1.3 GB).

   Copy your `Maps` folder there too if you want its maps.
5. Open Hyperion again.

A newer `.apk` installs over the old one and keeps your profiles and saves. Uninstalling Hyperion
deletes them. Hosting a room isn't available on Android yet.

## AI disclosure

Most of Hyperion was built with AI tools, including the reverse engineering of StarCraft 1.16.1
and 1.17 that its game code is based on. The planning, structure and direction of the project
are my own. I use AI to work faster, and I review its work and make the final decision on every
change. No AI image generation is used: Hyperion's own visual design is made in code.

## Building

From `engine/`, with Python 3, first fetch the libraries the build needs (`THIRD-PARTY.md`):

    python tools/get_libraries.py

Then build for your platform:

| Target | Command | Needs |
|---|---|---|
| Windows x64 | `python tools/build_engine_x64.py` | Visual Studio 2026 with the C++ workload |
| Linux x64 | `python tools/build_engine_linux.py` | Docker, or a Linux machine with clang, lld, CMake and Ninja |
| Linux arm64 | `python tools/build_engine_linux.py --arch arm64` | the same |
| Mac (Apple silicon) | `python tools/build_engine_linux.py`, then `python tools/package.py --mac`, on the Mac (`BUILDING.md`) | Xcode's command line tools, CMake and Ninja |
| Android arm64 | `python tools/build_engine_android.py`, then `python tools/package_android.py` | the Android SDK with its NDK, and a JDK |
| Browser | `python tools/build_engine_web.py` | Docker (Emscripten) |

On Windows, keep the checkout at a short path such as `C:\hyperion`: some libraries' CMake
builds fail under a long one. `BUILDING.md` has each platform's steps in full, how to start the
build with your game files, and the tests to run. How the program is laid out, area by area:
`engine/docs/modules/overview.md`. Every variable and command line option:
`engine/docs/hyperion-exe.md`.

## Contributing

Bug reports, crash logs and ideas are welcome in the issues. After a crash, Hyperion's `Data`
folder holds `hyperion_crash.log`; attaching it helps. For code and translations, see
`CONTRIBUTING.md`.

## Want to give feedback?

Open an issue to give feedback and share ideas for features you'd like to see.

## Acknowledgments and special thanks

- Heinermann and Starsurgical, for reverse engineering guidance and for sharing the names they
  gave in their own work for us to consider.
- The BWAPI community, for offsets, function names and years of shared knowledge.
- [AbyssEngine](https://github.com/AbyssEngine/AbyssEngine) and
  [OpenDiablo2](https://github.com/OpenDiablo2/OpenDiablo2), an architectural reference for
  rebuilding Blizzard-era engines.
- Daniel Roster (Nathan Baggs' Gaff Discord), who pointed us at both engines.
- The decompilation community at large, whose methods (from the Super Mario 64 and Ocarina of
  Time projects on) this work follows.
- The authors of the libraries and fonts in `THIRD-PARTY.md`.

## License

Hyperion's own code and documentation are under the MIT license (`LICENSE`). The libraries it
builds with keep their own licenses (`THIRD-PARTY.md`).

Hyperion is a fan project. It is not affiliated with or endorsed by Blizzard Entertainment.
StarCraft and Brood War are trademarks of Blizzard Entertainment.
