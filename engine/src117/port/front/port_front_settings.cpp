// port_front_settings.cpp -- Settings (docs/front-end.md, F3): the rows, what each reads
// and writes (1.17's options, Hyperion's settings), the dialog and its controls, its keys,
// and the rows as the live channel lists and sets them. Presentation only.
#include <windows.h>
#include <math.h>
#include <stdio.h>
#include <string.h>
#include <algorithm>
#include <mutex>
#include <string>
#include <vector>
#include <SDL3/SDL.h>
#include "../platform/port_json.h"  // PortJsonQuote
#include "port_frontkit.h"
#include "port_frontscreens.h"
#include "../loop/port_clock.h"
#include "port_front.h"
#include "../render/port_gpu_hd.h"  // PortGpuHdCan, PortGpuHdSet, PortGpuHdLightingSet
#include "../render/port_overlay.h"  // PortOverlayReread
#include "../platform/port_paths.h"  // PortDataFolder
#include "../render/port_present.h"
#include "../render/port_teamcolor.h"  // PortTeamShownReread
#include "../render/port_view.h"  // PortViewShape, PortViewChoose
#include "../gameplay/port_groupattack.h"  // GroupAttackWantedSet
#include "oc_data.h"        // OC_VA, where 1.17's data is
#include "gds_inifile.h"    // ini_file_close
#include "gds_vidinimo.h"   // get_gamma, set_gamma
#include "net_mgr.h"        // net_get_latency, netmgr_set_latency, send_net_cmd_SetSpeed
#include "replay.h"         // replay_get_initial_game_speed
#include "snd.h"            // snd_set_options
#include "statport.h"       // get_playback_option, set_playback_option
#include "videodlg.h"       // exit_video_opts
#include "../render/port_gpu.h"
#include "../loop/port_workers.h"  // PortCoresSet
#include "../data/port_install.h"  // PortInstallChosen, PortInstallChoose, PortInstallClassicCheck
#include "../data/port_language.h"  // the Language row
#include "../data/port_mods.h"
#include "../data/port_remastered.h"  // PortGameSource
#include "../render/port_console.h"  // PortConsoleEdgesSet
#include "../render/port_hwcursor.h"  // PortHwCursorSet
#include "../data/port_sound.h"  // PortSoundMaster, PortSoundBackground, PortSoundVoicesSet
#include "../data/port_subtitles.h"  // PortSubtitlesSet
#include "../data/port_chatfilter.h"  // PortChatFilterSet
#include "../platform/port_settings.h"
#include "../lan/port_instance.h"  // PortInstanceRestart
#include "port_ui.h"
#include "../../gen/globals117.h"
#include "port_front_internal.h"

using namespace FrontKit;

