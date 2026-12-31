// port_front_internal.h -- what the front end's main files share (port_front.cpp, and its
// _home, _settings and _mods parts): the screens' state, Settings' rows, and the functions one
// file calls in another. Only those files include it.
#ifndef PORT_FRONT_INTERNAL_H
#define PORT_FRONT_INTERNAL_H

#include <mutex>
#include <string>
#include <vector>
#include <SDL3/SDL.h>
#include "port_frontkit.h"
#include "../data/port_mods.h"      // PortMod
#include "../hud/port_hud.h"        // PortHudPreview
#include "../render/port_present.h"   // PortDisplayPick

struct PortJson;

namespace Front {

using namespace FrontKit;

// The screen the loop runs: home in do_main_dlg's place, Skirmish in Play Custom's, Campaign
// in 1.17's campaign screen's, Score in its score screen's.
enum { SCREEN_HOME, SCREEN_SKIRMISH, SCREEN_CAMPAIGN, SCREEN_REPLAYS, SCREEN_BENCH, SCREEN_TRAINER, SCREEN_LAN,
       SCREEN_LAB, SCREEN_SCORE };

// The nav bar's entries and the Menu's: an id, the label, the key.
struct NavEntry {
  const char *pszId;
  const char *pszLabel;
  char cKey;
};

const NavEntry kNav[] = {{"menu", PT_("Home"), 'H'},         {"campaign", PT_("Campaign"), 'C'},
                         {"skirmish", PT_("Skirmish"), 'S'}, {"multiplayer", PT_("Multiplayer"), 'M'},
                         {"replays", PT_("Replays"), 'R'},   {"mods", PT_("Mods"), 'D'}};

// The Menu: Remastered's main-menu entries in its order (remastered-exe-menus.md), then
// Hyperion's Patch Notes (port_front_notes.cpp) and Exit. Settings is Hyperion's name for
// Remastered's Options.
const NavEntry kDrop[] = {{"settings", PT_("Settings"), 'O'}, {"collections", PT_("Collections"), 'C'},
                          {"hotkeys", PT_("Hotkeys"), 'H'},   {"credits", PT_("Show Credits"), 'R'},
                          {"intro", PT_("View Intro"), 'I'},  {"notes", PT_("Patch Notes"), 'P'},
                          {"exit", PT_("Exit Game"), 'X'}};

// Settings' tabs, the first under each heading naming it.
struct Tab {
  const char *pszId;
  const char *pszLabel;
  char cKey;
  const char *pszHead;
};

const Tab kTabs[] = {{"game", PT_("Game"), 'G', PTC_("settings heading", "Playing")},
                     {"features", PT_("Gameplay features"), 'F', NULL},
                     {"controls", PT_("Controls"), 'O', NULL},
                     {"screen", PT_("Screen"), 'S', PTC_("settings heading", "Picture and sound")},
                     {"hud", PT_("HUD"), 'H', NULL},
                     {"sound", PT_("Sound"), 'N', NULL},
                     {"access", PT_("Accessibility"), 'Y', PTC_("settings heading", "Hyperion")},
                     {"menus", PT_("Menus and language"), 'M', NULL},
                     {"system", PT_("Files and system"), 'I', NULL}};

const int kTabCount = static_cast<int>(sizeof kTabs / sizeof kTabs[0]);

// The loop's state (port_front.cpp).
extern int g_nChoice;  // what the screen chose: 1.17's main-menu result, 0 while it runs
extern int g_nMod;  // PortMods, the active one
extern bool g_bMods;  // the Mods screen is open
extern int g_nModPick;  // the mod its page shows
extern bool g_bMenuOpen;
extern bool g_bNewsOpen;
extern int g_nScreen;
extern float g_fFrameDt;  // the frame's seconds, for what eases
extern float g_fEnter;    // the entrance's seconds so far, below 0 once it is over (Enter)
extern int g_nMenuQuality;

// Settings' state (port_front_settings.cpp).
extern bool g_bSettings;  // the dialog is open
extern int g_nTab;  // kTabs
// What Confirm asks over the screens (port_front_settings.cpp): Restore Defaults, a restart for
// a setting, whether to keep a new display, a restart for the active mod's data
// (ModsRestartText), whether a tool mod may open the live channel (ModsChannelText), or whether
// a device's Back on the home screen is to end the program.
enum { CONFIRM_NONE, CONFIRM_RESTORE, CONFIRM_RESTART, CONFIRM_DISPLAY, CONFIRM_MOD_RESTART, CONFIRM_MOD_CHANNEL,
       CONFIRM_EXIT };
extern int g_nConfirm;

// The loop and the nav (port_front.cpp).
const PortMod &ActiveMod(void);
const char *HomeWorld(void);
const char *ScreenId(void);
bool Enabled(const char *pszId);
void CardToggle(void);
void Choose(const char *pszId);
void NavPick(const char *pszId);
bool BarSteps(void);
int MenuQuality(void);
int ScDialog(const char *pszTitle, const char *pszBody, const char *const *ppszButtons, const char *pszKeys, int nButtons);
extern unsigned g_nFrameNo;
bool FrontOn(void);
// The kit's frame outside the menus' loop too (the game menu over a game): a window message into
// the frame's input, true when taken; the frame's start before its keys and layout, its end after.
bool FrontInputMsg(void *hWnd, unsigned int uMsg, unsigned long long wParam, long long lParam);
void FrameBegin(void);
void FrameEnd(void);

// The home screen (port_front_home.cpp).
void NavBar(void);
void Profile(void);
void Taskbar(void);
// SC2's Menu panel, the home screen's and a game's: an entry's label, key and whether it can be
// chosen; ScMenu gives the entry clicked, MENU_BACK for the step back or a click on the
// blackout, or MENU_NONE.
struct MenuItem {
  const char *pszLabel;
  char cKey;
  bool bEnabled;
};
enum { MENU_NONE = -1, MENU_BACK = -2 };
int ScMenu(const char *pszTitle, const MenuItem *pItems, int nItems, const char *pszBack, char cBack);
// ScMenu's frame, fWidth units wide and fHeight high (0: as its content), left open for the
// content, which Close ends: true when the blackout round it was clicked.
bool ScPanel(const char *pszTitle, float fWidth, float fHeight);
void MenuPanel(void);
void BenchFromHome(void);
void LowHome(void);            // a device's second screen on home,
void LowSay(const char *psz);  // and with a line alone
void Hero(void);
void Plate(void);
void News(void);

// Settings (port_front_settings.cpp). Over a game (the game menu's Options) it opens on
// pszTab when one is named, greys what a game cannot take, and its Accept waits for
// SettingsGameStep, which the game menu's step calls out of the frame.
void SettingsOpen(bool bInGame = false, const char *pszTab = NULL);
void SettingsClose(void);
void SettingsCancel(void);
std::string ElideFront(const char *psz, float fMax);
void Confirm(void);
void SettingsDialog(void);
void SettingsKeys(void);
void SettingsGameStep(void);
bool SettingsInGame(void);

// Settings' HUD tab (port_front_hud.cpp): its picks read as Settings opens, written
// on Accept and set back by Restore Defaults, and how many are changed; the tab itself, in fWidth by
// fHeight pixels, with the rows of kSettings it has (Classic's look, and what every HUD shows)
// drawn by pfnRow.
void HudTabOpen(void);
void HudTabAccept(void);
void HudTabRestore(void);
int HudTabChanges(void);
void HudTab(const std::vector<int> &look, const std::vector<int> &shown, void (*pfnRow)(int), float fWidth,
            float fHeight);

// Settings' Controls tab (port_front_controls.cpp), as the HUD tab is: its keys read as Settings
// opens, written on Accept, with Settings' own rows for the mouse and the scrolling.
// ControlsTabKeys has the frame's keys first, true when they are the tab's.
void ControlsTabOpen(void);
void ControlsTouchShow(void);
void SettingsTabGo(const char *pszTab);  // while Settings is open
void ControlsTabAccept(void);
void ControlsTabRestore(void);
int ControlsTabChanges(void);
bool ControlsTabKeys(void);
void ControlsTab(const std::vector<int> &mouse, const std::vector<int> &scrolling, void (*pfnRow)(int), float fWidth,
                 float fHeight);

// Its Controller half (port_front_pad.cpp).
void PadTabOpen(void);
void PadTabAccept(void);
void PadTabRestore(void);
int PadTabChanges(void);
bool PadTabKeys(void);
void PadTab(float fWidth, float fHeight);

// Its lower screen, on a device that has one (port_front_low.cpp): the layouts, tried at once over a
// game, and put back by Cancel. LowTab's bPad is the Controller half's, with the button that turns
// the pages.
void LowTabOpen(void);
void LowTabAccept(void);
void LowTabCancel(void);
void LowTabRestore(void);
int LowTabChanges(void);
void LowTab(float fWidth, float fHeight, bool bPad);

// The Controller half's pages where Settings fills a small screen, and what the lower screen's page
// has of it: the row for the button that turns the pages.
enum { PAD_PAGE_LAYOUT, PAD_PAGE_LOW, PAD_PAGE_BUTTONS, PAD_PAGE_FEEL, PAD_PAGE_MENUS };
void PadTabPage(int nPage, float fWidth, float fHeight);
void PadTurnRow(const char *pszLabel);
// A pulldown closed by a click elsewhere, once a frame before the page's rows.
void PadDropStep(void);
// Its row, a name at the left that is closed after what stands at its right, and its pulldown: the
// choice picked, or -1.
void PadRowOpen(int nIndex, const std::string &label, const std::string &about);
int PadPull(const char *pszId, int nIndex, const std::vector<std::string> &words, int nAt, float fWidth);

struct Page {
  int nPage;
  const char *pszName;
};
void PageStrip(const std::vector<Page> &pages, int *pnPage, float fWidth);

// The Controls tab's Touchscreen half, on a device (port_front_touch.cpp).
void TouchTabOpen(void);
void TouchTabAccept(void);
void TouchTabRestore(void);
int TouchTabChanges(void);
void TouchTab(float fWidth, float fHeight);
void TouchTabShow(void);  // the tab's next opening is on the HUD layout

// The Touchscreen half's saved setups (port_front_setups.cpp): its box, a row high, and its dialogs,
// which have the keys while one is up.
void SetupsOpen(void);
void SetupsAccept(void);
int SetupsChanges(void);
void SetupsBox(float fWidth, bool bHead);
bool SetupsBusy(void);
void SetupsAsk(void);  // the dialog, laid out outside the page's scroll
std::string TouchTabText(void);  // the controls and layouts as they stand
void TouchTabTake(const std::string &text);

// The Touchscreen half's HUD layout (port_front_hudlay.cpp), and its picture over the whole screen in
// place of Settings.
void HudLayOpen(bool bTools);
void HudLayAccept(void);
void HudLayRestore(void);
int HudLayChanges(void);
std::string HudLayText(void);  // the layouts, as a saved setup has them
void HudLayTake(const PortJson &j, bool bTools);
void HudLayTools(bool bTools);
void HudLayPage(float fWidth, float fHeight);
bool HudLayWide(void);
void HudLayWideDraw(void);
// A pick of the HUD tab as it stands, and its picture's map at a shape (port_front_hud.cpp).
std::string HudTabValue(const char *pszKey, const char *pszDefault);
void HudTabMap(PortHudPreview *p, float fAspect);

// The dialog's pieces the HUD and Controls tabs lay their choices out with (port_front_settings.cpp).
// Whether Settings fills the screen, on a small one, with its rows the size a thumb and an arm's
// length ask for; and one of two sizes by it.
bool SettingsBig(void);
float SettingsSize(float fSmall, float fBig);
void DrawBigSlider(float x, float y, float w, float h, void *pCtx);
// A list of names, the chosen one lit, for Settings' big pages: the one clicked, or -1.
int SettingsList(const char *pszId, const std::vector<std::string> &words, int nAt, float fWidth);
// What the foot of the well says, for the row under the pointer.
void SettingsHelp(const char *pszLabel, const char *pszLine);
// The width a row has, in pixels, from its box's.
float SettingsRowWidth(void);
void SettingsRowWidthSet(float fBox);
float SettingsTextWidth(const char *psz, UiFace face, float fSize);
// Pieces side by side, fGap pixels apart, a new line where the next would pass the row's width.
struct SettingsWrap {
  float fGap;
  float fAt = 0.0f;
  bool bLine = false;
  void Next(float fWidth);
  void End(void);
};
void SettingsBoxOpen(const char *pszId, int nIndex, const char *pszTitle, bool bRule = false);
int SettingsRadios(const char *pszId, int nRow, const std::vector<std::string> &words, int nAt, bool bLive, bool bDim,
                   bool bBack, float fWidth = 0.0f);
bool SettingsCheck(const char *pszId, int nIndex, const char *pszLabel, bool bOn, bool bLive, bool bDim);
void SettingsWhy(const char *psz);

// Mods (port_front_mods.cpp).
void ModsOpen(void);
void ModsClose(void);
void ModsDialog(void);
void ModsFull(void);  // the same on a device, and what its second screen shows with it
void ModsLow(void);
void ModsKeys(void);
// The restart Activate offers: what changes once Hyperion starts again (CONFIRM_MOD_RESTART).
std::string ModsRestartText(void);
// What a tool mod's channel lets in, asked once for each such mod (CONFIRM_MOD_CHANNEL), and the
// answer: allowed or not, the restart its data needs asked next.
std::string ModsChannelText(void);
void ModsChannelAnswered(bool bAllow);

}  // namespace Front

#endif