namespace Front {

// ---------------------------------------------------------------------------
// ---------------------------------------------------------------------------
// Settings: SC2's Options dialog over the blacked-out home screen, in SC2's units, 1200 to the
// screen's height (Sc). Nine tabs down the left under three headings; a tab's rows stand in boxes,
// one a group, in two columns, and the foot of the well says what the row under the pointer does.
// Gameplay features gives each of its rows a switch and its words beside it. A row names its read
// and write, of classic's option values or of Hyperion's settings file (port_settings.cpp).
// Nothing applies until Accept (docs/modules/front-end.md).
//
// The game menu's Options opens the same dialog over a game (port_front_gamemenu.cpp),
// in place of classic's Speed, Sound, Video and Network dialogs. There the rows a game cannot take
// are greyed (Locked), the speed goes out as classic's Speed dialog sends it, the latency as its
// Network dialog does, and Accept waits for the game menu's step, out of the frame.

// CTL_CHOICE shows its words as round buttons, CTL_MENU as a pulldown.
// CTL_THEME: the colour theme's presets and Custom's picker (port_front_theme.cpp)
enum Control { CTL_TOGGLE, CTL_SLIDER, CTL_STEPS, CTL_CHOICE, CTL_MENU, CTL_PATH, CTL_THEME };

// The rows the dialog draws, applies or checks its own way; BIND_NONE for the rest, whose row
// says all there is.
enum Bind {
  BIND_NONE,
  BIND_MSCROLL,         // the scroll speeds, which step 0 to 6
  BIND_KSCROLL,
  BIND_LATENCY,         // a multiplayer game's latency, changed only in one (NetGame)
  BIND_DISPLAY,         // a window, full screen or borderless (PortDisplayKind), applied by Accept
  BIND_RESOLUTION,      // the monitor and size (PortDisplayPick, g_resPick), as Display offers them
  BIND_ART,             // HD art, which needs the Remastered install
  BIND_HD_LIGHTING,     // and its lighting
  BIND_REMASTERED_FILES,  // Remastered's subtitles and chat filter, which need the install too
  BIND_REMASTERED_PAID,   // Remastered's recordings, its paid content like the HD art
  BIND_CONSOLE_LAYOUT,  // the HD console's, which acts only with the HD art
  BIND_LAST_FIRST,      // a choice whose words are shown last first, its default leading
  BIND_DATA_FOLDER,     // shown: PortDataFolder
  BIND_SETTINGS_FILE,   // shown: PortSettingsPath
  BIND_GAME_FILES,      // the kind of install the game's files come from (port_install.cpp)
  BIND_CLASSIC,         // the classic StarCraft folder, with Browse and its note (g_classicPick)
  BIND_REMASTERED,      // the Remastered install, with Browse and its note (g_remasteredPick)
  BIND_MODS_FOLDER,     // where the mods are, with Browse (g_modsPick)
  BIND_THEME,           // the menus' colours (port_frontkit.cpp) and Custom's picker (g_custom)
  BIND_LANGUAGE,        // the language (port_language.cpp), its words made as the row is read
};

struct SetValue {
  float f;
  bool bOn;
};

struct Setting;

// Where a row's value lives. A write returns true when what it changes waits for a restart.
typedef SetValue (*SettingRead)(const Setting &s);
typedef bool (*SettingWrite)(const Setting &s, const SetValue &v);

struct Setting {
  const char *pszTab;
  const char *pszGroup;   // its box's heading in the tab
  const char *pszName;    // its name on the live channel, which stays when the label changes
  const char *pszLabel;
  Control control;
  const char *pszWords;   // choices, a slider's ends, keys or a path, split by '|'
  float fDefault;         // a toggle's 0 or 1, a slider's 0 to 1, a choice's index
  bool bToggle;           // a slider with a check box, greyed while off
  const char *pszFrom;    // "Classic", "SC:R" or "Hyperion"
  const char *pszApplies; // "live", "next game" or "restart"
  Bind bind;
  SettingRead pfnRead;    // NULL: drawn at fDefault, as a row that only shows
  SettingWrite pfnWrite;  // NULL: it cannot be changed
  const char *pszKey;     // its name in the settings file's "hyperion" section, for a shared read or write
  const char *pszLine;    // what it does, in a line
  const char *pszNote;    // Gameplay features: who chooses it, and where it does not hold
};

// ---------------------------------------------------------------------------
// Where the settings' values live: 1.17's globals and option dialogs for the classic ones,
// Hyperion's settings file and the modules that use them for its own. Each row of kSettings
// names its read and write from here.

#ifndef gOptions
#define gOptions (*reinterpret_cast<DWORD *>(OC_VA(0x6D3130u)))
#endif
#ifndef dword_6D3134
#define dword_6D3134 (*reinterpret_cast<int *>(OC_VA(0x6D3134u)))  // mscroll
#endif
#ifndef dword_6D3138
#define dword_6D3138 (*reinterpret_cast<int *>(OC_VA(0x6D3138u)))  // kscroll
#endif
#ifndef gnMusicVolume
#define gnMusicVolume (*reinterpret_cast<int *>(OC_VA(0x6D313Cu)))
#endif
#ifndef gnSfxVolume
#define gnSfxVolume (*reinterpret_cast<int *>(OC_VA(0x6D3140u)))
#endif
#ifndef dword_6D3148
#define dword_6D3148 (*reinterpret_cast<DWORD *>(OC_VA(0x6D3148u)))  // the option bits
#endif
#ifndef dword_6D314C
#define dword_6D314C (*reinterpret_cast<int *>(OC_VA(0x6D314Cu)))  // m_mscroll
#endif
#ifndef dword_6D3150
#define dword_6D3150 (*reinterpret_cast<int *>(OC_VA(0x6D3150u)))  // m_kscroll
#endif
#ifndef gbColorCycle_g
#define gbColorCycle_g (*reinterpret_cast<DWORD *>(OC_VA(0x50E138u)))
#endif

bool g_bSettingsGame;               // the dialog is over a game (the game menu's Options)

bool g_bAcceptAsked;                // and Accept waits for the game menu's step (SettingsGameStep)

std::string g_remasteredPick;       // "StarCraft: Remastered install" as the dialog shows it

std::string g_remasteredOpened;     // and as it was when the dialog opened

std::string g_remasteredNote;       // why the folder Browse gave was not taken

std::string g_classicPick;          // "Classic StarCraft folder" as the dialog shows it

std::string g_classicOpened;        // and as it was when the dialog opened

std::string g_classicNote;          // why the folder Browse gave was not taken

std::string g_modsPick;             // "Mods folder" as the dialog shows it

std::string g_modsOpened;           // and as it was when the dialog opened

float Clamp01(float f)
{
  return f < 0.0f ? 0.0f : f > 1.0f ? 1.0f : f;
}

SetValue Value(float f)
{
  SetValue v = {f, true};
  return v;
}

bool On(const SetValue &v) { return v.f > 0.5f; }

// Hyperion's on-or-off settings, under the row's key; unset, the row's default.
SetValue ReadFlag(const Setting &s)
{
  double d = s.fDefault;
  PortSettingNumber("hyperion", s.pszKey, &d);
  return Value(d != 0.0 ? 1.0f : 0.0f);
}

bool StoreFlag(const Setting &s, const SetValue &v)
{
  PortSettingSetNumber("hyperion", s.pszKey, On(v) ? 1.0 : 0.0);
  return On(v);
}

bool WriteFlag(const Setting &s, const SetValue &v)
{
  StoreFlag(s, v);
  return false;
}

bool WriteConfine(const Setting &s, const SetValue &v)
{
  PortConfineSet(StoreFlag(s, v));
  return false;
}

bool WriteGroupAttack(const Setting &s, const SetValue &v)
{
  GroupAttackWantedSet(StoreFlag(s, v));
  return false;
}

bool WriteVsync(const Setting &s, const SetValue &v)
{
  PortGpuVsyncSet(StoreFlag(s, v));
  return false;
}

// the game timer, APM and the frame rate over the game (port_overlay.cpp)
bool WriteOverlayFlag(const Setting &s, const SetValue &v)
{
  StoreFlag(s, v);
  PortOverlayReread();
  return false;
}

bool WriteAllyColours(const Setting &s, const SetValue &v)
{
  StoreFlag(s, v);
  PortTeamShownReread();
  return false;
}

bool WriteHdLighting(const Setting &s, const SetValue &v)
{
  PortGpuHdLightingSet(StoreFlag(s, v));
  return false;
}

bool WriteHwCursor(const Setting &s, const SetValue &v)
{
  PortHwCursorSet(StoreFlag(s, v));
  return false;
}

bool WriteConsoleLayout(const Setting &s, const SetValue &v)
{
  PortConsoleEdgesSet(StoreFlag(s, v));
  return false;
}

bool WriteFullColour(const Setting &s, const SetValue &v)
{
  PortGpuFullColourSet(StoreFlag(s, v));
  return false;
}

// Hyperion's mixer (port_dsound.cpp): Master volume, a level of 0 to 1 under the row's key,
// and Sound in the background.
SetValue ReadLevel(const Setting &s)
{
  double d = s.fDefault;
  PortSettingNumber("hyperion", s.pszKey, &d);
  return Value(Clamp01(static_cast<float>(d)));
}

bool WriteMasterVolume(const Setting &s, const SetValue &v)
{
  const float f = Clamp01(v.f);
  PortSettingSetNumber("hyperion", s.pszKey, f);
  PortSoundMaster(f);
  return false;
}

bool WriteBackgroundSound(const Setting &s, const SetValue &v)
{
  PortSoundBackground(StoreFlag(s, v));
  return false;
}

// "soundsAtOnce", the count itself; the row's choices are its steps.
const int g_anSoundsAtOnce[] = {8, 16, 32, 64, 128};

SetValue ReadSoundsAtOnce(const Setting &)
{
  const int n = PortSoundSlots();
  int k = 0;
  while (k + 1 < 5 && g_anSoundsAtOnce[k + 1] <= n)
    ++k;
  return Value(static_cast<float>(k));
}

bool WriteSoundsAtOnce(const Setting &, const SetValue &v)
{
  const long k = lroundf(v.f);
  const int n = g_anSoundsAtOnce[k < 0 ? 0 : k > 4 ? 4 : k];
  PortSettingSetNumber("hyperion", "soundsAtOnce", n);
  PortSoundSlotsSet(n);
  return false;
}

// Drawn in HD at once when this run can; else (HYPERION_GPU_SCENE=off) it waits for a run
// with the GPU scene.
bool WriteArt(const Setting &s, const SetValue &v)
{
  const bool bOn = StoreFlag(s, v);
  if (PortGpuHdCan())
    PortGpuHdSet(bOn);
  else if (bOn)
    return true;
  return false;
}

// 1.17's own options. sgPrefs "speed": the single-player game speed, 0 to 6; a replay's is the
// one it was recorded at, as 1.17's Speed dialog shows it.
SetValue ReadSpeed(const Setting &)
{
  const DWORD dw = gwGameMode == 3 && gPlayback ? static_cast<DWORD>(replay_get_initial_game_speed()) : gOptions;
  return Value(static_cast<float>(dw > 6 ? 6 : dw));
}

// In a game, a command, as 1.17's Speed dialog sends it, which the replay keeps; a multiplayer
// game and a replay keep their own.
bool WriteSpeed(const Setting &, const SetValue &v)
{
  const int n = static_cast<int>(lroundf(v.f));
  if (gwGameMode != 3) {
    gOptions = static_cast<DWORD>(n);
    PortSpeedKeep(true);
  } else if (!gbMultiPlayerMode && !gPlayback)
    send_net_cmd_SetSpeed(n);
  return false;
}

// "mscroll" and "kscroll", 0 to 6, and the multiplayer rates alike: 1.17's dialog sets
// whichever the game is in, and shows a multiplayer game's.
SetValue ReadMouseScroll(const Setting &)
{
  return Value(Clamp01((gwGameMode == 3 && gbMultiPlayerMode ? dword_6D314C : dword_6D3134) / 6.0f));
}

bool WriteMouseScroll(const Setting &, const SetValue &v)
{
  dword_6D3134 = dword_6D314C = static_cast<int>(lroundf(v.f * 6.0f));
  return false;
}

SetValue ReadKeyScroll(const Setting &)
{
  return Value(Clamp01((gwGameMode == 3 && gbMultiPlayerMode ? dword_6D3150 : dword_6D3138) / 6.0f));
}

// A multiplayer game's latency, Low, High or Extra high, as 1.17's Network dialog reads and sets
// it: a command, which every player's game takes.
bool NetGame(void)
{
  return g_bSettingsGame && gwGameMode == 3 && gbMultiPlayerMode && !gPlayback;
}

SetValue ReadLatency(const Setting &)
{
  const int n = net_get_latency();
  return Value(static_cast<float>(n < 0 ? 0 : n > 2 ? 2 : n));
}

bool WriteLatency(const Setting &, const SetValue &v)
{
  if (NetGame())
    netmgr_set_latency(static_cast<int>(lroundf(v.f)));
  return false;
}

bool WriteKeyScroll(const Setting &, const SetValue &v)
{
  dword_6D3138 = dword_6D3150 = static_cast<int>(lroundf(v.f * 6.0f));
  return false;
}

// "Gamma", 60 to 140 (videodlg.cpp)
SetValue ReadGamma(const Setting &) { return Value(Clamp01((get_gamma() - 60) / 80.0f)); }

bool WriteGamma(const Setting &, const SetValue &v)
{
  set_gamma(static_cast<DWORD>(60 + lroundf(v.f * 80.0f)));
  return false;
}

SetValue ReadCycle(const Setting &) { return Value(gbColorCycle_g != 0 ? 1.0f : 0.0f); }

bool WriteCycle(const Setting &, const SetValue &v)
{
  gbColorCycle_g = On(v);
  return false;
}

// A volume's level while it is off, kept in Hyperion's section so turning it back on finds it.
float Muted(const char *pszName, float fDefault)
{
  double d = 0.0;
  return PortSettingNumber("hyperion", pszName, &d) && d > 0.0 && d <= 100.0 ? static_cast<float>(d / 100.0) : fDefault;
}

// "music" and "sfx", 0 to 100 and 0 while off; the level while off is under the row's key.
SetValue ReadVolume(const Setting &s, int n)
{
  SetValue v = Value(n > 0 ? Clamp01(n / 100.0f) : Muted(s.pszKey, s.fDefault));
  v.bOn = n > 0;
  return v;
}

int StoreVolume(const Setting &s, const SetValue &v)
{
  const int n = static_cast<int>(lroundf(v.f * 100.0f));
  PortSettingSetNumber("hyperion", s.pszKey, n);
  return v.bOn ? n : 0;
}

SetValue ReadMusic(const Setting &s) { return ReadVolume(s, gnMusicVolume); }

bool WriteMusic(const Setting &s, const SetValue &v)
{
  gnMusicVolume = StoreVolume(s, v);
  return false;
}

SetValue ReadSound(const Setting &s) { return ReadVolume(s, gnSfxVolume); }

bool WriteSound(const Setting &s, const SetValue &v)
{
  gnSfxVolume = StoreVolume(s, v);
  return false;
}

// The option bits (snd_dlg.cpp): "unitspeech", "unitnoise", "bldgnoise" and "trigtext".
SetValue ReadOptionBit(DWORD dwBit) { return Value((dword_6D3148 & dwBit) != 0 ? 1.0f : 0.0f); }

bool WriteOptionBit(DWORD dwBit, const SetValue &v)
{
  if (On(v))
    dword_6D3148 |= dwBit;
  else
    dword_6D3148 &= ~dwBit;
  return false;
}

SetValue ReadSpeech(const Setting &) { return ReadOptionBit(0x1); }
bool WriteSpeech(const Setting &, const SetValue &v) { return WriteOptionBit(0x1, v); }
SetValue ReadAcks(const Setting &) { return ReadOptionBit(0x2); }
bool WriteAcks(const Setting &, const SetValue &v) { return WriteOptionBit(0x2, v); }
SetValue ReadBuildingSounds(const Setting &) { return ReadOptionBit(0x4); }
bool WriteBuildingSounds(const Setting &, const SetValue &v) { return WriteOptionBit(0x4, v); }
SetValue ReadSubtitles(const Setting &) { return ReadOptionBit(0x400); }
bool WriteSubtitles(const Setting &, const SetValue &v) { return WriteOptionBit(0x400, v); }

// "UnitPortraits": 2 animated, 1 still, 0 off, the choices' order turned round.
SetValue ReadPortraits(const Setting &)
{
  const int n = get_playback_option();
  return Value(static_cast<float>(2 - (n < 0 ? 0 : n > 2 ? 2 : n)));
}

bool WritePortraits(const Setting &, const SetValue &v)
{
  set_playback_option(2 - static_cast<int>(lroundf(v.f)));
  return false;
}

// Hyperion's own. The display as saved; Accept shows a new one and saves it once it is kept
// (SettingsAccept), so the display's two rows write nothing here.
SetValue ReadDisplay(const Setting &)
{
  int nKind;
  PortDisplayPick pick;
  PortDisplaySaved(&nKind, &pick);
  return Value(static_cast<float>(nKind));
}

bool WriteDisplay(const Setting &, const SetValue &) { return false; }

// The view games are played at ("view", saved by PortViewChoose), changed at once in a game. The row's choices are 4:3,
// widescreen and the screen's shape; the setting's values are 0, 2 and 1, the screen's shape
// having been 1 when it was the only wide one.
SetValue ReadView(const Setting &)
{
  const int nShape = PortViewShape();
  return Value(nShape == PORT_VIEW_4_3 ? 0.0f : nShape == PORT_VIEW_16_9 ? 1.0f : 2.0f);
}

bool WriteView(const Setting &, const SetValue &v)
{
  const long n = lroundf(v.f);
  PortViewChoose(n == 0 ? PORT_VIEW_4_3 : n == 1 ? PORT_VIEW_16_9 : PORT_VIEW_FIT);
  return false;
}

SetValue ReadFrameRate(const Setting &) { return Value(static_cast<float>(PortFrameRate())); }

bool WriteFrameRate(const Setting &, const SetValue &v)
{
  PortSettingSetNumber("hyperion", "frameRate", lroundf(v.f));
  PortFrameRateSet(static_cast<int>(lroundf(v.f)));
  return false;
}

// "workerThreads", 0 for Auto (port_workers.cpp); the choices are Auto, Off, 2, 4, 8 and 16.
SetValue ReadWorkers(const Setting &)
{
  double d = 0.0;
  PortSettingNumber("hyperion", "workerThreads", &d);
  return Value(d < 1.0 ? 0.0f : d < 2.0 ? 1.0f : d < 4.0 ? 2.0f : d < 8.0 ? 3.0f : d < 16.0 ? 4.0f : 5.0f);
}

bool WriteWorkers(const Setting &, const SetValue &v)
{
  static const int kThreads[] = {0, 1, 2, 4, 8, 16};
  const long n = lroundf(v.f);
  PortSettingSetNumber("hyperion", "workerThreads", kThreads[n >= 0 && n <= 5 ? n : 0]);
  return false;
}

SetValue ReadLoopRest(const Setting &) { return Value(PortClockRestOn() ? 1.0f : 0.0f); }

bool WriteLoopRest(const Setting &, const SetValue &v)
{
  PortSettingSetNumber("hyperion", "loopRest", On(v) ? 1.0 : 0.0);
  PortClockRestSet(On(v));
  return false;
}

bool WriteBackground(const Setting &s, const SetValue &v)
{
  PortClockBackgroundSet(StoreFlag(s, v));
  return false;
}

// "renderer": vulkan, the default, or direct3d12, which PresentCreate (port_present.cpp) takes
// when Hyperion starts; HYPERION_RENDERER goes before it.
SetValue ReadRenderer(const Setting &)
{
  char sz[16];
  return Value(PortSettingString("hyperion", "renderer", sz, sizeof sz) && SDL_strcasecmp(sz, "direct3d12") == 0 ? 1.0f : 0.0f);
}

bool WriteRenderer(const Setting &, const SetValue &v)
{
  PortSettingSetString("hyperion", "renderer", lroundf(v.f) == 1 ? "direct3d12" : "vulkan");
  return true;
}

// "pathing": classic, the default, or hyperion, the pathfinder a new game starts with
// (port_pathing.h; a large game has Hyperion's either way); a custom game's Movement can choose the
// other for that game.
SetValue ReadPathing(const Setting &)
{
  char sz[16];
  return Value(PortSettingString("hyperion", "pathing", sz, sizeof sz) && SDL_strcasecmp(sz, "hyperion") == 0 ? 1.0f : 0.0f);
}

bool WritePathing(const Setting &, const SetValue &v)
{
  PortSettingSetString("hyperion", "pathing", On(v) ? "hyperion" : "classic");
  return false;
}

// A choice of 0 to 3 under the row's key: the renderer's filter for the 640 x 480 art
// (port_present.cpp), and the console's skin (port_console.cpp), which the next game takes.
SetValue ReadStep(const Setting &s)
{
  double d = s.fDefault;
  PortSettingNumber("hyperion", s.pszKey, &d);
  return Value(static_cast<float>(d < 0.0 ? 0.0 : d > 3.0 ? 3.0 : SDL_floor(d)));
}

int StoreStep(const Setting &s, const SetValue &v)
{
  const long n = lroundf(v.f);
  const int nStep = n < 0 ? 0 : n > 3 ? 3 : static_cast<int>(n);
  PortSettingSetNumber("hyperion", s.pszKey, nStep);
  return nStep;
}

bool WriteStep(const Setting &s, const SetValue &v)
{
  StoreStep(s, v);
  return false;
}

// The Language row's choices: the install's, then Remastered's languages, each in its own name.
char g_szLanguageWords[640];

SetValue ReadLanguage(const Setting &)
{
  // {0} the language's own name
  std::string words = PortTextF("As installed ({0})",
                                {PortLanguageNative(PortCascAvailable() ? PortCascTextLocale() : "enUS")});
  for (int i = 0; i < g_nPortLanguages; ++i)
    words += std::string("|") + PortLanguageNative(g_apszPortLanguages[i]);
  SDL_strlcpy(g_szLanguageWords, words.c_str(), sizeof g_szLanguageWords);
  char sz[16] = "";
  PortSettingString("hyperion", "language", sz, sizeof sz);
  for (int i = 0; i < g_nPortLanguages; ++i)
    if (SDL_strcasecmp(sz, g_apszPortLanguages[i]) == 0)
      return Value(static_cast<float>(i + 1));
  return Value(0.0f);
}

bool WriteLanguage(const Setting &, const SetValue &v)
{
  const long n = lroundf(v.f);
  PortSettingSetString("hyperion", "language", n >= 1 && n <= g_nPortLanguages ? g_apszPortLanguages[n - 1] : "install");
  return true;
}

bool WriteChatFilter(const Setting &s, const SetValue &v)
{
  PortChatFilterSet(StoreFlag(s, v));
  return false;
}

bool WriteCinematicSubtitles(const Setting &s, const SetValue &v)
{
  PortSubtitlesSet(StoreFlag(s, v));
  return false;
}

bool WriteVoices(const Setting &s, const SetValue &v)
{
  PortSoundVoicesSet(StoreStep(s, v) != 0);
  return false;
}

bool WriteArtFilter(const Setting &s, const SetValue &v)
{
  PortArtFilterSet(StoreStep(s, v));
  return false;
}

// "gameCores": Auto, Large cache or Any (PortCoresSet).
SetValue ReadGameCores(const Setting &)
{
  double d = 0.0;
  PortSettingNumber("hyperion", "gameCores", &d);
  return Value(d >= 0.0 && d <= 2.0 ? static_cast<float>(static_cast<int>(d)) : 0.0f);
}

bool WriteGameCores(const Setting &, const SetValue &v)
{
  const long n = lroundf(v.f);
  const int nChoice = n >= 0 && n <= 2 ? static_cast<int>(n) : 0;
  PortSettingSetNumber("hyperion", "gameCores", nChoice);
  PortCoresSet(nChoice);
  return false;
}

// The row's order, Auto, High, Medium and Low, as "menuQuality" keeps them.
const int kMenuQualities[] = {0, 1, 3, 2};

SetValue ReadMenuQuality(const Setting &)
{
  const int n = MenuQuality();
  return Value(n == 3 ? 2.0f : n == 2 ? 3.0f : static_cast<float>(n));
}

bool WriteMenuQuality(const Setting &, const SetValue &v)
{
  g_nMenuQuality = kMenuQualities[SDL_clamp(static_cast<int>(lroundf(v.f)), 0, 3)];
  PortSettingSetNumber("hyperion", "menuQuality", g_nMenuQuality);
  return false;
}

// Where the game's files come from (port_install.cpp): the kind settings.json keeps, else the
// one this start found. Either takes a restart, as the files are opened as Hyperion starts.
SetValue ReadGameFiles(const Setting &)
{
  const PortInstallKind kind = PortInstallChosen();
  if (kind != PORT_INSTALL_UNSET)
    return Value(kind == PORT_INSTALL_CLASSIC ? 1.0f : 0.0f);
  return Value(PortGameSource() == PORT_SOURCE_MPQ ? 1.0f : 0.0f);
}

bool WriteGameFiles(const Setting &, const SetValue &v)
{
  PortInstallChoose(lroundf(v.f) == 1 ? PORT_INSTALL_CLASSIC : PORT_INSTALL_BATTLENET, NULL);
  return true;
}

// The folders the dialog holds as text: "classic", "remastered" (opened at once, unless
// another install is in use) and "modsFolder".
bool WriteClassic(const Setting &, const SetValue &)
{
  PortSettingSetString("hyperion", "classic", g_classicPick.c_str());
  return true;
}

bool WriteRemastered(const Setting &, const SetValue &)
{
  PortSettingSetString("hyperion", "remastered", g_remasteredPick.c_str());
  return PortCascUse(g_remasteredPick.c_str()) == 2;
}

bool WriteModsFolder(const Setting &, const SetValue &)
{
  PortSettingSetString("hyperion", "modsFolder", g_modsPick.c_str());
  return false;
}

// "colourTheme", 0 to 5, Custom the last; Custom's colours are saved apart (ThemeCustomSave).
SetValue ReadTheme(const Setting &)
{
  double d = 0.0;
  PortSettingNumber("hyperion", "colourTheme", &d);
  return Value(d >= 0.0 && d <= 5.0 ? static_cast<float>(d) : 0.0f);
}

bool WriteTheme(const Setting &, const SetValue &v)
{
  PortSettingSetNumber("hyperion", "colourTheme", lroundf(v.f));
  return false;
}

// "colourBlind", 0 off, 1 red-green, 2 blue-yellow (port_teamcolor.cpp).
SetValue ReadColourBlind(const Setting &)
{
  double d = 0.0;
  PortSettingNumber("hyperion", "colourBlind", &d);
  return Value(d >= 1.0 && d <= 2.0 ? static_cast<float>(d) : 0.0f);
}

bool WriteColourBlind(const Setting &, const SetValue &v)
{
  PortSettingSetNumber("hyperion", "colourBlind", lroundf(v.f));
  PortTeamShownReread();
  return false;
}

// "dragScroll", on unless set off, and "dragScrollSpeed", 0 to 1.
SetValue ReadDragScroll(const Setting &s)
{
  double d = 1.0;
  PortSettingNumber("hyperion", "dragScroll", &d);
  SetValue v = Value(0.0f);
  v.bOn = d != 0.0;
  d = s.fDefault;
  PortSettingNumber("hyperion", "dragScrollSpeed", &d);
  v.f = Clamp01(static_cast<float>(d));
  return v;
}

bool WriteDragScroll(const Setting &, const SetValue &v)
{
  PortSettingSetNumber("hyperion", "dragScroll", v.bOn ? 1.0 : 0.0);
  PortSettingSetNumber("hyperion", "dragScrollSpeed", v.f);
  PortDragScrollSet(v.bOn, v.f);
  return false;
}

// "mouseSensitivity", off unless set on, and "mouseSensitivitySpeed", 0 to 1 (port_present.cpp).
SetValue ReadSensitivity(const Setting &s)
{
  double d = 0.0;
  PortSettingNumber("hyperion", "mouseSensitivity", &d);
  SetValue v = Value(0.0f);
  v.bOn = d != 0.0;
  d = s.fDefault;
  PortSettingNumber("hyperion", "mouseSensitivitySpeed", &d);
  v.f = Clamp01(static_cast<float>(d));
  return v;
}

bool WriteSensitivity(const Setting &, const SetValue &v)
{
  PortSettingSetNumber("hyperion", "mouseSensitivity", v.bOn ? 1.0 : 0.0);
  PortSettingSetNumber("hyperion", "mouseSensitivitySpeed", v.f);
  PortMouseSensitivitySet(v.bOn, v.f);
  return false;
}

const Setting kSettings[] = {
    {"game", PT_("Speed"), "Game speed", PT_("Game speed"), CTL_STEPS, PT_("Slowest|Slower|Slow|Normal|Fast|Faster|Fastest"), 6.0f, false, "Classic", "live", BIND_NONE,
     ReadSpeed, WriteSpeed, NULL, PT_("For single player. In a lobby the host sets it."), NULL},
    {"game", PT_("Playing online"), "Network latency", PT_("Network latency"), CTL_CHOICE, PT_("Low|High|Extra high"), 0.0f, false, "Classic", "live", BIND_LATENCY,
     ReadLatency, WriteLatency, NULL, PT_("Higher is steadier on a slow connection, but orders take longer. It changes for every player."), NULL},
    {"game", PT_("Playing online"), "Mature language filter", PT_("Hide swearing in chat"), CTL_TOGGLE, NULL, 1.0f, false, "SC:R", "live", BIND_REMASTERED_FILES,
     ReadFlag, WriteChatFilter, "chatFilter", PT_("Stars out the words on StarCraft: Remastered\xE2\x80\x99s English list."), NULL},
    {"game", PT_("Replays"), "Save a replay of every game", PT_("Keep a replay of every game"), CTL_TOGGLE, NULL, 1.0f, false, "Hyperion", "next game", BIND_NONE,
     ReadFlag, WriteFlag, "keepReplays", PT_("Off, only the last game\xE2\x80\x99s replay is kept."), NULL},
    {"game", PT_("When another window is in front"), "Run in the background", PT_("Keep the game running"), CTL_TOGGLE, NULL, 0.0f, false, "Hyperion", "live", BIND_NONE,
     ReadFlag, WriteBackground, "runInBackground", PT_("Off, a single-player game or a replay pauses until you come back."), NULL},
    {"game", PT_("When another window is in front"), "Sound in the background", PT_("Keep the sound on"), CTL_TOGGLE, NULL, 0.0f, false, "SC:R", "live", BIND_NONE,
     ReadFlag, WriteBackgroundSound, "backgroundSound", PT_("Off, the game goes quiet until you come back."), NULL},
    {"game", PT_("Shown at the top left"), "Game timer", PT_("Game timer"), CTL_TOGGLE, NULL, 1.0f, false, "SC:R", "live", BIND_NONE,
     ReadFlag, WriteOverlayFlag, "gameTimer", PT_("The time played, at the top left."), NULL},
    {"game", PT_("Shown at the top left"), "Actions per minute", PT_("Actions per minute"), CTL_TOGGLE, NULL, 0.0f, false, "SC:R", "live", BIND_NONE,
     ReadFlag, WriteOverlayFlag, "apm", PT_("How many orders you give a minute, under the timer."), NULL},
    {"game", PT_("Shown at the top left"), "Frame rate counter", PT_("Frame rate counter"), CTL_TOGGLE, NULL, 0.0f, false, "SC:R", "live", BIND_NONE,
     ReadFlag, WriteOverlayFlag, "fps", PT_("Frames drawn a second, under the timer."), NULL},
    {"features", PT_("In games by Hyperion\xE2\x80\x99s rules"), "Group attack with the right button", PT_("Group attack"), CTL_TOGGLE, NULL, 0.0f, false, "Hyperion", "live", BIND_NONE,
     ReadFlag, WriteGroupAttack, "groupAttack", PT_("Drag a box with the right button. Your units attack every enemy in it, each picking the target that suits it."), PT_("In a room, each player chooses. While on, your new single-player games use Hyperion\xE2\x80\x99s rules.")},
    {"features", PT_("In games by Hyperion\xE2\x80\x99s rules"), "Pathing", PT_("Hyperion\xE2\x80\x99s pathfinding"), CTL_TOGGLE, NULL, 0.0f, false, "Hyperion", "next game", BIND_NONE,
     ReadPathing, WritePathing, NULL, PT_("Crowds keep moving in every new game. Off, only games with more than 8 players or maps past 256 \xC3\x97 256 use it."), PT_("In a room, the host chooses. A custom game can use either. Campaign missions always use classic\xE2\x80\x99s.")},
    {"features", PT_("In any game"), "Middle-mouse drag scroll", PT_("Drag the map with the middle button"), CTL_SLIDER, PT_("Slow|Fast"), PORT_DRAG_SPEED_DEFAULT, true, "Hyperion", "live", BIND_NONE,
     ReadDragScroll, WriteDragScroll, NULL, PT_("Hold the button and move the mouse. The slider sets how far the map goes."), NULL},
    {"features", PT_("In any game"), "Smooth minimap drag", PT_("Smooth minimap drag"), CTL_TOGGLE, NULL, 0.0f, false, "Hyperion", "live", BIND_NONE,
     ReadFlag, WriteFlag, "minimapSmoothDrag", PT_("The view glides as you drag on the minimap. Off, it moves a tile at a time."), NULL},
    {"features", PT_("In any game"), "Allies blue, enemies red", PT_("Colours by side"), CTL_TOGGLE, NULL, 0.0f, false, "Hyperion", "live", BIND_NONE,
     ReadFlag, WriteAllyColours, "allyColours", PT_("You in blue, your allies in teal, everyone else in red. In games you play, on your screen only."), NULL},
    {"controls", PT_("Mouse"), "Mouse sensitivity", PT_("Mouse speed in a game"), CTL_SLIDER, PT_("Slow|Fast"), 0.5f, true, "SC:R", "live", BIND_NONE,
     ReadSensitivity, WriteSensitivity, NULL, PT_("Off, the mouse moves at your system\xE2\x80\x99s own speed."), NULL},
    {"controls", PT_("Mouse"), "Confine the mouse to the window", PT_("Keep the mouse in the window"), CTL_TOGGLE, NULL, 1.0f, false, "SC:R", "live", BIND_NONE,
     ReadFlag, WriteConfine, "confineMouse", PT_("Needed to scroll at the edge of a window. Ctrl+Alt lets the mouse out."), NULL},
    {"controls", PT_("Mouse"), "Hardware cursor", PT_("Smoother cursor"), CTL_TOGGLE, NULL, 0.0f, false, "SC:R", "live", BIND_NONE,
     ReadFlag, WriteHwCursor, "hardwareCursor", PT_("The cursor follows the mouse between the game\xE2\x80\x99s frames."), NULL},
    {"controls", PT_("Scrolling"), "Mouse scroll speed", PT_("Edge scrolling speed"), CTL_SLIDER, PT_("Slow|Fast"), 0.5f, false, "Classic", "live", BIND_MSCROLL,
     ReadMouseScroll, WriteMouseScroll, NULL, PT_("How fast the map moves when the mouse touches the edge."), NULL},
    {"controls", PT_("Scrolling"), "Keyboard scroll speed", PT_("Arrow key scrolling speed"), CTL_SLIDER, PT_("Slow|Fast"), 0.5f, false, "Classic", "live", BIND_KSCROLL,
     ReadKeyScroll, WriteKeyScroll, NULL, PT_("How fast the map moves while you hold an arrow key."), NULL},
    {"screen", PT_("Your screen"), "Display", PT_("Screen mode"), CTL_CHOICE, PT_("Window|Full screen|Borderless full screen"), 2.0f, false, "SC:R", "live", BIND_DISPLAY,
     ReadDisplay, WriteDisplay, NULL, PT_("You are asked to keep a new one. After 15 seconds it goes back."), NULL},
    {"screen", PT_("Your screen"), "Monitor and resolution", PT_("Monitor and resolution"), CTL_MENU, "Primary, 2560 \xC3\x97 1440", 0.0f, false, "SC:R", "live", BIND_RESOLUTION,
     NULL, WriteDisplay, NULL, PT_("What the screen mode above offers."), NULL},
    {"screen", PT_("Your screen"), "View shape", PT_("Shape of the game view"), CTL_CHOICE, PT_("4:3, as classic|16:9|Fit my screen"), 2.0f, false, "SC:R", "live", BIND_NONE,
     ReadView, WriteView, NULL, PT_("A wider view shows more of the map. Ctrl+F5 switches it in a game."), NULL},
    {"screen", PT_("Your screen"), "Gamma", PT_("Brightness"), CTL_SLIDER, PT_("Dark|Bright"), 0.5f, false, "Classic", "live", BIND_NONE,
     ReadGamma, WriteGamma, NULL, PT_("Classic calls it Gamma Correction."), NULL},
    {"screen", PT_("Frames"), "Frame rate", PT_("Frame rate limit"), CTL_MENU, PT_("As classic, about 80|60|Match my screen|144|240|No limit"), 2.0f, false, "Hyperion", "live", BIND_NONE,
     ReadFrameRate, WriteFrameRate, NULL, PT_("More frames make scrolling smoother."), NULL},
    {"screen", PT_("Frames"), "Vertical sync", PT_("Vertical sync"), CTL_TOGGLE, NULL, 1.0f, false, "SC:R", "live", BIND_NONE,
     ReadFlag, WriteVsync, "vsync", PT_("Stops the picture tearing."), NULL},
#if defined(_WIN32)
    {"screen", PT_("Frames"), "Renderer", PT_("Renderer"), CTL_MENU, PT_("Vulkan (recommended)|Direct3D 12"), 0.0f, false, "Hyperion", "restart", BIND_NONE,
     ReadRenderer, WriteRenderer, NULL, PT_("Change it only if the picture is wrong."), NULL},
#endif
    {"screen", PT_("How the game is drawn"), "Art", PT_("Art"), CTL_CHOICE, PT_("Classic|Remastered HD"), 0.0f, false, "SC:R", "live", BIND_ART,
     ReadFlag, WriteArt, "art", PT_("F5 switches it in a game. HD needs StarCraft from Battle.net."), NULL},
    {"screen", PT_("How the game is drawn"), "HD lighting", PT_("Light the HD art"), CTL_TOGGLE, NULL, 0.0f, false, "SC:R", "live", BIND_HD_LIGHTING,
     ReadFlag, WriteHdLighting, "hdLighting", PT_("Units and buildings are lit by the explosions and fire around them."), NULL},
    {"screen", PT_("How the game is drawn"), "Classic art filtering", PT_("Smoothing"), CTL_STEPS, PT_("Sharp|Soft|Softer|Smoothest"), 0.0f, false, "SC:R", "live", BIND_NONE,
     ReadStep, WriteArtFilter, "artFilter", PT_("Sharp keeps every pixel square."), NULL},
    {"screen", PT_("How the game is drawn"), "Colour cycling", PT_("Moving water and lava"), CTL_TOGGLE, NULL, 1.0f, false, "Classic", "live", BIND_NONE,
     ReadCycle, WriteCycle, NULL, PT_("Off, they stand still."), NULL},
    {"screen", PT_("How the game is drawn"), "Player colours", PT_("Colours used"), CTL_CHOICE, PT_("Classic\xE2\x80\x99s 256|All colours"), 1.0f, false, "Hyperion", "live", BIND_LAST_FIRST,
     ReadFlag, WriteFullColour, "fullColour", PT_("All colours draws each player\xE2\x80\x99s exact colour. Classic\xE2\x80\x99s 256 takes the nearest one."), NULL},
    {"sound", PT_("Volume"), "Master volume", PT_("Master volume"), CTL_SLIDER, PT_("Off|Full"), 1.0f, false, "Hyperion", "live", BIND_NONE,
     ReadLevel, WriteMasterVolume, "masterVolume", PT_("Everything Hyperion plays."), NULL},
    {"sound", PT_("Volume"), "Music", PT_("Music"), CTL_SLIDER, PT_("Off|Full"), 0.25f, true, "Classic", "live", BIND_NONE,
     ReadMusic, WriteMusic, "musicLevel", PT_("The game\xE2\x80\x99s music."), NULL},
    {"sound", PT_("Volume"), "Sound", PT_("Sound effects"), CTL_SLIDER, PT_("Off|Full"), 0.5f, true, "Classic", "live", BIND_NONE,
     ReadSound, WriteSound, "soundLevel", PT_("The game\xE2\x80\x99s sounds and voices."), NULL},
    {"sound", PT_("Volume"), "Sounds at once", PT_("Sounds played together"), CTL_MENU, PT_("8|16|32|64|128"), 0.0f, false, "Hyperion", "live", BIND_NONE,
     ReadSoundsAtOnce, WriteSoundsAtOnce, NULL, PT_("8 is classic\xE2\x80\x99s. More makes a big battle sound full."), NULL},
    {"sound", PT_("Units and buildings"), "Unit speech", PT_("Unit speech"), CTL_TOGGLE, NULL, 1.0f, false, "Classic", "live", BIND_NONE,
     ReadSpeech, WriteSpeech, NULL, PT_("What units say."), NULL},
    {"sound", PT_("Units and buildings"), "Unit acknowledgements", PT_("Replies to orders"), CTL_TOGGLE, NULL, 1.0f, false, "Classic", "live", BIND_NONE,
     ReadAcks, WriteAcks, NULL, PT_("What units answer when you give an order."), NULL},
    {"sound", PT_("Units and buildings"), "Building sounds", PT_("Building sounds"), CTL_TOGGLE, NULL, 1.0f, false, "Classic", "live", BIND_NONE,
     ReadBuildingSounds, WriteBuildingSounds, NULL, PT_("What a building plays when you select it."), NULL},
    {"sound", PT_("Units and buildings"), "Unit voices", PT_("Recordings"), CTL_CHOICE, PT_("Classic|Remastered"), 0.0f, false, "SC:R", "next game", BIND_REMASTERED_PAID,
     ReadStep, WriteVoices, "unitVoices", PT_("Remastered recorded the game\xE2\x80\x99s sounds again at a higher quality."), NULL},
    {"sound", PT_("Subtitles"), "Subtitles", PT_("Mission subtitles"), CTL_TOGGLE, NULL, 0.0f, false, "Classic", "live", BIND_NONE,
     ReadSubtitles, WriteSubtitles, NULL, PT_("Briefings and messages, as text."), NULL},
    {"sound", PT_("Subtitles"), "Cinematic subtitles", PT_("Cinematic subtitles"), CTL_TOGGLE, NULL, 1.0f, false, "SC:R", "live", BIND_REMASTERED_FILES,
     ReadFlag, WriteCinematicSubtitles, "cinematicSubtitles", PT_("In English, from StarCraft: Remastered\xE2\x80\x99s files."), NULL},
    {"sound", PT_("Subtitles"), "Unit subtitles", PT_("Unit voice subtitles"), CTL_TOGGLE, NULL, 0.0f, false, "Hyperion", "live", BIND_NONE,
     ReadFlag, WriteFlag, "unitSubtitles", PT_("Only where a mod gives the words."), NULL},
    {"access", PT_("Seeing"), "Colour-blind player colours", PT_("Colour-blind colours"), CTL_CHOICE, PT_("Off|Red-green|Blue-yellow"), 0.0f, false, "Hyperion", "live", BIND_NONE,
     ReadColourBlind, WriteColourBlind, NULL, PT_("Each player takes a colour that stays apart from the others."), NULL},
    {"access", PT_("Moving"), "Reduce motion", PT_("Reduce motion"), CTL_TOGGLE, NULL, 0.0f, false, "Hyperion", "live", BIND_NONE,
     ReadFlag, WriteFlag, "reduceMotion", PT_("Light in place of movement, and nothing blinks fast."), NULL},
    {"menus", PT_("Language"), "Language", PT_("Language"), CTL_MENU, g_szLanguageWords, 0.0f, false, "SC:R", "restart", BIND_LANGUAGE,
     ReadLanguage, WriteLanguage, NULL, PT_("For the menus and the game\xE2\x80\x99s text."), NULL},
    {"menus", PT_("Menus"), "Colour theme", PT_("Menu colours"), CTL_THEME, NULL, 0.0f, false, "Hyperion", "live", BIND_THEME,
     ReadTheme, WriteTheme, NULL, PT_("Blue and gold is Hyperion\xE2\x80\x99s own."), NULL},
    {"menus", PT_("Menus"), "Menu background quality", PT_("Planet behind the menus"), CTL_CHOICE, PT_("Auto|High|Medium|Low"), 0.0f, false, "Hyperion", "live", BIND_NONE,
     ReadMenuQuality, WriteMenuQuality, NULL, PT_("Lower uses less power. Auto chooses for you."), NULL},
    {"menus", PT_("Menus"), "Hyperion\xE2\x80\x99s menus", PT_("Hyperion\xE2\x80\x99s menus"), CTL_TOGGLE, NULL, 1.0f, false, "Hyperion", "restart", BIND_NONE,
     ReadFlag, WriteFlag, "menus", PT_("Off, you get classic\xE2\x80\x99s menus."), NULL},
    {"menus", PT_("Other programs"), "Show in Discord", PT_("Show what I play in Discord"), CTL_TOGGLE, NULL, 1.0f, false, "Hyperion", "live", BIND_NONE,
     ReadFlag, WriteFlag, "discord", PT_("Your friends see the mode, the map and your mod."), NULL},
    {"system", PT_("The game\xE2\x80\x99s files"), "Game files", PT_("Read the game from"), CTL_CHOICE, PT_("Battle.net\xE2\x80\x99s StarCraft|A classic StarCraft"), 0.0f, false, "Hyperion", "restart", BIND_GAME_FILES,
     ReadGameFiles, WriteGameFiles, NULL, PT_("The game looks the same with either."), NULL},
    {"system", PT_("The game\xE2\x80\x99s files"), "StarCraft from Battle.net", PT_("Battle.net\xE2\x80\x99s StarCraft folder"), CTL_PATH, "Not found", 0.0f, false, "Hyperion", "live", BIND_REMASTERED,
     NULL, WriteRemastered, NULL, PT_("Also gives the cinematic subtitles."), NULL},
    {"system", PT_("The game\xE2\x80\x99s files"), "Classic StarCraft folder", PT_("Classic StarCraft folder"), CTL_PATH, PT_("Hyperion.exe\xE2\x80\x99s folder"), 0.0f, false, "Hyperion", "restart", BIND_CLASSIC,
     NULL, WriteClassic, NULL, PT_("The one with StarDat.mpq and BrooDat.mpq."), NULL},
    {"system", PT_("Your files"), "Player data folder", PT_("Your data folder"), CTL_PATH, PT_("Hyperion.exe\xE2\x80\x99s folder"), 0.0f, false, "Hyperion", "live", BIND_DATA_FOLDER,
     NULL, NULL, NULL, PT_("Profiles, replays and saved games. Set with --data when Hyperion starts."), NULL},
    {"system", PT_("Your files"), "Settings file", PT_("Settings file"), CTL_PATH, "<data folder>\\settings.json", 0.0f, false, "Hyperion", "live", BIND_SETTINGS_FILE,
     NULL, NULL, NULL, PT_("In your data folder."), NULL},
    {"system", PT_("Mods"), "Mods folder", PT_("Mods folder"), CTL_PATH, "<data folder>\\mods", 0.0f, false, "Hyperion", "restart", BIND_MODS_FOLDER,
     NULL, WriteModsFolder, NULL, PT_("Each mod is a folder in it."), NULL},
    {"system", PT_("Mods"), "Check a mod\xE2\x80\x99s fingerprint", PT_("Only open matching replays"), CTL_TOGGLE, NULL, 1.0f, false, "Hyperion", "live", BIND_NONE,
     ReadFlag, WriteFlag, "checkModFingerprint", PT_("Off, a replay or save opens with another version of its mod, and may go wrong."), NULL},
    {"system", PT_("Processor"), "Processor threads", PT_("Processor threads"), CTL_MENU, PT_("Auto|Off|2|4|8|16"), 0.0f, false, "Hyperion", "restart", BIND_NONE,
     ReadWorkers, WriteWorkers, NULL, PT_("Auto suits most computers."), NULL},
    {"system", PT_("Processor"), "Game\xE2\x80\x99s cores", PT_("Processor cores"), CTL_CHOICE, PT_("Auto|Large cache|Any"), 0.0f, false, "Hyperion", "live", BIND_NONE,
     ReadGameCores, WriteGameCores, NULL, PT_("Matters only on processors such as the Ryzen X3D."), NULL},
    {"system", PT_("Processor"), "Rest between frames", PT_("Save power"), CTL_TOGGLE, NULL, 1.0f, false, "Hyperion", "live", BIND_NONE,
     ReadLoopRest, WriteLoopRest, NULL, PT_("Off, a processor core is always busy, as in classic. Frames come the same."), NULL},
    {"hud", PT_("What it looks like"), "Console skin", PT_("Look"), CTL_CHOICE, PT_("Match my race|Terran|Protoss|Zerg"), 0.0f, false, "SC:R", "next game", BIND_NONE,
     ReadStep, WriteStep, "consoleSkin", PT_("Which race\xE2\x80\x99s panels you see."), NULL},
    {"hud", PT_("What it looks like"), "Console layout", PT_("On a wide screen"), CTL_CHOICE, PT_("Keep to the middle|Reach the edges"), 1.0f, false, "SC:R", "live", BIND_CONSOLE_LAYOUT,
     ReadFlag, WriteConsoleLayout, "consoleLayout", PT_("Where the HD console\xE2\x80\x99s three parts stand."), NULL},
    {"hud", PT_("What it shows"), "Unit portraits", PT_("Unit portrait"), CTL_CHOICE, PT_("Animated|Still|Off"), 0.0f, false, "Classic", "live", BIND_NONE,
     ReadPortraits, WritePortraits, NULL, PT_("The face of the unit you select."), NULL},
};

const int kSettingCount = static_cast<int>(sizeof kSettings / sizeof kSettings[0]);

bool g_bSettings;                   // the dialog is open

int g_nTab;                         // kTabs

SetValue g_set[kSettingCount];      // what the dialog shows

SetValue g_setOpened[kSettingCount];  // as it was when the dialog opened

int g_nDrag = -1;                   // the slider being dragged

int g_nDropOpen = -1;               // the pulldown that is open

int g_nConfirm;                     // what Confirm asks, CONFIRM_*

int g_nRestartRow = -1;             // which setting needs it

ThemeCustom g_custom;               // Custom's colours as the dialog shows them

ThemeCustom g_customOpened;         // and as they were when it opened

PortDisplayPick g_resPick;          // "Monitor and resolution" as the dialog shows it

PortDisplayPick g_resOpened;        // and as it was when the dialog opened

int g_nKeepKind;                    // the display shown before Accept, for Revert (confirm 3)

PortDisplayPick g_keepPick;

int g_nNewKind;                     // the display Accept shows, saved on Keep

PortDisplayPick g_newPick;

Uint64 g_nKeepUntil;                // when it goes back by itself

int g_nDropFirst;                   // the open pulldown's first row shown

Bind g_browseBind = BIND_NONE;      // the row whose Browse asked for a folder

// the folder dialog's answer, which SDL may give on another thread
std::mutex g_pickLock;

std::string g_picked;

bool g_bPicked;

void FolderBrowse(Bind bind);
void BrowsePicked(void);

// ---------------------------------------------------------------------------
// A row's value, as the dialog and the live channel read and write it.

// The value a slider steps through, or 0 for one that does not step.
int StepsOf(const Setting &s)
{
  if (s.control == CTL_STEPS)
    return static_cast<int>(Words(s.pszWords).size());
  if (s.bind == BIND_MSCROLL || s.bind == BIND_KSCROLL)
    return 7;
  return 0;
}

// Remastered's files can be used: the install is open, or the dialog holds a new one.
bool ArtAvailable(void)
{
  return PortCascAvailable() != 0 || (!g_remasteredPick.empty() && g_remasteredPick != g_remasteredOpened);
}

// A setting of Remastered's paid content: HD art, its lighting, Remastered's recordings
// (PortRemasteredOwned, port_casc.cpp), held for now (the PRD's decision of 2026-10-21).
bool PaidSetting(const Setting &s)
{
  return s.bind == BIND_ART || s.bind == BIND_HD_LIGHTING || s.bind == BIND_REMASTERED_PAID;
}

// A row that acts only with Remastered's paid content: the settings of it, the key that switches
// the art, and the HD console's layout.
bool PaidOnly(const Setting &s)
{
  return PaidSetting(s) || s.bind == BIND_CONSOLE_LAYOUT;
}

// Left out of the dialog: a row that does nothing for the player today. The live channel still
// lists it.
bool Hidden(const Setting &s)
{
#if defined(__ANDROID__)
  // what a device has one of, and what waits for a version of its own
  if (s.bind == BIND_DISPLAY || s.bind == BIND_RESOLUTION || s.control == CTL_PATH || strcmp(s.pszName, "Game files") == 0 ||
      strcmp(s.pszName, "Show in Discord") == 0 || (s.bind == BIND_REMASTERED_FILES && !ArtAvailable()))
    return true;
#endif
  return PaidOnly(s) && !PortRemasteredOwned();
}

// Over a game, the rows it cannot take until it ends: what waits for a restart, the display, the
// install, and the speed where 1.17's Speed dialog greys it, in a
// multiplayer game and a replay. The main menu's Settings changes them.
bool Locked(const Setting &s)
{
  if (!g_bSettingsGame)
    return false;
  return strcmp(s.pszApplies, "restart") == 0 || s.bind == BIND_DISPLAY || s.bind == BIND_RESOLUTION ||
         s.bind == BIND_REMASTERED ||
         (s.pfnWrite == WriteSpeed && (gbMultiPlayerMode || gPlayback));
}

// Settings the player can change today.
bool Editable(const Setting &s)
{
  if (s.pfnWrite == NULL || Locked(s))
    return false;
  if (PaidSetting(s))
    return ArtAvailable() && PortRemasteredOwned();
  if (s.bind == BIND_LATENCY)
    return NetGame();
  return s.bind == BIND_REMASTERED_FILES ? ArtAvailable() : true;
}

// Held: Remastered's paid content while it is not used, shown at its default whatever the
// settings file keeps.
bool Held(const Setting &s)
{
  return PaidSetting(s) && !PortRemasteredOwned();
}

// What a setting waits on, for the live channel; NULL when nothing.
const char *NeedsOf(const Setting &s)
{
  if (s.bind == BIND_LATENCY && !NetGame())
    return PortText("a multiplayer game");
  if ((PaidSetting(s) || s.bind == BIND_REMASTERED_FILES) && !ArtAvailable())
    return PortText("StarCraft from Battle.net");
  if (Held(s))
    return PortText("StarCraft: Remastered\xE2\x80\x99s paid content, which this version of Hyperion does not use");
  return NULL;
}

// Why a row cannot be changed now, in the dialog's words; NULL when it can.
const char *WhyNot(const Setting &s)
{
  if (s.bind == BIND_LATENCY && !NetGame())
    return PortText("Set in a multiplayer game.");
  if (Locked(s))
    return s.pfnWrite == WriteSpeed ? PortText("This game keeps its own speed.") : PortText("Only from the main menu.");
  if (s.bind == BIND_REMASTERED_FILES && !ArtAvailable())
    return PortText("Needs StarCraft from Battle.net. Choose its folder in Files and system.");
  return NULL;
}

SetValue ReadSetting(const Setting &s)
{
  if (s.pfnRead != NULL && !Held(s))
    return s.pfnRead(s);
  SetValue v = Value(s.fDefault);
  if (Held(s) && s.control == CTL_TOGGLE)
    v.f = 0.0f;
  return v;
}

// True when what it changes waits for a restart.
bool WriteSetting(const Setting &s, const SetValue &v)
{
  return s.pfnWrite != NULL && s.pfnWrite(s, v);
}

bool SamePick(const PortDisplayPick &a, const PortDisplayPick &b)
{
  return a.nMonitor == b.nMonitor && a.nWidth == b.nWidth && a.nHeight == b.nHeight;
}

bool SameValue(const Setting &s, const SetValue &a, const SetValue &b)
{
  if (s.bind == BIND_RESOLUTION)
    return SamePick(g_resPick, g_resOpened);
  if (s.bind == BIND_CLASSIC)
    return g_classicPick == g_classicOpened;
  if (s.bind == BIND_REMASTERED)
    return g_remasteredPick == g_remasteredOpened;
  if (s.bind == BIND_MODS_FOLDER)
    return g_modsPick == g_modsOpened;
  return fabsf(a.f - b.f) < 0.001f && (!s.bToggle || a.bOn == b.bOn);
}

int RowOf(Bind bind)
{
  for (int i = 0; i < kSettingCount; ++i)
    if (kSettings[i].bind == bind)
      return i;
  return -1;
}

// The classic StarCraft folder to show: the one settings.json keeps, else the game's folder when
// its MPQs are read, without its separator, as Browse gives a folder.
std::string ClassicInUse(void)
{
  char szFolder[MAX_PATH] = "";
  if (!PortSettingString("hyperion", "classic", szFolder, sizeof szFolder) || szFolder[0] == 0) {
    // the start's HYPERION_GAME, as Windows has it (SDL's copy of the environment predates it)
    if (PortGameSource() == PORT_SOURCE_REMASTERED ||
        GetEnvironmentVariableA("HYPERION_GAME", szFolder, sizeof szFolder) == 0 || !PortInstallClassicCheck(szFolder))
      return "";
  }
  size_t n = SDL_strlen(szFolder);
  while (n > 3 && (szFolder[n - 1] == '\\' || szFolder[n - 1] == '/'))
    szFolder[--n] = 0;
  return szFolder;
}

void SettingsTabGo(const char *pszTab)
{
  for (int t = 0; t < kTabCount; ++t)
    if (strcmp(kTabs[t].pszId, pszTab) == 0)
      g_nTab = t;
}

void SettingsOpen(bool bInGame, const char *pszTab)
{
  g_bSettingsGame = bInGame;
  g_bAcceptAsked = false;
  for (int t = 0; pszTab != NULL && t < kTabCount; ++t)
    if (strcmp(kTabs[t].pszId, pszTab) == 0)
      g_nTab = t;
  for (int i = 0; i < kSettingCount; ++i)
    g_set[i] = g_setOpened[i] = ReadSetting(kSettings[i]);
  g_custom = g_customOpened = ThemeCustomSaved();
  ThemePickerReset();
  int nKind;
  PortDisplaySaved(&nKind, &g_resPick);
  g_resOpened = g_resPick;
  g_classicPick = g_classicOpened = ClassicInUse();
  g_classicNote.clear();
  g_remasteredPick = g_remasteredOpened = PortCascFolder();
  g_remasteredNote.clear();
  g_modsPick = g_modsOpened = PortModsFolder();
  g_bSettings = true;
  g_bMenuOpen = false;
  g_nDrag = g_nDropOpen = -1;
  g_nConfirm = CONFIRM_NONE;
  HudTabOpen();
  ControlsTabOpen();
}

void SettingsCancel(void)
{
  LowTabCancel();
  SettingsClose();
}

void SettingsClose(void)
{
  g_bSettings = false;
  g_bSettingsGame = g_bAcceptAsked = false;
  ThemeApply();
  g_nDrag = g_nDropOpen = -1;
}

// Accept: what changed goes to 1.17, applied as its dialogs apply it, and is saved by 1.17's
// own savers, all in one write of the settings file.
void SettingsAccept(void)
{
  g_nRestartRow = -1;
  PortSettingsHold();
  bool bAny = false;
  bool bDisplay = false;
  for (int i = 0; i < kSettingCount; ++i) {
    const Setting &s = kSettings[i];
    if (!Editable(s) || SameValue(s, g_set[i], g_setOpened[i]))
      continue;
    if (s.bind == BIND_DISPLAY || s.bind == BIND_RESOLUTION) {
      bDisplay = true;
      continue;
    }
    const bool bRestart = WriteSetting(s, g_set[i]);
    bAny = true;
    if ((bRestart || strcmp(s.pszApplies, "restart") == 0) && g_nRestartRow < 0)
      g_nRestartRow = i;
  }
  if (g_custom.accent != g_customOpened.accent || g_custom.accent2 != g_customOpened.accent2 ||
      g_custom.panel != g_customOpened.panel || g_custom.bLight != g_customOpened.bLight)
    ThemeCustomSave(g_custom);
  HudTabAccept();
  ControlsTabAccept();
  if (bAny) {
    snd_set_options(&gOptions);
    ini_file_close(0);
    exit_video_opts(0);
  }
  PortSettingsRelease();
  SettingsClose();
  if (g_nRestartRow >= 0)
    g_nConfirm = CONFIRM_RESTART;
  // the display is shown at once and kept only when the player says so, as SC2 asks; a
  // background window keeps its own, so there it is only saved
  if (bDisplay) {
    g_nNewKind = static_cast<int>(lroundf(g_set[RowOf(BIND_DISPLAY)].f));
    g_newPick = g_resPick;
    PortDisplayNow(&g_nKeepKind, &g_keepPick);
    if (PortDisplayShow(g_nNewKind, &g_newPick)) {
      g_nConfirm = CONFIRM_DISPLAY;
      g_nKeepUntil = SDL_GetTicks() + 15000;
    } else {
      PortDisplaySave(g_nNewKind, &g_newPick);
    }
  }
}

// Accept, at once, or over a game once the frame is drawn.
void SettingsAcceptAsk(void)
{
  if (g_bSettingsGame)
    g_bAcceptAsked = true;
  else
    SettingsAccept();
}

void SettingsRestoreTab(void)
{
  if (strcmp(kTabs[g_nTab].pszId, "hud") == 0)
    HudTabRestore();
  if (strcmp(kTabs[g_nTab].pszId, "controls") == 0)
    ControlsTabRestore();
  for (int i = 0; i < kSettingCount; ++i)
    if (strcmp(kSettings[i].pszTab, kTabs[g_nTab].pszId) == 0 && !Locked(kSettings[i])) {
      g_set[i].f = kSettings[i].fDefault;
      g_set[i].bOn = true;
      if (kSettings[i].bind == BIND_THEME)
        g_custom = kThemeCustomStart;
      // the primary display at the desktop's size
      PortDisplayPick picks[1];
      if (kSettings[i].bind == BIND_RESOLUTION && PortDisplayChoices(PORT_DISPLAY_BORDERLESS, picks, 1) == 1)
        g_resPick = picks[0];
    }
}

// Changed since the dialog opened.
bool Changed(int i)
{
  const Setting &s = kSettings[i];
  if (s.bind == BIND_THEME && (g_custom.accent != g_customOpened.accent || g_custom.accent2 != g_customOpened.accent2 ||
                               g_custom.panel != g_customOpened.panel || g_custom.bLight != g_customOpened.bLight))
    return true;
  return Editable(s) && !SameValue(s, g_set[i], g_setOpened[i]);
}

// ---------------------------------------------------------------------------
// The dialog's pieces, some of them the HUD tab's too (port_front_internal.h).

// What the foot of the well says: the row under the pointer, set as the rows are laid out.
std::string g_helpLabel, g_helpLine;

// The width a row has, in pixels: its box's, less the padding.
float g_fSetRow;

const float kSetBoxPad = 18;  // units

bool SettingsBig(void)
{
  return UiZoomNow() > 1.001f;
}

float SettingsSize(float fSmall, float fBig)
{
  return SettingsBig() ? fBig : fSmall;
}

void SettingsHelp(const char *pszLabel, const char *pszLine)
{
  g_helpLabel = pszLabel != NULL ? pszLabel : "";
  g_helpLine = pszLine != NULL ? pszLine : "";
}

float SettingsRowWidth(void)
{
  return g_fSetRow;
}

void SettingsRowWidthSet(float fBox)
{
  g_fSetRow = fBox - 2 * Sc(kSetBoxPad);
}

// Pieces side by side, a new line where the next would pass the row's width.
void SettingsWrap::Next(float fWidth)
{
  if (bLine && fAt + fGap + fWidth > g_fSetRow) {
    Close();
    bLine = false;
  }
  if (!bLine) {
    Decl line;
    line.d.layout.childAlignment.y = CLAY_ALIGN_Y_CENTER;
    line.d.layout.childGap = static_cast<uint16_t>(lroundf(fGap));
    Open(line);
    bLine = true;
    fAt = fWidth;
  } else {
    fAt += fGap + fWidth;
  }
}

void SettingsWrap::End(void)
{
  if (bLine)
    Close();
  bLine = false;
}

float SettingsTextWidth(const char *psz, UiFace face, float fSize)
{
  return UiTextWidth(face, roundf(UiPx(Fs(fSize))), 0.0f, psz);
}

// A box of rows under its heading; bRule marks it in gold as Hyperion's rules'.
void SettingsBoxOpen(const char *pszId, int nIndex, const char *pszTitle, bool bRule)
{
  Decl b;
  b.d.id = Id(pszId, nIndex);
  b.d.layout.layoutDirection = CLAY_TOP_TO_BOTTOM;
  b.d.layout.sizing.width = Grow();
  b.d.layout.padding = Pad(Fs(kSetBoxPad), Fs(kSetBoxPad), Fs(14), Fs(SettingsSize(18, 14)));
  b.d.layout.childGap = Gap(Fs(SettingsSize(15, 10)));
  b.d.backgroundColor = Col(kScWell);
  b.d.border = Border(kScWellRim, Fs(2), Fs(2), Fs(2), Fs(2));
  Open(b);
  if (bRule) {
    Decl rule = Floating(NULL, 0, 0, 0, 64, CLAY_ATTACH_POINT_LEFT_TOP, CLAY_ATTACH_POINT_LEFT_TOP);
    const Clay_ElementData e = Clay_GetElementData(b.d.id);
    rule.d.layout.sizing.width = Fixed(Sc(5));
    rule.d.layout.sizing.height = Fixed(e.found ? e.boundingBox.height : 0.0f);
    rule.d.backgroundColor = Col(kGold);
    rule.d.floating.clipTo = CLAY_CLIP_TO_ATTACHED_PARENT;
    Open(rule);
    Close();
  }
  if (pszTitle[0] != 0)
    Text(pszTitle, UI_FACE_WIDE, Fs(SettingsSize(17, 23)), 0.0f, kScInkHi);
}

// The chosen one of several, filled with the light its rim has.
ScLook LitLook(void)
{
  ScLook k = kScTabOn;
  k.bot = UiColor{k.bot.r * 0.2f + k.lip.r * 0.8f, k.bot.g * 0.2f + k.lip.g * 0.8f, k.bot.b * 0.2f + k.lip.b * 0.8f, 1.0f};
  return k;
}

int SettingsList(const char *pszId, const std::vector<std::string> &words, int nAt, float fWidth)
{
  int nClicked = -1;
  PadStart(Id(pszId, nAt));
  for (int k = 0; k < static_cast<int>(words.size()); ++k) {
    Decl b;
    b.d.id = Id(pszId, k);
    const bool bOn = k == nAt, bHot = Over(b.d.id);
    if (Clicked(b.d.id))
      nClicked = k;
    b.d.layout.sizing.width = Fixed(fWidth);
    b.d.layout.sizing.height = Fixed(Sc(60));
    b.d.layout.padding = Pad(Fs(17), Fs(12), 0, 0);
    b.d.layout.childAlignment.y = CLAY_ALIGN_Y_CENTER;
    b.d.custom.customData = Custom(DrawScRaised, bOn ? LitLook() : bHot ? kScTabHi : kScTab);
    Open(b);
    Text(Keep(Elide(words[k], UI_FACE_BOLD, Fs(23), fWidth - UiPx(Fs(32)))), UI_FACE_BOLD, Fs(23), 0.0f,
         bOn || bHot ? kScInkHi : kScInkButton);
    Close();
  }
  return nClicked;
}

// Choices as buttons side by side the row's width, a new line where the next would pass it.
int ChoiceButtons(const char *pszId, int nRow, const std::vector<std::string> &words, int nAt, bool bLive, bool bDim,
                  bool bBack, float fWidth)
{
  int nClicked = -1;
  const int n = static_cast<int>(words.size());
  const float fGap = floorf(Sc(6));
  const auto At = [&](int j) { return bBack ? n - 1 - j : j; };
  std::vector<float> w;
  for (int j = 0; j < n; ++j)
    w.push_back(SDL_min(fWidth, SettingsTextWidth(words[At(j)].c_str(), UI_FACE_BOLD, 23) + UiPx(Fs(30))));
  Decl lines;
  lines.d.layout.layoutDirection = CLAY_TOP_TO_BOTTOM;
  lines.d.layout.childGap = static_cast<uint16_t>(fGap);
  Open(lines);
  for (int j = 0; j < n;) {
    int nEnd = j;
    float fSum = 0.0f;
    while (nEnd < n && (nEnd == j || fSum + fGap + w[nEnd] <= fWidth)) {
      fSum += (nEnd > j ? fGap : 0.0f) + w[nEnd];
      ++nEnd;
    }
    const float fMore = SDL_max(0.0f, floorf((fWidth - fSum) / (nEnd - j)));
    Decl line;
    line.d.layout.childGap = static_cast<uint16_t>(fGap);
    Open(line);
    for (; j < nEnd; ++j) {
      const int k = At(j);
      Decl b;
      b.d.id = Id(pszId, nRow * 32 + k);
      const bool bOn = k == nAt, bHot = bLive && Over(b.d.id);
      if (bLive && Clicked(b.d.id))
        nClicked = k;
      b.d.layout.sizing.width = Fixed(w[j] + fMore);
      b.d.layout.sizing.height = Fixed(Sc(60));
      b.d.layout.childAlignment.x = CLAY_ALIGN_X_CENTER;
      b.d.layout.childAlignment.y = CLAY_ALIGN_Y_CENTER;
      b.d.custom.customData = Custom(DrawScRaised, bDim && !bOn ? kScOff : bOn ? LitLook() : bHot ? kScTabHi : kScTab);
      Open(b);
      Text(Keep(Elide(words[k], UI_FACE_BOLD, Fs(23), w[j] + fMore - UiPx(Fs(12)))), UI_FACE_BOLD, Fs(23), 0.0f,
           bDim ? kScInkOff : bOn || bHot ? kScInkHi : kScInkButton);
      Close();
    }
    Close();
  }
  Close();
  return nClicked;
}

// Round choices, their lines broken at the row's width; the one clicked, or -1. bBack shows the
// last first.
int SettingsRadios(const char *pszId, int nRow, const std::vector<std::string> &words, int nAt, bool bLive, bool bDim,
                   bool bBack, float fWidth)
{
  if (SettingsBig())
    return ChoiceButtons(pszId, nRow, words, nAt, bLive, bDim, bBack, fWidth > 0.0f ? fWidth : g_fSetRow);
  int nClicked = -1;
  const int n = static_cast<int>(words.size());
  Decl lines;
  lines.d.layout.layoutDirection = CLAY_TOP_TO_BOTTOM;
  lines.d.layout.childGap = Gap(Fs(6));
  Open(lines);
  SettingsWrap wrap = {UiPx(Fs(24))};
  for (int j = 0; j < n; ++j) {
    const int k = bBack ? n - 1 - j : j;
    const char *psz = words[k].c_str();
    wrap.Next(Sc(28) + UiPx(Fs(10)) + SettingsTextWidth(psz, UI_FACE_BOLD, 18));
    const Clay_ElementId id = Id(pszId, nRow * 32 + k);
    const bool bOn = k == nAt;
    const bool bHot = bLive && Over(id);
    if (bLive && Clicked(id))
      nClicked = k;
    Decl r;
    r.d.id = id;
    r.d.layout.childGap = Gap(Fs(10));
    r.d.layout.childAlignment.y = CLAY_ALIGN_Y_CENTER;
    Open(r);
    Decl dot;
    dot.d.layout.sizing.width = Fixed(Sc(28));
    dot.d.layout.sizing.height = Fixed(Sc(28));
    dot.d.custom.customData =
        Custom(DrawScCheck, kScButton, 0.0f, (bOn ? 1 : 0) | (bHot ? 2 : 0) | 4 | (bDim ? 8 : 0));
    Open(dot);
    Close();
    Text(Keep(psz), UI_FACE_BOLD, Fs(18), 0.0f, bDim ? kScInkOff : bOn || bHot ? kScInkHi : kScInkButton);
    Close();
  }
  wrap.End();
  Close();
  return nClicked;
}

// A check box and its label, what follows it left to the caller; true when clicked.
bool SettingsCheck(const char *pszId, int nIndex, const char *pszLabel, bool bOn, bool bLive, bool bDim)
{
  const Clay_ElementId id = Id(pszId, nIndex);
  const bool bHot = bLive && Over(id);
  const bool bClicked = bLive && Clicked(id);
  if (bLive)
    PadSee(id, bOn ? PortText("Turn off") : PortText("Turn on"));
  Decl line;
  line.d.id = id;
  line.d.layout.childGap = Gap(Fs(SettingsSize(10, 14)));
  line.d.layout.childAlignment.y = CLAY_ALIGN_Y_CENTER;
  if (SettingsBig()) {
    line.d.layout.sizing.width = Grow();
    line.d.layout.sizing.height.size.minMax.min = Sc(56);
    line.d.layout.padding = Pad(Fs(6), 0, 0, 0);
  }
  Open(line);
  Decl box;
  box.d.layout.sizing.width = Fixed(Sc(SettingsSize(29, 35)));
  box.d.layout.sizing.height = Fixed(Sc(SettingsSize(28, 34)));
  box.d.custom.customData = Custom(DrawScCheck, kScButton, 0.0f, (bOn ? 1 : 0) | (bHot ? 2 : 0) | (bDim ? 8 : 0));
  Open(box);
  Close();
  Text(pszLabel, UI_FACE_BOLD, Fs(SettingsSize(18, 23)), 0.0f, bDim ? kScInkOff : bHot ? kScInkHi : kScInkLabel, -1,
       SettingsBig() ? 1.1f : 0.0f);
  Close();
  return bClicked;
}

// Why a row cannot be changed, or what to know of it, under it in gold.
void SettingsWhy(const char *psz)
{
  if (psz != NULL)
    Text(psz, UI_FACE_TEXT, Fs(SettingsSize(16, 20)), 0.0f, kGold, -1, 1.2f);
}

// A row's label as drawn. The Language row adds the English word in another language, so a player
// who picked a language they cannot read still finds the way back.
const char *RowLabel(int i)
{
  std::string label = PortText(kSettings[i].pszLabel);
  if (kSettings[i].bind == BIND_LANGUAGE && label != kSettings[i].pszLabel)
    label += std::string(" \xC2\xB7 ") + kSettings[i].pszLabel;
  return Keep(label);
}

// When a row's change waits past Accept, beside its label.
void RowTag(const Setting &s)
{
  const char *psz = strcmp(s.pszApplies, "next game") == 0 ? PortText("From the next game")
                    : strcmp(s.pszApplies, "restart") == 0 ? PortText("After a restart")
                                                           : NULL;
  if (psz == NULL)
    return;
  Decl t;
  t.d.layout.padding = Pad(Fs(8), Fs(8), Fs(2), Fs(3));
  t.d.border = Border(kScWellRim, Fs(1), Fs(1), Fs(1), Fs(1));
  Open(t);
  Text(psz, UI_FACE_TEXT, Fs(SettingsSize(14, 19)), 0.0f, kScInkMenu);
  Close();
}

// The slider where a thumb takes it: the same, taller.
void DrawBigSlider(float x, float y, float w, float h, void *pCtx)
{
  const ScDraw &d = *static_cast<const ScDraw *>(pCtx);
  const bool bHot = (d.n & 1) != 0, bOff = (d.n & 2) != 0;
  const float ty = y + h / 2 - Sc(5), cx = x + Sc(9) + d.f * (w - Sc(18));
  UiFill(x, ty, w, Sc(10), kScTrack);
  if (!bOff)
    UiFill(x, ty, cx - x, Sc(10), kScSliderFill);
  UiRing(x, ty, w, Sc(10), bOff ? kScInkOff : kScDdRim, 0.0f, Sc(1.5f));
  UiGradient(cx - Sc(12), y + h / 2 - Sc(20), Sc(24), Sc(40), bOff ? kScInkOff : bHot ? kScKnobHi : kScKnob, bOff ? kScInkOff : kScTabOn.lip,
             false, Sc(4));
  UiRing(cx - Sc(12), y + h / 2 - Sc(20), Sc(24), Sc(40), bOff ? kScInkOff : bHot ? kScKnobRimHi : kScKnobRim, Sc(4), Sc(2));
}

// A slider, its ends' names beside it, or for steps the one it stands at.
void Slider(int i, bool bLive, bool bDim)
{
  const Setting &s = kSettings[i];
  const int nSteps = StepsOf(s);
  SetValue &v = g_set[i];
  const Clay_ElementId id = Id("setslider", i);
  if (bLive && g_bPressed && Over(id))
    g_nDrag = i;
  if (const int nTurn = bLive ? PadTurn(id) : 0) {
    if (s.control == CTL_STEPS)
      v.f = SDL_clamp(v.f + nTurn, 0.0f, static_cast<float>(nSteps - 1));
    else
      v.f = Clamp01(v.f + nTurn * (nSteps > 1 ? 1.0f / (nSteps - 1) : 0.05f));
  }
  if (g_nDrag == i && bLive) {
    const Clay_ElementData e = Clay_GetElementData(id);
    if (e.found && e.boundingBox.width > Sc(18)) {
      float f = Clamp01((g_mouseX - e.boundingBox.x - Sc(9)) / (e.boundingBox.width - Sc(18)));
      if (nSteps > 1)
        f = roundf(f * (nSteps - 1)) / (nSteps - 1);
      v.f = s.control == CTL_STEPS ? f * (nSteps - 1) : f;
    }
  }
  const float fAt = s.control == CTL_STEPS && nSteps > 1 ? v.f / (nSteps - 1) : v.f;
  const std::vector<std::string> words = Words(PortText(s.pszWords));
  Decl row;
  row.d.layout.sizing.width = Grow();
  row.d.layout.childGap = Gap(Fs(14));
  row.d.layout.childAlignment.y = CLAY_ALIGN_Y_CENTER;
  Open(row);
  if (s.control != CTL_STEPS && words.size() >= 2)
    Text(Keep(words.front()), UI_FACE_TEXT, Fs(SettingsSize(16, 20)), 0.0f, bDim || !bLive ? kScInkOff : kScInkMenu);
  Decl sl;
  sl.d.id = id;
  sl.d.layout.sizing.width = Grow();
  sl.d.layout.sizing.height = Fixed(Sc(SettingsSize(32, 56)));
  sl.d.custom.customData =
      Custom(SettingsBig() ? DrawBigSlider : DrawScSlider, kScButton, fAt, (bLive && (Over(id) || g_nDrag == i) ? 1 : 0) | (bDim || !bLive ? 2 : 0));
  Open(sl);
  Close();
  if (s.control != CTL_STEPS && words.size() >= 2)
    Text(Keep(words.back()), UI_FACE_TEXT, Fs(SettingsSize(16, 20)), 0.0f, bDim || !bLive ? kScInkOff : kScInkMenu);
  if (s.control == CTL_STEPS) {
    // as wide as its widest word, so the slider keeps its length
    float fWord = 0.0f;
    for (const std::string &w : words)
      fWord = SDL_max(fWord, SettingsTextWidth(w.c_str(), UI_FACE_BOLD, SettingsSize(18, 23)));
    const int n = static_cast<int>(lroundf(v.f));
    Decl word;
    word.d.layout.sizing.width = Fixed(fWord + Sc(2));
    Open(word);
    Text(n >= 0 && n < static_cast<int>(words.size()) ? Keep(words[n]) : "", UI_FACE_BOLD, Fs(SettingsSize(18, 23)), 0.0f,
         bDim ? kScInkOff : kScInkHi);
    Close();
  }
  Close();
}

// "Monitor and resolution": what the Display chosen above it offers, the pick the dialog
// holds found among them (or the closest in area on its monitor, which it then holds).
int ResolutionWords(std::vector<std::string> *pWords, std::vector<PortDisplayPick> *pPicks)
{
  static PortDisplayPick s_picks[256];
  const int nDisplay = RowOf(BIND_DISPLAY);
  const int nKind = nDisplay >= 0 ? static_cast<int>(lroundf(g_set[nDisplay].f)) : PORT_DISPLAY_BORDERLESS;
  const int n = PortDisplayChoices(nKind, s_picks, 256);
  int nAt = -1;
  for (int k = 0; k < n; ++k) {
    const PortDisplayPick &p = s_picks[k];
    char sz[160];
    SDL_snprintf(sz, sizeof sz, "%s, %d \xC3\x97 %d", p.bPrimary ? PortText("Primary") : p.szMonitor, p.nWidth, p.nHeight);
    pWords->push_back(sz);
    pPicks->push_back(p);
    if (nAt < 0 && SamePick(p, g_resPick))
      nAt = k;
  }
  // else the size on the same monitor closest in area
  double dBest = 0.0;
  const double dArea = static_cast<double>(g_resPick.nWidth) * g_resPick.nHeight;
  for (int k = 0; k < n && !(nAt >= 0 && SamePick(s_picks[nAt], g_resPick)); ++k) {
    if (s_picks[k].nMonitor != g_resPick.nMonitor)
      continue;
    const double d = fabs(static_cast<double>(s_picks[k].nWidth) * s_picks[k].nHeight - dArea);
    if (nAt < 0 || d < dBest) {
      nAt = k;
      dBest = d;
    }
  }
  if (nAt < 0 && n > 0)
    nAt = 0;
  if (nAt >= 0)
    g_resPick = s_picks[nAt];
  return nAt;
}

void Choices(int i, bool bLive, bool bDim)
{
  const Setting &s = kSettings[i];
  std::vector<std::string> words;
  std::vector<PortDisplayPick> picks;
  int nAt;
  if (s.bind == BIND_RESOLUTION) {
    nAt = ResolutionWords(&words, &picks);
  } else {
    words = Words(PortText(s.pszWords));
    nAt = static_cast<int>(lroundf(g_set[i].f));
  }
  if (s.control == CTL_CHOICE) {
    const int n = SettingsRadios("setradio", i, words, nAt, bLive, bDim, s.bind == BIND_LAST_FIRST);
    if (n >= 0)
      g_set[i].f = static_cast<float>(n);
    return;
  }
  // the pulldown, its menu under it while open
  const Clay_ElementId id = Id("setdrop", i);
  const bool bOpen = g_nDropOpen == i;
  const bool bHot = bLive && (Over(id) || bOpen);
  const bool bBig = SettingsBig();
  const int kShown = bBig ? 7 : 12;  // rows the menu shows; the wheel scrolls the rest
  const float fRow = bBig ? 55.9f : 28.0f;
  const int nWords = static_cast<int>(words.size());
  if (bLive && Clicked(id)) {
    g_nDropOpen = bOpen ? -1 : i;
    g_nDropFirst = SDL_max(0, SDL_min(nAt - kShown / 2, nWords - kShown));
  }
  if (bLive)
    PadSee(id, PortText("Open"));
  Decl dd;
  dd.d.id = id;
  dd.d.layout.sizing.width = Grow();
  dd.d.layout.sizing.height = Fixed(Sc(SettingsSize(44, 62)));
  dd.d.layout.padding = Pad(Fs(16), Fs(50), 0, 0);
  dd.d.layout.childAlignment.y = CLAY_ALIGN_Y_CENTER;
  dd.d.custom.customData = Custom(DrawScRaised, bDim ? kScOff : bHot ? kScDropHi : kScDrop, 0.0f, bOpen ? 2 : 1);
  Open(dd);
  Text(Keep(nAt >= 0 && nAt < static_cast<int>(words.size()) ? words[nAt] : std::string()), bBig ? UI_FACE_BOLD : UI_FACE_WIDE,
       Fs(bBig ? 23 : 16), 0.0f, bDim ? kScInkOff : bHot ? kScInkHi : kScInkButton);
  if (bOpen) {
    Decl list;
    list.d.id = Id("setdroplist");
    list.d.layout.layoutDirection = CLAY_TOP_TO_BOTTOM;
    list.d.layout.sizing.width = Fixed(g_fSetRow);
    list.d.layout.padding = Pad(Fs(10), Fs(10), Fs(10), Fs(10));
    list.d.layout.childGap = Gap(0.9f);
    list.d.floating.attachTo = CLAY_ATTACH_TO_PARENT;
    // under the face, or over it when the list (its height as last laid out) would pass the
    // screen's foot and there is more room above
    const Clay_ElementData face = Clay_GetElementData(id), was = Clay_GetElementData(list.d.id);
    const float fBelow = face.found ? UiHeight() - (face.boundingBox.y + face.boundingBox.height) : 0.0f;
    const bool bUp = face.found && was.found && was.boundingBox.height + Sc(4) > fBelow && face.boundingBox.y > fBelow;
    list.d.floating.attachPoints.element = bUp ? CLAY_ATTACH_POINT_LEFT_BOTTOM : CLAY_ATTACH_POINT_LEFT_TOP;
    list.d.floating.attachPoints.parent = bUp ? CLAY_ATTACH_POINT_LEFT_TOP : CLAY_ATTACH_POINT_LEFT_BOTTOM;
    list.d.floating.offset.y = bUp ? -Sc(4) : Sc(4);
    list.d.floating.zIndex = 80;
    const ScLook menu = {kScMenuFill, kScMenuFill, kScMenuRim, kScMenuFill, kScBlack, 6};
    list.d.custom.customData = Custom(DrawScBox, menu);
    Open(list);
    const PadList layer;
    if (nWords > kShown) {
      g_nDropFirst = SDL_max(0, SDL_min(g_nDropFirst + WheelRows(list.d.id), nWords - kShown));
      g_nWheel = 0;
    }
    const int nFirst = nWords > kShown ? g_nDropFirst : 0;
    const int nLast = SDL_min(nWords, nFirst + kShown);
    if (nWords > kShown) {
      // a bar down the right edge: where the rows shown are among them all
      Decl bar;
      bar.d.layout.sizing.width = Fixed(Sc(4));
      bar.d.layout.sizing.height = Fixed(Sc(fRow) * kShown * kShown / nWords);
      bar.d.backgroundColor = Col(UiRgb(0x00739e));
      bar.d.cornerRadius.topLeft = Sc(2);
      bar.d.floating.attachTo = CLAY_ATTACH_TO_PARENT;
      bar.d.floating.attachPoints.element = CLAY_ATTACH_POINT_RIGHT_TOP;
      bar.d.floating.attachPoints.parent = CLAY_ATTACH_POINT_RIGHT_TOP;
      bar.d.floating.offset.x = -Sc(3);
      bar.d.floating.offset.y = Sc(10) + Sc(fRow) * kShown * nFirst / nWords;
      bar.d.floating.zIndex = 81;
      bar.d.floating.pointerCaptureMode = CLAY_POINTER_CAPTURE_MODE_PASSTHROUGH;
      Open(bar);
      Close();
    }
    for (int k = nFirst; k < nLast; ++k) {
      const Clay_ElementId oid = Id("setdropopt", k);
      const bool bOptHot = Over(oid);
      const bool bSel = k == nAt;
      if (bSel)
        PadStart(oid);
      if (Clicked(oid)) {
        if (s.bind == BIND_RESOLUTION)
          g_resPick = picks[k];
        else
          g_set[i].f = static_cast<float>(k);
        g_nDropOpen = -1;
      }
      Decl o;
      o.d.id = oid;
      o.d.layout.sizing.width = Grow();
      o.d.layout.sizing.height = Fixed(Sc(fRow - 1));
      o.d.layout.padding = Pad(Fs(SettingsSize(8, 14)), Fs(8), 0, 0);
      o.d.layout.childAlignment.y = CLAY_ALIGN_Y_CENTER;
      o.d.clip.horizontal = true;
      o.d.cornerRadius.topLeft = Sc(3);
      o.d.backgroundColor = Col(bSel ? kScMenuSel : bOptHot ? UiColor{11 / 255.0f, 22 / 255.0f, 51 / 255.0f, 0.69f} : kNone);
      Open(o);
      Text(Keep(words[k]), bBig ? UI_FACE_BOLD : UI_FACE_WIDE, Fs(bBig ? 23 : 16), 0.0f, bSel || bOptHot ? kScInkHi : kScInkMenu);
      Close();
    }
    Close();
  }
  Close();
}

// A path too long for its field loses its start, which says least.
std::string ElideFront(const char *psz, float fMax)
{
  const float fSize = roundf(UiPx(Fs(16)));
  if (fMax <= 0.0f || UiTextWidth(UI_FACE_WIDE, fSize, 0.0f, psz) <= fMax)
    return psz;
  const char *p = psz;
  while (*p) {
    ++p;
    while ((*p & 0xC0) == 0x80)
      ++p;
    const std::string s = std::string("\xE2\x80\xA6") + p;
    if (UiTextWidth(UI_FACE_WIDE, fSize, 0.0f, s.c_str()) <= fMax)
      return s;
  }
  return std::string();
}

// A field: a key box or the path field. A path's is as wide as it was laid out last frame.
void Field(const char *psz, bool bGrow, bool bDim, int nId = -1)
{
  Decl f;
  std::string text(psz);
  if (nId >= 0) {
    f.d.id = Id("setfield", nId);
    const Clay_ElementData e = Clay_GetElementData(f.d.id);
    if (e.found && bGrow)
      text = ElideFront(psz, e.boundingBox.width - UiPx(Fs(28)));
  }
  f.d.layout.sizing.width = bGrow ? Grow() : Fit();
  if (!bGrow) {
    f.d.layout.sizing.width.size.minMax.min = Sc(140);
    f.d.layout.childAlignment.x = CLAY_ALIGN_X_CENTER;
  }
  f.d.layout.sizing.height = Fixed(Sc(bGrow ? 42 : 38));
  f.d.layout.padding = Pad(Fs(14), Fs(14), 0, 0);
  f.d.layout.childAlignment.y = CLAY_ALIGN_Y_CENTER;
  f.d.clip.horizontal = bGrow;
  const ScLook look = {UiRgb(0x010305), UiRgb(0x09223c), kScDdRim, kScBlack, kScBlack, 5};
  f.d.custom.customData = Custom(DrawScBox, look);
  Open(f);
  Text(Keep(text), UI_FACE_WIDE, Fs(16), 0.0f, bDim ? kScInkOff : kScInkHi);
  Close();
}

// The path a row shows.
const char *PathOf(const Setting &s)
{
  const char *psz = s.pszWords != NULL ? PortText(s.pszWords) : NULL;
  if (s.bind == BIND_DATA_FOLDER)
    psz = PortDataFolder();
  else if (s.bind == BIND_SETTINGS_FILE)
    psz = PortSettingsPath();
  else if (s.bind == BIND_CLASSIC && !g_classicPick.empty())
    psz = g_classicPick.c_str();
  else if (s.bind == BIND_REMASTERED && !g_remasteredPick.empty())
    psz = g_remasteredPick.c_str();
  else if (s.bind == BIND_MODS_FOLDER)
    psz = g_modsPick.c_str();
  return psz != NULL ? psz : "";
}

// What the foot of the well says of a row.
void RowHelp(int i)
{
  const Setting &s = kSettings[i];
  SettingsHelp(RowLabel(i), s.pszLine != NULL ? PortText(s.pszLine) : "");
}

void Row(int i)
{
  const Setting &s = kSettings[i];
  const bool bLive = Editable(s);
  const char *pszWhy = WhyNot(s);
  const bool bDim = pszWhy != NULL;
  SetValue &v = g_set[i];
  Decl g;
  g.d.id = Id("setrow", i);
  g.d.layout.layoutDirection = CLAY_TOP_TO_BOTTOM;
  g.d.layout.sizing.width = Grow();
  g.d.layout.childGap = Gap(Fs(7));
  if (Over(g.d.id) || g_nDropOpen == i || g_nDrag == i)
    RowHelp(i);
  Open(g);
  // the label, with its check box when it has one, and its tag
  const bool bCheck = s.control == CTL_TOGGLE || s.bToggle;
  Decl line;
  line.d.layout.sizing.width = Grow();
  line.d.layout.childGap = Gap(Fs(12));
  line.d.layout.childAlignment.y = CLAY_ALIGN_Y_CENTER;
  Open(line);
  if (bCheck) {
    const bool bOn = s.control == CTL_TOGGLE ? v.f > 0.5f : v.bOn;
    if (SettingsCheck("setcheck", i, RowLabel(i), bOn, bLive, bDim)) {
      if (s.control == CTL_TOGGLE)
        v.f = bOn ? 0.0f : 1.0f;
      else
        v.bOn = !bOn;
    }
  } else {
    Text(RowLabel(i), UI_FACE_BOLD, Fs(SettingsSize(18, 23)), 0.0f, bDim ? kScInkOff : kScInkLabel);
  }
  RowTag(s);
  Close();
  switch (s.control) {
    case CTL_TOGGLE:
      break;
    case CTL_SLIDER:
      Slider(i, bLive && (!s.bToggle || v.bOn), bDim || (s.bToggle && !v.bOn));
      break;
    case CTL_STEPS:
      Slider(i, bLive, bDim);
      break;
    case CTL_CHOICE:
    case CTL_MENU:
      Choices(i, bLive, bDim);
      break;
    case CTL_PATH: {
      const bool bFixed = s.pfnWrite == NULL;
      Decl row;
      row.d.layout.sizing.width = Grow();
      row.d.layout.childGap = Gap(Fs(10));
      row.d.layout.childAlignment.y = CLAY_ALIGN_Y_CENTER;
      Open(row);
      Field(PathOf(s), true, bDim, i);
      if (!bFixed) {
        Decl b;
        b.d.id = Id("setbrowse", i);
        b.d.layout.sizing.width = Fixed(SettingsTextWidth(PortText("Browse"), UI_FACE_TEXT, 16) + UiPx(Fs(48)));
        b.d.layout.sizing.height = Fixed(Sc(42));
        if (ScMini(b, PortText("Browse"), 0, bLive))
          FolderBrowse(s.bind);
      }
      Close();
      if (s.bind == BIND_CLASSIC && !g_classicNote.empty())
        SettingsWhy(Keep(g_classicNote));
      if (s.bind == BIND_REMASTERED && !g_remasteredNote.empty())
        SettingsWhy(Keep(g_remasteredNote));
      break;
    }
    case CTL_THEME: {
      int n = static_cast<int>(lroundf(v.f));
      ThemeGroup(&n, &g_custom, bLive);
      v.f = static_cast<float>(n);
      break;
    }
  }
  SettingsWhy(pszWhy);
  Close();
}

// ---------------------------------------------------------------------------
// Gameplay features: a row's words at the left, its switch at the right.

void DrawSwitch(float x, float y, float w, float h, void *pCtx)
{
  const ScDraw &d = *static_cast<const ScDraw *>(pCtx);
  const bool bOn = (d.n & 1) != 0, bHot = (d.n & 2) != 0, bDim = (d.n & 4) != 0;
  UiFill(x, y, w, h, kScMenuFill, Sc(4));
  const float fHalf = w / 2;
  if (bOn)
    UiFill(x + fHalf, y, fHalf, h, bDim ? kScWellRim : kScKnob, Sc(4));
  else
    UiFill(x, y, fHalf, h, kScWellRim, Sc(4));
  UiRing(x, y, w, h, bDim ? kScInkOff : bHot ? kScCheckRimHi : kScCheckRim, Sc(4), Sc(2));
}

// Off and On side by side; true when it is to turn over.
bool Switch(int i, bool bOn, bool bLive, bool bDim)
{
  Decl w;
  w.d.id = Id("setswitch", i);
  const bool bHot = bLive && Over(w.d.id);
  const bool bClicked = bLive && Clicked(w.d.id);
  if (bLive)
    PadSee(w.d.id, bOn ? PortText("Turn off") : PortText("Turn on"));
  // as wide as the language's words need, the same on every row
  const float fWord = fmaxf(SettingsTextWidth(PortText("Off"), UI_FACE_BOLD, SettingsSize(17, 23)), SettingsTextWidth(PortText("On"), UI_FACE_BOLD, SettingsSize(17, 23)));
  w.d.layout.sizing.width = Fixed(fmaxf(Sc(SettingsSize(132, 220)), 2.0f * (fWord + UiPx(Fs(24)))));
  w.d.layout.sizing.height = Fixed(Sc(SettingsSize(44, 60)));
  w.d.custom.customData = Custom(DrawSwitch, kScButton, 0.0f, (bOn ? 1 : 0) | (bHot ? 2 : 0) | (bDim ? 4 : 0));
  Open(w);
  for (int k = 0; k < 2; ++k) {
    Decl half;
    half.d.layout.sizing.width = Grow();
    half.d.layout.sizing.height = Grow();
    half.d.layout.childAlignment.x = CLAY_ALIGN_X_CENTER;
    half.d.layout.childAlignment.y = CLAY_ALIGN_Y_CENTER;
    Open(half);
    const char *psz = k == 1 ? PortText("On") : PortText("Off");
    Text(psz, UI_FACE_BOLD, Fs(SettingsSize(17, 23)), 0.0f, bDim ? kScInkOff : (k == 1) == bOn ? kScInkHi : kScInkMenu);
    Close();
  }
  Close();
  return bClicked;
}

void Feature(int i)
{
  const Setting &s = kSettings[i];
  const bool bLive = Editable(s);
  const char *pszWhy = WhyNot(s);
  const bool bDim = pszWhy != NULL;
  SetValue &v = g_set[i];
  const bool bOn = s.bToggle ? v.bOn : v.f > 0.5f;
  Decl row;
  row.d.layout.sizing.width = Grow();
  row.d.layout.childGap = Gap(Fs(24));
  row.d.layout.childAlignment.y = CLAY_ALIGN_Y_CENTER;
  Open(row);
  Decl words;
  words.d.layout.layoutDirection = CLAY_TOP_TO_BOTTOM;
  words.d.layout.sizing.width = Grow();
  words.d.layout.childGap = Gap(Fs(4));
  Open(words);
  Decl line;
  line.d.layout.childGap = Gap(Fs(12));
  line.d.layout.childAlignment.y = CLAY_ALIGN_Y_CENTER;
  Open(line);
  Text(RowLabel(i), UI_FACE_BOLD, Fs(SettingsSize(19, 23)), 0.0f, bDim ? kScInkOff : kScInkLabel);
  RowTag(s);
  Close();
  Text(PortText(s.pszLine), UI_FACE_TEXT, Fs(SettingsSize(17, 20)), 0.0f, kScInkMini, -1, 1.25f);
  if (s.pszNote != NULL)
    Text(PortText(s.pszNote), UI_FACE_TEXT, Fs(SettingsSize(17, 20)), 0.0f, kScInkMini, -1, 1.25f);
  SettingsWhy(pszWhy);
  if (s.control == CTL_SLIDER) {
    Decl slider;
    slider.d.layout.sizing.width = Fixed(Sc(440));
    slider.d.layout.padding = Pad(0, 0, Fs(4), 0);
    Open(slider);
    Slider(i, bLive && bOn, bDim || !bOn);
    Close();
  }
  Close();
  if (Switch(i, bOn, bLive, bDim)) {
    if (s.bToggle)
      v.bOn = !bOn;
    else
      v.f = bOn ? 0.0f : 1.0f;
  }
  Close();
}

void Confirm(void)
{
  if (g_nConfirm == CONFIRM_RESTORE) {
    const std::string title = PortTextF("Restore the {0} settings?", {PortText(kTabs[g_nTab].pszLabel)});
    const char *const kButtons[] = {PortText("Continue"), PortText("Cancel")};
    const int n = ScDialog(Keep(title), PortText("Every setting on this tab goes back to its default. The other tabs keep theirs."),
                           kButtons, "C ", 2);
    if (n == 0)
      SettingsRestoreTab();
    if (n >= 0 || Key(VK_ESCAPE))
      g_nConfirm = CONFIRM_NONE;
  } else if (g_nConfirm == CONFIRM_DISPLAY) {
    const Uint64 nNow = SDL_GetTicks();
    const int nLeft = nNow >= g_nKeepUntil ? 0 : static_cast<int>((g_nKeepUntil - nNow + 999) / 1000);
    const std::string body = PortTextNF("Hyperion goes back to the display it had in {0} second.",
                                        "Hyperion goes back to the display it had in {0} seconds.", nLeft,
                                        {std::to_string(nLeft)});
    const char *const kButtons[] = {PortText("Keep"), PortText("Revert")};
    const int n = ScDialog(PortText("Keep this display?"), Keep(body), kButtons, "KR", 2);
    const bool bBack = n == 1 || (n < 0 && (nLeft == 0 || Key(VK_ESCAPE)));
    if (n == 0)
      PortDisplaySave(g_nNewKind, &g_newPick);
    else if (bBack)
      PortDisplayShow(g_nKeepKind, &g_keepPick);
    if (n == 0 || bBack)
      g_nConfirm = g_nRestartRow >= 0 ? CONFIRM_RESTART : CONFIRM_NONE;
  } else if (g_nConfirm == CONFIRM_MOD_CHANNEL) {
    const char *const kButtons[] = {PortText("Allow"), PortText("Don't allow")};
    const int n = ScDialog(PortText("Open the live channel?"), Keep(ModsChannelText()), kButtons, "AD", 2);
    if (n >= 0 || Key(VK_ESCAPE))
      ModsChannelAnswered(n == 0);
  } else if (g_nConfirm == CONFIRM_EXIT) {
    static bool s_bAsked;  // the Back that asked is still down as this is first drawn
    const char *const kButtons[] = {PortText("Exit"), PortText("Cancel")};
    const int n = ScDialog(PortText("Exit Hyperion?"), PortText("Your profile and saved games are kept."), kButtons, "X ", 2);
    const bool bBack = s_bAsked && Key(VK_ESCAPE);
    s_bAsked = true;
    if (n == 0)
      Choose("exit");
    if (n >= 0 || bBack) {
      g_nConfirm = CONFIRM_NONE;
      s_bAsked = false;
    }
  } else if (g_nConfirm == CONFIRM_RESTART || g_nConfirm == CONFIRM_MOD_RESTART) {
    std::string body = g_nConfirm == CONFIRM_MOD_RESTART
                           ? ModsRestartText()
                           : PortTextF("The setting \xE2\x80\x9C{0}\xE2\x80\x9D changes when Hyperion next starts.",
                                       {PortText(kSettings[g_nRestartRow].pszLabel)});
    // over a game there is no restarting now, only the word
    const char *const kButtons[] = {PortText("Restart now"), PortText("Later")};
    const char *const kGameButtons[] = {PortText("OK")};
    if (gwGameMode == 3) {
      if (ScDialog(PortText("Restart Hyperion"), Keep(body), kGameButtons, "O", 1) >= 0 || Key(VK_ESCAPE) || Key(VK_RETURN))
        g_nConfirm = CONFIRM_NONE;
      return;
    }
    const int n = ScDialog(PortText("Restart Hyperion"), Keep(body), kButtons, "RL", 2);
    // Restart now: a new copy started, which waits for this one to end, and this one quits as
    // the menu's Exit does; for a mod, without the --mod this copy may have started with
    if (n == 0 && PortInstanceRestart(g_nConfirm == CONFIRM_MOD_RESTART ? "--mod" : NULL))
      g_nChoice = 2;
    if (n >= 0 || Key(VK_ESCAPE) || Key(VK_RETURN))
      g_nConfirm = CONFIRM_NONE;
  }
}

// ---------------------------------------------------------------------------
// The dialog, laid out.

// How tall a row stands, in units, for sharing a tab's boxes between its two columns.
float RowHeight(int i)
{
  const Setting &s = kSettings[i];
  float f = WhyNot(s) != NULL ? 26.0f : 0.0f;
  if (SettingsBig()) {
    const int nWords = static_cast<int>(Words(PortText(s.pszWords)).size());
    return f + (s.control == CTL_TOGGLE ? 60 : s.control == CTL_THEME ? (lroundf(g_set[i].f) == 5 ? 830 : 270)
                : s.control == CTL_CHOICE && nWords > 3 ? 158 : 95);
  }
  switch (s.control) {
    case CTL_TOGGLE: return f + 28;
    case CTL_SLIDER:
    case CTL_STEPS: return f + 64;
    case CTL_THEME: return f + (lroundf(g_set[i].f) == 5 ? 730 : 180);
    case CTL_CHOICE: {
      float fWords = 0.0f;
      for (const std::string &w : Words(PortText(s.pszWords)))
        fWords += Sc(62) + SettingsTextWidth(w.c_str(), UI_FACE_BOLD, 18);
      return f + 29 + 34 * SDL_max(1.0f, ceilf((fWords - Sc(24)) / SDL_max(1.0f, g_fSetRow)));
    }
    default: return f + 73;
  }
}

struct Group {
  const char *pszName;
  std::vector<int> rows;
  float fHeight;
};

// The open tab's groups, in the table's order.
std::vector<Group> TabGroups(void)
{
  std::vector<Group> groups;
  for (int i = 0; i < kSettingCount; ++i) {
    const Setting &s = kSettings[i];
    if (strcmp(s.pszTab, kTabs[g_nTab].pszId) != 0 || Hidden(s))
      continue;
    size_t g = 0;
    while (g < groups.size() && strcmp(groups[g].pszName, s.pszGroup) != 0)
      ++g;
    if (g == groups.size())
      groups.push_back({s.pszGroup, {}, 70.0f});
    groups[g].rows.push_back(i);
    groups[g].fHeight += RowHeight(i) + 15;
  }
  return groups;
}

void GroupBox(const Group &g, int nIndex)
{
  SettingsBoxOpen("setbox", nIndex, PortText(g.pszName), false);
  for (int i : g.rows)
    Row(i);
  Close();
}

// A tab's boxes in two columns, the break where the taller of the two is least tall.
void TwoColumns(const std::vector<Group> &groups, float fWidth)
{
  const float fGap = Sc(22);
  SettingsRowWidthSet((fWidth - fGap) / 2);
  float fAll = 0.0f, fLeft = 0.0f, fBest = 1e9f;
  for (const Group &g : groups)
    fAll += g.fHeight;
  size_t nBreak = groups.size();
  for (size_t k = 0; k < groups.size(); ++k) {
    fLeft += groups[k].fHeight;
    const float fTall = SDL_max(fLeft, fAll - fLeft);
    if (fTall < fBest) {
      fBest = fTall;
      nBreak = k + 1;
    }
  }
  Decl cols;
  cols.d.layout.sizing.width = Grow();
  cols.d.layout.childGap = static_cast<uint16_t>(lroundf(fGap));
  Open(cols);
  for (int c = 0; c < 2; ++c) {
    Decl col;
    col.d.layout.layoutDirection = CLAY_TOP_TO_BOTTOM;
    col.d.layout.sizing.width = Fixed((fWidth - fGap) / 2);
    col.d.layout.childGap = Gap(Fs(18));
    Open(col);
    for (size_t k = c == 0 ? 0 : nBreak; k < (c == 0 ? nBreak : groups.size()); ++k)
      GroupBox(groups[k], static_cast<int>(k));
    Close();
  }
  Close();
}

void Rule(void)
{
  Decl r;
  r.d.layout.sizing.width = Grow();
  r.d.layout.sizing.height = Fixed(SDL_max(1.0f, Sc(1.5f)));
  r.d.backgroundColor = Col(kScWellRim);
  Open(r);
  Close();
}

// Gameplay features: what needs Hyperion's rules, then what any game takes, each a box across.
void Features(const std::vector<Group> &groups, float fWidth)
{
  SettingsRowWidthSet(fWidth);
  Decl col;
  col.d.layout.layoutDirection = CLAY_TOP_TO_BOTTOM;
  col.d.layout.sizing.width = Grow();
  col.d.layout.childGap = Gap(Fs(18));
  Open(col);
  for (size_t k = 0; k < groups.size(); ++k) {
    const bool bRules = k == 0;
    SettingsBoxOpen("setbox", static_cast<int>(k), PortText(groups[k].pszName), bRules);
    Text(bRules ? PortText("A game by classic rules does not have these.")
                : PortText("Only your controls and your screen change."),
         UI_FACE_TEXT, Fs(SettingsSize(17, 20)), 0.0f, kScInkMenu);
    for (size_t r = 0; r < groups[k].rows.size(); ++r) {
      if (r > 0)
        Rule();
      Feature(groups[k].rows[r]);
    }
    Close();
  }
  Close();
}

// How many settings of a tab the dialog has changed.
int TabChanges(const char *pszTab)
{
  int n = strcmp(pszTab, "hud") == 0        ? HudTabChanges()
          : strcmp(pszTab, "controls") == 0 ? ControlsTabChanges()
                                            : 0;
  for (int i = 0; i < kSettingCount; ++i)
    if (strcmp(kSettings[i].pszTab, pszTab) == 0 && Changed(i))
      ++n;
  return n;
}

void CountMark(int n)
{
  Decl count;
  count.d.layout.sizing.width = Fixed(Sc(28));
  count.d.layout.sizing.height = Fixed(Sc(24));
  count.d.layout.childAlignment.x = CLAY_ALIGN_X_CENTER;
  count.d.layout.childAlignment.y = CLAY_ALIGN_Y_CENTER;
  count.d.backgroundColor = Col(kGold);
  count.d.cornerRadius = {Sc(12), Sc(12), Sc(12), Sc(12)};
  Open(count);
  Text(Keep(std::to_string(n)), UI_FACE_BOLD, Fs(15), 0.0f, kScBlack);
  Close();
}

// The tabs under their headings, a tab with changes counting them.
void Rail(void)
{
  float y = 80;
  for (int t = 0; t < kTabCount; ++t) {
    if (kTabs[t].pszHead != NULL) {
      y += t > 0 ? 16 : 0;
      Decl head = Floating(NULL, 0, Sc(38), Sc(y), 62, CLAY_ATTACH_POINT_LEFT_TOP, CLAY_ATTACH_POINT_LEFT_TOP);
      Open(head);
      Text(PortTextC("settings heading", kTabs[t].pszHead), UI_FACE_WIDE, Fs(15), 0.02f, kScInkMenu);
      Close();
      y += 30;
    }
    Decl b = Floating("settab", t, Sc(35), Sc(y), 62, CLAY_ATTACH_POINT_LEFT_TOP, CLAY_ATTACH_POINT_LEFT_TOP);
    y += 62;
    const bool bHere = t == g_nTab;
    const bool bHot = Over(b.d.id);
    if (Clicked(b.d.id) && !bHere) {
      g_nTab = t;
      g_nDropOpen = -1;
    }
    b.d.layout.sizing.width = Fixed(Sc(306));
    b.d.layout.sizing.height = Fixed(Sc(50));
    b.d.layout.padding = Pad(Fs(20), Fs(14), 0, 0);
    b.d.layout.childAlignment.y = CLAY_ALIGN_Y_CENTER;
    b.d.custom.customData = Custom(DrawScRaised, bHere ? kScTabOn : bHot ? kScTabHi : kScTab);
    const char *psz = PortText(kTabs[t].pszLabel);
    const int n = TabChanges(kTabs[t].pszId);
    Open(b);
    Text(psz, UI_FACE_WIDE, FitSize(b, psz, UI_FACE_WIDE, Fs(18), 0.02f, Fs(20), (n > 0 ? Sc(36) : 0.0f) + (bHere && PadShown() ? Sc(88) : 0.0f)), 0.02f,
         bHere || bHot ? kScInkHi : kScInkButton, KeyAt(psz, kTabs[t].cKey));
    const bool bPads = bHere && PadShown() && PadFront() <= 1;
    if (n > 0 || bPads)
      Spacer();
    if (bPads)
      PadShoulders();
    if (n > 0) {
      CountMark(n);
    }
    Close();
  }
}

// The same where Settings fills a small screen, between two heights.
void BigRail(float fTop, float fFoot)
{
  int nHeads = 0;
  for (const Tab &tab : kTabs)
    nHeads += tab.pszHead != NULL ? 1 : 0;
  const float fTab = SDL_min(64.0f, (fFoot - fTop - 16 - nHeads * 36) / kTabCount - 5);
  float y = fTop + 8;
  for (int t = 0; t < kTabCount; ++t) {
    if (kTabs[t].pszHead != NULL) {
      Decl head = Floating(NULL, 0, Sc(18), Sc(y + 15), 62, CLAY_ATTACH_POINT_LEFT_CENTER, CLAY_ATTACH_POINT_LEFT_TOP);
      head.d.layout.sizing.width = Fixed(Sc(284));
      head.d.layout.childAlignment.y = CLAY_ALIGN_Y_CENTER;
      Open(head);
      Text(PortTextC("settings heading", kTabs[t].pszHead), UI_FACE_BOLD, Fs(20), 0.0f, kScInkLabel);
      Spacer();
      if (t == 0 && PadShown() && PadFront() <= 1)
        PadShoulders();
      Close();
      y += 34;
    }
    Decl b = Floating("settab", t, Sc(14), Sc(y), 62, CLAY_ATTACH_POINT_LEFT_TOP, CLAY_ATTACH_POINT_LEFT_TOP);
    y += fTab + 5;
    const bool bHere = t == g_nTab, bHot = Over(b.d.id);
    if (Clicked(b.d.id) && !bHere) {
      g_nTab = t;
      g_nDropOpen = -1;
    }
    b.d.layout.sizing.width = Fixed(Sc(294));
    b.d.layout.sizing.height = Fixed(Sc(fTab));
    b.d.layout.padding = Pad(Fs(18), Fs(12), 0, 0);
    b.d.layout.childAlignment.y = CLAY_ALIGN_Y_CENTER;
    b.d.custom.customData = Custom(DrawScRaised, bHere ? LitLook() : bHot ? kScTabHi : kScTab);
    const char *psz = PortText(kTabs[t].pszLabel);
    const int n = TabChanges(kTabs[t].pszId);
    Open(b);
    Text(psz, UI_FACE_BOLD, FitSize(b, psz, UI_FACE_BOLD, Fs(23), 0.0f, Fs(18), n > 0 ? Sc(36) : 0.0f), 0.0f,
         bHere || bHot ? kScInkHi : kScInkButton);
    if (n > 0) {
      Spacer();
      CountMark(n);
    }
    Close();
  }
}

bool AnyChanged(void)
{
  for (int i = 0; i < kSettingCount; ++i)
    if (Changed(i))
      return true;
  return false;
}

// What Accept will do, beside its button.
void PendingLine(void)
{
  int n = HudTabChanges() + ControlsTabChanges();
  bool bNext = false, bRestart = false;
  for (int i = 0; i < kSettingCount; ++i)
    if (Changed(i)) {
      ++n;
      bNext = bNext || strcmp(kSettings[i].pszApplies, "next game") == 0;
      bRestart = bRestart || strcmp(kSettings[i].pszApplies, "restart") == 0;
    }
  if (n == 0)
    return;
  std::string line = PortTextNF("{0} change.", "{0} changes.", n, {std::to_string(n)});
  if (bRestart)
    line += std::string(" ") + PortText("Some wait for a restart.");
  else if (bNext)
    line += std::string(" ") + PortText("Some wait for the next game.");
  Text(Keep(line), UI_FACE_TEXT, Fs(SettingsSize(17, 22)), 0.0f, kGold, -1, 1.25f);
}

// The open tab's rows in a pane of that many pixels.
void TabPane(float fPaneW, float fPaneH)
{
  static int s_nTab = -1;               // the tab last laid out
  static float s_fScroll, s_fScrollMax;  // its scroll, and how far it goes
  if (s_nTab != g_nTab) {
    s_nTab = g_nTab;
    s_fScroll = s_fScrollMax = 0.0f;
  }
  const char *pszTab = kTabs[g_nTab].pszId;
  const bool bHudTab = strcmp(pszTab, "hud") == 0, bFeatures = strcmp(pszTab, "features") == 0;
  const bool bControls = strcmp(pszTab, "controls") == 0;
  const std::vector<Group> groups = TabGroups();
  if (!bControls || !SettingsBig())
    PadStartNext();  // the controls' pages have starts of their own
  if (bHudTab) {
    // the HUD tab lays its own out, with the rows Settings keeps for it (port_front_hud.cpp)
    std::vector<int> look, shown;
    for (const Group &g : groups)
      (strcmp(g.pszName, "What it shows") == 0 ? shown : look).insert(
          (strcmp(g.pszName, "What it shows") == 0 ? shown : look).end(), g.rows.begin(), g.rows.end());
    HudTab(look, shown, Row, fPaneW, fPaneH);
  } else if (bControls) {
    // as the controls' does (port_front_controls.cpp)
    std::vector<int> mouse, scrolling;
    for (const Group &g : groups)
      (strcmp(g.pszName, "Mouse") == 0 ? mouse : scrolling) = g.rows;
    ControlsTab(mouse, scrolling, Row, fPaneW, fPaneH);
  } else {
    // rows taller than the well scroll with the wheel, a bar at the right saying where they are
    Decl pane;
    pane.d.id = Id("setpane");
    pane.d.layout.sizing.width = Grow();
    pane.d.layout.sizing.height = Grow();
    pane.d.clip.vertical = true;
    if (g_nDropOpen < 0)
      s_fScroll += WheelPixels(pane.d.id, Sc(90));
    s_fScroll = SDL_clamp(s_fScroll, 0.0f, s_fScrollMax);
    pane.d.clip.childOffset.y = -s_fScroll;
    Open(pane);
    Decl rows;
    rows.d.id = Id("setpanerows");
    rows.d.layout.sizing.width = Grow();
    Open(rows);
    if (bFeatures)
      Features(groups, fPaneW);
    else
      TwoColumns(groups, fPaneW);
    Close();
    Close();
    if (s_fScrollMax > 0.0f) {
      const float fShare = fPaneH / (fPaneH + s_fScrollMax);
      Decl bar = Floating(NULL, 0, Sc(14), s_fScroll * fShare, 64, CLAY_ATTACH_POINT_RIGHT_TOP, CLAY_ATTACH_POINT_RIGHT_TOP);
      bar.d.layout.sizing.width = Fixed(Sc(5));
      bar.d.layout.sizing.height = Fixed(fPaneH * fShare);
      bar.d.backgroundColor = Col(kScKnob);
      bar.d.floating.pointerCaptureMode = CLAY_POINTER_CAPTURE_MODE_PASSTHROUGH;
      Open(bar);
      Close();
    }
  }
  const Clay_ElementData in = Clay_GetElementData(Id("setpanerows")), out = Clay_GetElementData(Id("setpane"));
  s_fScrollMax = !bHudTab && !bControls && in.found && out.found && in.boundingBox.height > out.boundingBox.height + 1.0f
                     ? in.boundingBox.height - out.boundingBox.height
                     : 0.0f;
}

// What the row under the pointer does.
void HelpLine(void)
{
  if (g_helpLine.empty() && g_helpLabel.empty()) {
    Text(SettingsBig() ? PortText("Choose a setting to read what it does.") : PortText("Point at a setting to read what it does."),
         UI_FACE_TEXT, Fs(SettingsSize(18, 21)), 0.0f, kScInkButton);
    return;
  }
  if (!g_helpLabel.empty())
    Text(Keep(g_helpLabel), UI_FACE_BOLD, Fs(SettingsSize(18, 21)), 0.0f, kScInkLabel, -1, SettingsBig() ? 1.2f : 0.0f);
  Decl what;
  what.d.layout.sizing.width = Grow();
  Open(what);
  Text(Keep(g_helpLine), UI_FACE_TEXT, Fs(SettingsSize(18, 21)), 0.0f, kScInkButton, -1, 1.2f);
  Close();
}

// Settings over the whole of a small screen: the title and what is changed along the top, the tabs
// down the left, the rows, what the lit one does, and the buttons along the foot.
void BigDialog(void)
{
  PadLayer("setdlg");
  const float fWide = UiWidth() / Sc(1), fHigh = UiHeight() / Sc(1);
  const float kTitle = 70, kRail = 322, kHelp = 66, kFoot = 88;
  const bool bFeatures = strcmp(kTabs[g_nTab].pszId, "features") == 0;
  PadHintsAt(UiWidth() - Sc(24), Sc(fHigh - kFoot / 2));  // before the rows: an open list takes it over
  Decl dlg;
  dlg.d.id = Id("setdlg");
  dlg.d.layout.sizing.width = Fixed(static_cast<float>(UiWidth()));
  dlg.d.layout.sizing.height = Fixed(static_cast<float>(UiHeight()));
  dlg.d.floating.attachTo = CLAY_ATTACH_TO_ROOT;
  dlg.d.floating.zIndex = 61;
  dlg.d.backgroundColor = Col(UiColor{kScFillSolid.r * 0.8f, kScFillSolid.g * 0.8f, kScFillSolid.b * 0.8f, 1.0f});
  Open(dlg);

  const auto Band = [&](float x, float y, float w, float h, float fRight, float fTop, float fFoot) {
    Decl b = Floating(NULL, 0, Sc(x), Sc(y), 62, CLAY_ATTACH_POINT_LEFT_TOP, CLAY_ATTACH_POINT_LEFT_TOP);
    b.d.layout.sizing.width = Fixed(Sc(w));
    b.d.layout.sizing.height = Fixed(Sc(h));
    b.d.backgroundColor = Col(kScWell);
    b.d.border = Border(kScDdRim, 0, Fs(fRight), Fs(fTop), Fs(fFoot));
    b.d.floating.pointerCaptureMode = CLAY_POINTER_CAPTURE_MODE_PASSTHROUGH;
    Open(b);
    Close();
  };
  Band(0, 0, fWide, kTitle, 0, 0, 2);
  Band(0, kTitle, kRail, fHigh - kTitle - kFoot, 2, 0, 0);
  Band(0, fHigh - kFoot, fWide, kFoot, 0, 2, 0);

  Decl title = Floating(NULL, 0, Sc(26), Sc(kTitle / 2), 62, CLAY_ATTACH_POINT_LEFT_CENTER, CLAY_ATTACH_POINT_LEFT_TOP);
  Open(title);
  Text(Keep(Upper(PortText("Settings"))), UI_FACE_WIDE, Fs(34), 0.02f, kScInkHi);
  Close();
  Decl pending = Floating(NULL, 0, -Sc(16), Sc(kTitle / 2), 62, CLAY_ATTACH_POINT_RIGHT_CENTER, CLAY_ATTACH_POINT_RIGHT_TOP);
  Open(pending);
  if (HudTabChanges() + ControlsTabChanges() == 0 && !AnyChanged())
    Text(PortText("Changes apply when you accept them."), UI_FACE_TEXT, Fs(22), 0.0f, kScInkLabel);
  else
    PendingLine();
  Close();

  BigRail(kTitle, fHigh - kFoot);

  const float fPaneH = Sc(fHigh - kTitle - kFoot - (bFeatures ? 0 : kHelp) - 20), fPaneW = Sc(fWide - kRail - 28);
  Decl hold = Floating(NULL, 0, Sc(kRail + 14), Sc(kTitle + 10), 63, CLAY_ATTACH_POINT_LEFT_TOP, CLAY_ATTACH_POINT_LEFT_TOP);
  hold.d.layout.sizing.width = Fixed(fPaneW);
  hold.d.layout.sizing.height = Fixed(fPaneH);
  hold.d.floating.pointerCaptureMode = CLAY_POINTER_CAPTURE_MODE_PASSTHROUGH;
  Open(hold);
  TabPane(fPaneW, fPaneH);
  Close();
  if (!bFeatures) {
    Decl help = Floating(NULL, 0, Sc(kRail), Sc(fHigh - kFoot - kHelp), 63, CLAY_ATTACH_POINT_LEFT_TOP, CLAY_ATTACH_POINT_LEFT_TOP);
    help.d.layout.sizing.width = Fixed(Sc(fWide - kRail));
    help.d.layout.sizing.height = Fixed(Sc(kHelp));
    help.d.layout.padding = Pad(Fs(20), Fs(20), Fs(7), 0);
    help.d.layout.childGap = Gap(Fs(10));
    help.d.border = Border(kScDdRim, 0, 0, Fs(2), 0);
    Open(help);
    HelpLine();
    Close();
  }

  float x = 14;
  const auto Place = [&](const char *pszId, float w) {
    Decl b = Floating(pszId, 0, Sc(x), Sc(fHigh - kFoot + 8), 62, CLAY_ATTACH_POINT_LEFT_TOP, CLAY_ATTACH_POINT_LEFT_TOP);
    b.d.layout.sizing.width = Fixed(Sc(w));
    b.d.layout.sizing.height = Fixed(Sc(kFoot - 16));
    x += w + 14;
    return b;
  };
  const bool bAccept = ScButton(Place("setaccept", 320), PortText("Accept"), 0, true);
  const bool bRestore = ScButton(PadOn(Place("setrestore", 470), PAD_NORTH), PortText("Restore Defaults"), 0, false);
  const bool bCancel = ScButton(PadOn(Place("setcancel", 260), PAD_EAST), PortText("Cancel"), 0, false);
  Close();

  if (g_nDropOpen >= 0 && g_bReleased && !Over(Id("setdroplist")) && !Over(Id("setdrop", g_nDropOpen)))
    g_nDropOpen = -1;
  if (g_nConfirm != CONFIRM_NONE)
    return;
  if (bAccept)
    SettingsAcceptAsk();
  else if (bCancel)
    SettingsCancel();
  else if (bRestore)
    g_nConfirm = CONFIRM_RESTORE;
}

void SettingsDialog(void)
{
  SettingsHelp(NULL, NULL);
  // the theme as the rows have it, before Accept
  ThemeShow(static_cast<int>(lroundf(g_set[RowOf(BIND_THEME)].f)), g_custom);
  BrowsePicked();
  // a click away from the hotkey waiting for a key leaves it as it was
  if (!g_bDown)
    g_nDrag = -1;
  if (HudLayWide()) {
    HudLayWideDraw();
    return;
  }
  if (SettingsBig()) {
    BigDialog();
    return;
  }
  Decl black;
  black.d.id = Id("setblack");
  black.d.layout.sizing.width = Fixed(static_cast<float>(UiWidth()));
  black.d.layout.sizing.height = Fixed(static_cast<float>(UiHeight()));
  black.d.backgroundColor = Col(kScBlackout);
  black.d.floating.attachTo = CLAY_ATTACH_TO_ROOT;
  black.d.floating.zIndex = 60;
  Open(black);
  Close();


  PadLayer("setdlg");
  // as wide as its two columns read well at, and inside a 4:3 screen
  const float fUnits = UiWidth() / Sc(1);
  const float fDlg = SDL_min(1560.0f, fUnits - 30.0f);
  const float fWellX = 361.0f, fWell = fDlg - fWellX - 36.0f;
  // and as high as the screen, less where the menus are drawn larger
  const float fDlgH = SDL_min(1170.0f, UiHeight() / Sc(1) - 30.0f), fWellH = fDlgH - 195.0f, fFootY = fDlgH - 100.0f;
  Decl dlg;
  dlg.d.id = Id("setdlg");
  dlg.d.layout.sizing.width = Fixed(Sc(fDlg));
  dlg.d.layout.sizing.height = Fixed(Sc(fDlgH));
  dlg.d.floating.attachTo = CLAY_ATTACH_TO_ROOT;
  dlg.d.floating.attachPoints.element = CLAY_ATTACH_POINT_CENTER_TOP;
  dlg.d.floating.attachPoints.parent = CLAY_ATTACH_POINT_CENTER_TOP;
  dlg.d.floating.offset.y = Sc(15);
  dlg.d.floating.zIndex = 61;
  static UiCustom frame = {0.0f, DrawScFrame, const_cast<UiColor *>(&kScFillSolid)};
  dlg.d.custom.customData = &frame;
  Open(dlg);

  Decl title = Floating(NULL, 0, 0, Sc(35), 62, CLAY_ATTACH_POINT_CENTER_TOP, CLAY_ATTACH_POINT_CENTER_TOP);
  Open(title);
  Text(Keep(Upper(PortText("Settings"))), UI_FACE_WIDE, Fs(24), 0.04f, kScInkHi);
  Close();

  Rail();

  // the well: the tab's name, Restore Defaults, its rows, and what the one under the pointer does
  Decl well = Floating("setwell", 0, Sc(fWellX), Sc(78), 62, CLAY_ATTACH_POINT_LEFT_TOP, CLAY_ATTACH_POINT_LEFT_TOP);
  well.d.layout.sizing.width = Fixed(Sc(fWell));
  well.d.layout.sizing.height = Fixed(Sc(fWellH));
  well.d.backgroundColor = Col(kScWell);
  well.d.border = Border(kScWellRim, Fs(2), Fs(2), Fs(2), Fs(2));
  Open(well);
  const char *pszTab = kTabs[g_nTab].pszId;
  const bool bHudTab = strcmp(pszTab, "hud") == 0, bFeatures = strcmp(pszTab, "features") == 0;
  const bool bControls = strcmp(pszTab, "controls") == 0;
  Decl head = Floating(NULL, 0, Sc(24), Sc(23), 63, CLAY_ATTACH_POINT_LEFT_TOP, CLAY_ATTACH_POINT_LEFT_TOP);
  head.d.layout.childGap = Gap(Fs(34));
  head.d.layout.childAlignment.y = CLAY_ALIGN_Y_CENTER;
  Open(head);
  Text(PortText(kTabs[g_nTab].pszLabel), UI_FACE_WIDE, Fs(23), 0.0f, kScInkHead);
  if (bHudTab)
    Text(PortText("Your own HUDs go in the huds folder, and show here too."), UI_FACE_TEXT, Fs(16), 0.0f, kScInkMenu);
  Close();
  Decl restore = Floating("setrestore", 0, -Sc(24), Sc(17), 63, CLAY_ATTACH_POINT_RIGHT_TOP, CLAY_ATTACH_POINT_RIGHT_TOP);
  restore.d.layout.sizing.width = Fixed(Sc(240));
  restore.d.layout.sizing.height = Fixed(Sc(42));
  if (ScMini(PadOn(restore, PAD_NORTH), PortText("Restore Defaults"), 'R'))
    g_nConfirm = CONFIRM_RESTORE;

  // the features say what they do beside themselves, so their tab has no foot
  const float kTop = 78, kFoot = 66;
  const float fPaneH = fWellH - kTop - (bFeatures ? 16 : kFoot + 12);
  const float fPaneW = Sc(fWell - 48);
  Decl hold = Floating(NULL, 0, Sc(24), Sc(kTop), 63, CLAY_ATTACH_POINT_LEFT_TOP, CLAY_ATTACH_POINT_LEFT_TOP);
  hold.d.layout.sizing.width = Fixed(fPaneW);
  hold.d.layout.sizing.height = Fixed(Sc(fPaneH));
  hold.d.floating.pointerCaptureMode = CLAY_POINTER_CAPTURE_MODE_PASSTHROUGH;
  Open(hold);
  TabPane(fPaneW, Sc(fPaneH));
  Close();
  if (!bFeatures) {
    Decl foot = Floating(NULL, 0, 0, 0, 63, CLAY_ATTACH_POINT_LEFT_BOTTOM, CLAY_ATTACH_POINT_LEFT_BOTTOM);
    foot.d.layout.sizing.width = Fixed(Sc(fWell));
    foot.d.layout.sizing.height = Fixed(Sc(kFoot));
    foot.d.layout.padding = Pad(Fs(24), Fs(24), 0, 0);
    foot.d.layout.childGap = Gap(Fs(10));
    foot.d.layout.childAlignment.y = CLAY_ALIGN_Y_CENTER;
    foot.d.border = Border(kScWellRim, 0, 0, Fs(2), 0);
    Open(foot);
    HelpLine();
    Close();
  }
  Close();

  // SC2's pair under the well: Accept in gold, Cancel beside it, and what Accept will change
  Decl accept = Floating("setaccept", 0, Sc(fWellX - 2), Sc(fFootY), 62, CLAY_ATTACH_POINT_LEFT_TOP, CLAY_ATTACH_POINT_LEFT_TOP);
  accept.d.layout.sizing.width = Fixed(Sc(280));
  accept.d.layout.sizing.height = Fixed(Sc(54));
  const bool bAccept = ScButton(accept, PortText("Accept"), 'E', true);
  Decl cancel = Floating("setcancel", 0, Sc(fWellX + 292), Sc(fFootY), 62, CLAY_ATTACH_POINT_LEFT_TOP, CLAY_ATTACH_POINT_LEFT_TOP);
  cancel.d.layout.sizing.width = Fixed(Sc(280));
  cancel.d.layout.sizing.height = Fixed(Sc(54));
  const bool bCancel = ScButton(PadOn(cancel, PAD_EAST), PortText("Cancel"), 'C', false);
  Decl pending = Floating(NULL, 0, Sc(fWellX + 600), Sc(fFootY), 62, CLAY_ATTACH_POINT_LEFT_TOP, CLAY_ATTACH_POINT_LEFT_TOP);
  // the controller's hints stand at the end of the line
  const float fHints = PadShown() ? 260.0f : 0.0f;
  if (PadShown())
    PadHintsAt(UiWidth() / 2.0f + Sc(fDlg / 2 - 39), Sc(15 + fFootY + 27));
  pending.d.layout.sizing.width = Fixed(Sc(fWell - 600 - fHints));
  pending.d.layout.sizing.height = Fixed(Sc(54));
  pending.d.layout.childAlignment.y = CLAY_ALIGN_Y_CENTER;
  Open(pending);
  PendingLine();
  Close();
  // the version this is, and what Accept does, at the foot on the left
  Decl note = Floating(NULL, 0, Sc(38), Sc(fFootY - 4), 62, CLAY_ATTACH_POINT_LEFT_TOP, CLAY_ATTACH_POINT_LEFT_TOP);
  note.d.layout.sizing.width = Fixed(Sc(306));
  note.d.layout.layoutDirection = CLAY_TOP_TO_BOTTOM;
  note.d.layout.childGap = Gap(Fs(6));
  Open(note);
  Text(Keep(NotesVersionLine()), UI_FACE_TEXT, Fs(13), 0.0f, kScInkMenu);
  Text(PortText("Changes apply when you accept them."), UI_FACE_TEXT, Fs(15), 0.0f, kScInkOff);
  Close();
  Close();

  // a click outside an open pulldown closes it
  if (g_nDropOpen >= 0 && g_bReleased && !Over(Id("setdroplist")) && !Over(Id("setdrop", g_nDropOpen)))
    g_nDropOpen = -1;

  if (g_nConfirm == CONFIRM_NONE) {
    if (bAccept)
      SettingsAcceptAsk();
    else if (bCancel)
      SettingsCancel();
  }
}

// The dialog's keys: the tabs' letters, R, E and C, and Escape as Cancel.
// The folder Browse asked for, once SDL's dialog gives it: the install at or above it, or a
// note saying there is none.
void SDLCALL FolderPicked(void *, const char *const *ppList, int)
{
  std::lock_guard<std::mutex> hold(g_pickLock);
  if (ppList != NULL && ppList[0] != NULL) {
    g_picked = ppList[0];
    g_bPicked = true;
  }
}

// Browse on a path row: SDL's folder dialog, starting at the row's folder.
void FolderBrowse(Bind bind)
{
  static char s_szStart[MAX_PATH];
  g_browseBind = bind;
  const std::string &start = bind == BIND_MODS_FOLDER ? g_modsPick : bind == BIND_CLASSIC ? g_classicPick : g_remasteredPick;
  SDL_strlcpy(s_szStart, start.c_str(), sizeof s_szStart);
  SDL_ShowOpenFolderDialog(FolderPicked, NULL, static_cast<SDL_Window *>(PortPresentWindow()),
                           s_szStart[0] != 0 ? s_szStart : NULL, false);
}

void BrowsePicked(void)
{
  std::string picked;
  {
    std::lock_guard<std::mutex> hold(g_pickLock);
    if (!g_bPicked)
      return;
    g_bPicked = false;
    picked = g_picked;
  }
  if (g_browseBind == BIND_MODS_FOLDER) {
    g_modsPick = picked;
    return;
  }
  // a classic StarCraft folder, which Game files then reads from
  if (g_browseBind == BIND_CLASSIC) {
    if (PortInstallClassicCheck(picked.c_str())) {
      g_classicPick = picked;
      g_classicNote.clear();
      g_set[RowOf(BIND_GAME_FILES)].f = 1.0f;
    } else {
      g_classicNote = PortText("No classic StarCraft files there: its folder holds StarDat.mpq and BrooDat.mpq.");
    }
    return;
  }
  char szFolder[MAX_PATH];
  if (PortCascCheck(picked.c_str(), szFolder, sizeof szFolder)) {
    g_remasteredPick = szFolder;
    g_remasteredNote.clear();
  } else {
    g_remasteredNote = PortText("No StarCraft: Remastered install there: its folder holds .build.info.");
  }
}

void SettingsKeys(void)
{
  if (g_nConfirm != CONFIRM_NONE)
    return;  // Confirm reads its own
  if (strcmp(kTabs[g_nTab].pszId, "controls") == 0 && ControlsTabKeys())
    return;  // a key asked for is the next one pressed
  if (ThemePickerTyping())
    return;  // the colour picker's entry has the keys
  if (g_nTabStep != 0) {
    g_nDropOpen = -1;
    g_nTab = TabStepped(g_nTab, kTabCount);
    return;
  }
  if (g_nDropOpen >= 0) {
    if (Key(VK_ESCAPE))
      g_nDropOpen = -1;
    return;
  }
  if (Key(VK_ESCAPE) || Key('C')) {
    SettingsCancel();
    return;
  }
  if (Key('E')) {
    SettingsAcceptAsk();
    return;
  }
  if (Key('R')) {
    g_nConfirm = CONFIRM_RESTORE;
    return;
  }
  for (int t = 0; t < kTabCount; ++t)
    if (Key(kTabs[t].cKey))
      g_nTab = t;
}

// Over a game, once a pass of the game loop: the Accept the dialog asked for, made out of the
// frame, as the main menu's is made in its loop.
void SettingsGameStep(void)
{
  if (!g_bAcceptAsked)
    return;
  g_bAcceptAsked = false;
  if (g_bSettings)
    SettingsAccept();
}

bool SettingsInGame(void)
{
  return g_bSettingsGame;
}

// ---------------------------------------------------------------------------
// The live channel's settings (Debug Tools): the rows the dialog changes by a value,
// read as the dialog reads them, and one changed at once, written, applied and saved as
// Accept writes it. The display, folders, hotkeys and the theme stay with the dialog.

bool LiveRow(const Setting &s)
{
  if (s.bind == BIND_DISPLAY || s.bind == BIND_RESOLUTION)
    return false;
  return s.control == CTL_TOGGLE || s.control == CTL_SLIDER || s.control == CTL_STEPS || s.control == CTL_CHOICE ||
         s.control == CTL_MENU;
}

// A row by its live name or by the label the dialog shows.
bool Named(const Setting &s, const char *pszName)
{
  return _stricmp(s.pszName, pszName) == 0 || _stricmp(s.pszLabel, pszName) == 0;
}

std::string LiveText(const char *psz)
{
  return PortJsonQuote(psz != NULL ? psz : "");
}

std::string LiveRowJson(int i)
{
  const Setting &s = kSettings[i];
  const SetValue v = ReadSetting(s);
  static const char *const kKinds[] = {"toggle", "slider", "steps", "choice", "choice"};
  std::string words = "[";
  const std::vector<std::string> w = Words(s.pszWords);
  for (size_t k = 0; k < w.size(); ++k)
    words += (k ? "," : "") + PortJsonQuote(w[k]);
  words += "]";
  const char *pszNeeds = NeedsOf(s);
  char sz[96];
  snprintf(sz, sizeof sz, "\"value\":%.4g,\"on\":%s,\"default\":%.4g,", v.f, v.bOn ? "true" : "false", s.fDefault);
  return "{\"tab\":" + LiveText(s.pszTab) + ",\"name\":" + LiveText(s.pszName) + ",\"label\":" +
         LiveText(s.pszLabel) + ",\"group\":" + LiveText(s.pszGroup) + ",\"kind\":" +
         LiveText(kKinds[s.control]) + ",\"words\":" + words + "," + sz + "\"switch\":" + (s.bToggle ? "true" : "false") +
         ",\"applies\":" + LiveText(s.pszApplies) + ",\"from\":" + LiveText(s.pszFrom) + ",\"live\":" +
         (Editable(s) && pszNeeds == NULL ? "true" : "false") + ",\"needs\":" + LiveText(pszNeeds) +
         ",\"note\":" + LiveText(s.pszLine) + "}";
}

}  // namespace Front

using namespace Front;

std::string PortSettingsLiveJson(void)
{
  std::string s = "\"settings\":[";
  bool bFirst = true;
  for (int i = 0; i < kSettingCount; ++i) {
    if (!LiveRow(kSettings[i]))
      continue;
    s += (bFirst ? "" : ",") + LiveRowJson(i);
    bFirst = false;
  }
  return s + "]";
}

// One setting's value and the word it shows (a choice's or steps' word, a toggle's on or off,
// a slider's per cent); empty when there is no such row.
std::string PortSettingLiveWord(const char *pszName, float *pf)
{
  for (int i = 0; i < kSettingCount; ++i) {
    const Setting &s = kSettings[i];
    if (!LiveRow(s) || !Named(s, pszName))
      continue;
    const SetValue v = ReadSetting(s);
    *pf = v.f;
    if (s.control == CTL_TOGGLE)
      return v.f >= 0.5f ? "on" : "off";
    if (s.control == CTL_SLIDER) {
      char sz[16];
      snprintf(sz, sizeof sz, "%d %%", static_cast<int>(lroundf(v.f * 100.0f)));
      return sz;
    }
    const std::vector<std::string> w = Words(s.pszWords);
    const long n = lroundf(v.f);
    return n >= 0 && n < static_cast<LONG>(w.size()) ? w[n] : std::string();
  }
  *pf = 0.0f;
  return std::string();
}

// One setting by its label, set to fValue (a toggle 0 or 1, a slider 0 to 1, steps and choices
// their index) and, for a slider with a check box, nOn 0 or 1 (-1 leaves it). False with the
// reason in *pAnswer; else *pAnswer is the row as it now is and whether it waits on a restart.
bool PortSettingLiveSet(const std::string &name, double fValue, int nOn, std::string *pAnswer)
{
  int i = 0;
  while (i < kSettingCount && (!LiveRow(kSettings[i]) || !Named(kSettings[i], name.c_str())))
    ++i;
  if (i == kSettingCount) {
    *pAnswer = "no setting named " + name + "; settings names them";
    return false;
  }
  const Setting &s = kSettings[i];
  if (!Editable(s) || NeedsOf(s) != NULL) {
    *pAnswer = name + " cannot be changed yet" + (NeedsOf(s) != NULL ? std::string(": it waits on ") + NeedsOf(s) : "");
    return false;
  }
  SetValue v = ReadSetting(s);
  float f = static_cast<float>(fValue);
  if (s.control == CTL_TOGGLE)
    f = f >= 0.5f ? 1.0f : 0.0f;
  else if (s.control == CTL_SLIDER)
    f = Clamp01(f);
  else {
    const int nMost = static_cast<int>(Words(s.pszWords).size()) - 1;
    const long n = lroundf(f);
    f = static_cast<float>(n < 0 ? 0 : n > nMost ? nMost : n);
  }
  v.f = f;
  if (nOn >= 0)
    v.bOn = nOn != 0;
  PortSettingsHold();
  const bool bRestart = WriteSetting(s, v);
  snd_set_options(&gOptions);
  ini_file_close(0);
  exit_video_opts(0);
  PortSettingsRelease();
  // an open dialog shows it as it now is
  if (g_bSettings)
    g_set[i] = g_setOpened[i] = ReadSetting(s);
  *pAnswer = "\"setting\":" + LiveRowJson(i) + ",\"restart\":" +
             (bRestart || strcmp(s.pszApplies, "restart") == 0 ? "true" : "false");
  return true;
}

