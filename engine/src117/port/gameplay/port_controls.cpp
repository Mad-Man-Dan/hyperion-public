// port_controls.cpp -- the controls of a game as the player sets them (docs/modules/gameplay.md,
// Hotkeys and keys): the profile's profiles\<name>\hotkeys.json. An action has any number of keys,
// Settings showing two; a key has one action. Presentation only: a key gives an order or moves the
// view, and the order is what a replay records.
//
// A key that does what it does in classic goes on to classic's own code, so the Classic scheme
// plays as the game does. The others are taken here first, with the character they type, and a key
// classic has a use for that the player moved away does nothing.
#include <windows.h>
#include <ctype.h>
#include <stdio.h>
#include <string.h>
#include <algorithm>
#include "port_controls.h"
#include "port_keys.h"
#include "../front/port_frontscreens.h"  // ProfileFolder
#include "../front/port_text.h"          // PortText, PortTextF
#include "../hud/port_hudstate.h"        // PortHudPressButton, PortHudSelectScreen
#include "../platform/port_json.h"
#include "../platform/port_settings.h"
#include "../platform/port_winmsg.h"
#include "../render/port_gpu_hd.h"       // PortGpuHdToggle
#include "../render/port_view.h"
#include "../replays/port_tv.h"          // PortFollowToggle, PortTvToggle
#include "../tools/port_debugview.h"
#include "../../h/dlg_str.h"             // str_load_table, str_get_string
#include "../../h/event_Win.h"           // EventGameChar, accel_apply_profile
#include "../../h/glues.h"               // mem_free
#include "../../h/minimap.h"             // PortMinimapTerrainKey
#include "../../h/order.h"               // status_get_str
#include "../../h/selectlimits.h"        // SelectionWide, SelectionSubgroupStep
#include "../../h/snd.h"                 // load_game_data
#include "../../h/statcmd.h"             // StatcmdCardButtons
#include "../../gen/globals117.h"

extern void *sgpStatStrs;  // stat_txt.tbl while a game has it (status.cpp)
extern BYTE gbInMsgMode;    // a chat message is being typed (textbox.cpp)

namespace {

// How an action is done: OWN Hyperion's, SCROLL while its key is held, CHAR by the character
// classic takes for it, COMMAND by one of classic's accelerator commands (dialog_accel).
enum Kind { OWN, SCROLL, CHAR, COMMAND };

struct Act {
  const char *pszId;     // in the file, with its number after for one of several
  const char *pszName;   // {0} the number
  const char *pszAbout;
  int nCount;
  Kind kind;
  unsigned nArg;         // the character or the first command
  unsigned aKeys[2];     // Classic's, a digit's or function key's the first
  bool bShown;           // in Settings
  const char *pszOld;    // the name the file had for it before
};

const unsigned C = PORT_KEY_CTRL, S = PORT_KEY_SHIFT, M = PORT_KEY_ALT;

const Act kActs[] = {
    {"goup", PT_("Scroll up"), PT_("Moves the map while you hold it."), 1, SCROLL, 0, {VK_UP}, true},
    {"goleft", PT_("Scroll left"), PT_("Moves the map while you hold it."), 1, SCROLL, 0, {VK_LEFT}, true},
    {"godown", PT_("Scroll down"), PT_("Moves the map while you hold it."), 1, SCROLL, 0, {VK_DOWN}, true},
    {"goright", PT_("Scroll right"), PT_("Moves the map while you hold it."), 1, SCROLL, 0, {VK_RIGHT}, true},
    {"lookarmy", PT_("Look at your selection"), PT_("Moves the view to the units you selected."), 1, COMMAND, 40036, {M | 'C', C | 'C'}, true, "centreSelected"},
    {"alert", PT_("Look at the last alert"), PT_("Moves the view to where something happened."), 1, CHAR, ' ', {VK_SPACE}, true},
    {"closer", PT_("Zoom in"), PT_("Comes one step closer."), 1, OWN, 0, {VK_F8}, true},
    {"further", PT_("Zoom out"), PT_("Goes one step further out."), 1, OWN, 0, {VK_F7}, true},
    {"zoomreset", PT_("Normal zoom"), NULL, 1, OWN, 0, {VK_F9}, false},
    {"zoomfit", PT_("Zoom to the whole map"), NULL, 1, OWN, 0, {S | VK_F9}, false},
    {"follow", PT_("Follow the selected unit"), NULL, 1, OWN, 0, {VK_F11}, false},
    {"tv", PT_("Replay TV"), NULL, 1, OWN, 0, {VK_F12}, false},
    {"army", PT_("Whole army"), PT_("Selects every fighting unit you have, wherever it is."), 1, OWN, 0, {S | VK_F12}, true},
    {"screen", PT_("All on screen"), PT_("Selects every fighting unit of yours in sight."), 1, OWN, 0, {0}, true},
    {"idle", PT_("Idle worker"), PT_("Selects the next worker with nothing to do, and looks at it."), 1, OWN, 0, {S | VK_F11}, true},
    {"kind", PT_("Next kind of unit selected"), PT_("With several kinds selected, chooses whose commands are shown."), 1, OWN, 0, {VK_TAB}, true},
    {"group", PT_("Group {0}"), PT_("Selects the group. Press it twice to look at it."), 10, CHAR, '1', {'1'}, true, "groupSelect"},
    {"set", PT_("Make group {0}"), PT_("Makes the group of the units you selected."), 10, COMMAND, 39901, {C | '1'}, true, "groupSet"},
    {"add", PT_("Add to group {0}"), NULL, 10, COMMAND, 39891, {0}, false, "groupAdd"},
    {"centre", PT_("Look at group {0}"), NULL, 10, COMMAND, 39921, {M | '1'}, false, "groupCentre"},
    {"chat", PT_("Chat"), PT_("Opens the chat line. While it is open, every key types."), 1, CHAR, '\r', {VK_RETURN}, true},
    {"menu", PT_("Menu"), PT_("Opens the game\xE2\x80\x99s menu."), 1, COMMAND, 40059, {VK_F10, M | 'M'}, true, "gameMenu"},
    {"help", PT_("Help"), PT_("Opens the game\xE2\x80\x99s help."), 1, COMMAND, 40052, {VK_F1, M | 'H'}, true},
    {"terrain", PT_("Minimap terrain on or off"), PT_("Shows or hides the ground on the minimap."), 1, OWN, 0, {C | VK_TAB}, true},
    {"viewshape", PT_("Switch 4:3 and wide view"), PT_("Changes the shape of the picture."), 1, OWN, 0, {C | VK_F5}, true},
    {"art", PT_("Switch classic and HD art"), PT_("Changes between the two sets of pictures."), 1, OWN, 0, {VK_F5}, true},
    {"debug", PT_("Debug Tools\xE2\x80\x99 overlay"), PT_("Shows or hides Debug Tools over the game."), 1, OWN, 0, {VK_F6}, true},
    {"options", PT_("Options"), NULL, 1, COMMAND, 40047, {M | 'O'}, false, "options"},
    {"save", PT_("Save game"), NULL, 1, COMMAND, 40054, {M | 'S'}, false, "save"},
    {"load", PT_("Load game"), NULL, 1, COMMAND, 40055, {M | 'L'}, false, "load"},
    {"messages", PT_("Message log"), NULL, 1, COMMAND, 40053, {C | 'R'}, false, "messageLog"},
    {"quitmission", PT_("Quit mission"), NULL, 1, COMMAND, 40045, {M | 'Q', C | 'Q'}, false, "quitMission"},
    {"quit", PT_("Exit Game"), NULL, 1, COMMAND, 40043, {M | 'X', C | 'X'}, false, "quit"},
    {"music", PT_("Music on or off"), NULL, 1, COMMAND, 40038, {C | 'M'}, false, "music"},
    {"sound", PT_("Sound on or off"), NULL, 1, COMMAND, 40039, {C | 'S'}, false, "sound"},
    {"faster", PT_("Faster game"), NULL, 1, COMMAND, 40056, {0}, false, "speedUp"},
    {"slower", PT_("Slower game"), NULL, 1, COMMAND, 40058, {0}, false, "speedDown"},
    {"place", PT_("Go to saved view {0}"), NULL, 3, COMMAND, 40063, {VK_F2}, false, "locationGo"},
    {"setplace", PT_("Save view {0}"), NULL, 3, COMMAND, 40060, {S | VK_F2}, false, "locationSet"},
};

// An action's row and its place among the row's.
const Act &ActOf(int nAct, int *pnAt = NULL)
{
  int n = 0;
  for (const Act &a : kActs) {
    if (nAct < n + a.nCount) {
      if (pnAt != NULL)
        *pnAt = nAct - n;
      return a;
    }
    n += a.nCount;
  }
  if (pnAt != NULL)
    *pnAt = 0;
  return kActs[0];
}

std::string ActId(int nAct)
{
  int n;
  const Act &a = ActOf(nAct, &n);
  return a.nCount == 1 ? std::string(a.pszId) : a.pszId + std::to_string(n + 1);
}

// Classic's keys for an action: the row's, the group's digit or the next function key.
std::vector<unsigned> ClassicKeys(int nAct)
{
  int n;
  const Act &a = ActOf(nAct, &n);
  std::vector<unsigned> v;
  for (unsigned k : a.aKeys)
    if (k != 0)
      v.push_back(n == 9 ? (k & ~0xFFu) | '0' : k + n);
  return v;
}

bool Has(const std::vector<unsigned> &v, unsigned nKey) { return std::find(v.begin(), v.end(), nKey) != v.end(); }

PortControls g_now;
bool g_bLoaded;
PortCardKeys g_cardKeys[2];  // in a game and in a replay

const char kGrid[] = "qweasdzxc";
const char kRight[] = "rtyfghvbn";

// Keys by name as the file has them; the letters, digits and function keys are their own.
struct KeyWord {
  unsigned vk;
  const char *psz;
};
const KeyWord kKeyWords[] = {
    {VK_TAB, PT_("Tab")},          {VK_RETURN, PT_("Enter")},      {VK_SPACE, PT_("Space")},
    {VK_PRIOR, PT_("Page Up")},    {VK_NEXT, PT_("Page Down")},    {VK_END, PT_("End")},
    {VK_HOME, PT_("Home")},        {VK_LEFT, PT_("Left arrow")},   {VK_UP, PT_("Up arrow")},
    {VK_RIGHT, PT_("Right arrow")}, {VK_DOWN, PT_("Down arrow")},  {VK_INSERT, PT_("Insert")},
    {VK_DELETE, PT_("Delete")},    {VK_MULTIPLY, "Num *"},         {VK_ADD, "Num +"},
    {VK_SUBTRACT, "Num -"},        {VK_DECIMAL, "Num ."},          {VK_DIVIDE, "Num /"},
    {0xBA, ";"},                   {0xBB, "="},                    {0xBC, ","},
    {0xBD, "-"},                   {0xBE, "."},                    {0xBF, "/"},
    {0xC0, "`"},                   {0xDB, "["},                    {0xDC, "\\"},
    {0xDD, "]"},                   {0xDE, "'"}};

std::string KeyText(unsigned nKey, bool bMenus)
{
  std::string s = std::string((nKey & C) ? "Ctrl+" : "") + ((nKey & S) ? "Shift+" : "") + ((nKey & M) ? "Alt+" : "");
  const unsigned vk = nKey & 0xFF;
  if (vk >= VK_F1 && vk <= VK_F12)
    return s + "F" + std::to_string(vk - VK_F1 + 1);
  if (vk >= VK_NUMPAD0 && vk <= VK_NUMPAD9)
    return s + "Num " + std::to_string(vk - VK_NUMPAD0);
  if ((vk >= '0' && vk <= '9') || (vk >= 'A' && vk <= 'Z'))
    return s + static_cast<char>(vk);
  for (const KeyWord &w : kKeyWords)
    if (w.vk == vk)
      return s + (bMenus ? PortText(w.psz) : w.psz);
  return s + "?";
}

// A key as the file has it, "Ctrl+Shift+F2"; 0 when it is none.
unsigned KeyParse(std::string s)
{
  unsigned nMods = 0;
  for (;;) {
    if (_strnicmp(s.c_str(), "Ctrl+", 5) == 0 && s.size() > 5) {
      nMods |= C;
      s = s.substr(5);
    } else if (_strnicmp(s.c_str(), "Shift+", 6) == 0 && s.size() > 6) {
      nMods |= S;
      s = s.substr(6);
    } else if (_strnicmp(s.c_str(), "Alt+", 4) == 0 && s.size() > 4) {
      nMods |= M;
      s = s.substr(4);
    } else {
      break;
    }
  }
  if (s == "+")
    s = "Num +";
  for (unsigned vk = 1; vk < 0xFF; ++vk)
    if (_stricmp(KeyText(vk, false).c_str(), s.c_str()) == 0)
      return nMods | vk;
  return 0;
}

std::string FilePath(void)
{
  const std::string folder = FrontKit::ProfileFolder();
  return folder.empty() ? std::string() : folder + "\\hotkeys.json";
}

// Hyperion's own keys as settings.json kept them before the profile did.
const struct {
  int nAct;
  const char *pszSetting;
} kOldSettings[] = {{PORT_ACT_ART, "keyArt"},         {PORT_ACT_VIEW, "keyView"},
                    {PORT_ACT_FURTHER, "keyZoomOut"}, {PORT_ACT_CLOSER, "keyZoomIn"},
                    {PORT_ACT_ZOOM_RESET, "keyZoomReset"}, {PORT_ACT_ZOOM_FIT, "keyZoomFit"},
                    {PORT_ACT_FOLLOW, "keyFollow"},   {PORT_ACT_TV, "keyTv"},
                    {PORT_ACT_DEBUG, "keyDebugView"}, {PORT_ACT_KIND, "keySubgroup"},
                    {PORT_ACT_TERRAIN, "keyTerrain"}, {PORT_ACT_IDLE, "keyIdle"},
                    {PORT_ACT_ARMY, "keyArmy"}};

// An action's keys, each taken from whichever had it.
void Give(PortControls *p, int nAct, const std::vector<unsigned> &keys)
{
  p->keys[nAct].clear();
  for (unsigned k : keys) {
    const int nOther = k != 0 ? PortControlsOf(*p, k) : nAct;
    if (nOther == nAct)
      continue;
    if (nOther >= 0) {
      std::vector<unsigned> &v = p->keys[nOther];
      v.erase(std::remove(v.begin(), v.end(), k), v.end());
    }
    p->keys[nAct].push_back(k);
  }
}

std::vector<unsigned> KeysOf(const PortJson &j)
{
  std::vector<unsigned> v;
  if (j.kind == PortJson::STRING)
    v.push_back(KeyParse(j.Str()));
  for (const PortJson &i : j.items)
    v.push_back(KeyParse(i.Str()));
  return v;
}

// The names the file had before "binds": an accelerator's or a group's, its number the digit.
int ActOfOld(const std::string &name)
{
  for (int i = 0; i < PORT_ACTS; ++i) {
    int n;
    const Act &a = ActOf(i, &n);
    const char *psz = a.pszOld != NULL ? a.pszOld : a.pszId;
    if (name == (a.nCount == 1 ? std::string(psz) : psz + std::to_string(n == 9 ? 0 : n + 1)))
      return i;
  }
  return -1;
}

void Read(PortControls *p)
{
  const std::string path = FilePath();
  FILE *f = NULL;
  PortJson j;
  if (!path.empty() && fopen_s(&f, path.c_str(), "rb") == 0 && f != NULL) {
    std::string text;
    char buf[4096];
    size_t n;
    while ((n = fread(buf, 1, sizeof buf, f)) > 0)
      text.append(buf, n);
    fclose(f);
    PortJsonParse(text.c_str(), &j);
  }
  const std::string scheme = j["scheme"].Str(), layout = j["layout"].Str();
  *p = PortControlsReady(scheme == "wasd" ? PORT_SCHEME_WASD
                         : scheme == "grid" || (scheme.empty() && layout == "grid") ? PORT_SCHEME_GRID
                                                                                    : PORT_SCHEME_CLASSIC);
  if (!layout.empty())
    p->nLayout = layout == "grid" ? PORT_CARD_GRID : layout == "right" ? PORT_CARD_RIGHT : PORT_CARD_LETTERS;
  if (j["fast"].kind == PortJson::BOOL)
    p->bFast = j["fast"].b;
  for (const auto &m : j["card"].members) {
    const std::string value = m.second.Str();
    if (atoi(m.first.c_str()) > 0 && value.size() == 1)
      p->card[static_cast<unsigned>(atoi(m.first.c_str()))] =
          static_cast<char>(tolower(static_cast<unsigned char>(value[0])));
  }
  if (j["binds"].kind == PortJson::OBJECT) {
    for (const auto &m : j["binds"].members)
      for (int i = 0; i < PORT_ACTS; ++i)
        if (ActId(i) == m.first)
          Give(p, i, KeysOf(m.second));
    return;
  }
  // as it was kept before
  for (const auto &o : kOldSettings) {
    double d = 0.0;
    if (PortSettingNumber("hyperion", o.pszSetting, &d) && d > 0.0)
      Give(p, o.nAct, {static_cast<unsigned>(d)});
  }
  for (const char *pszPart : {"accel", "keys"})
    for (const auto &m : j[pszPart].members) {
      const int nAct = ActOfOld(m.first);
      if (nAct >= 0)
        Give(p, nAct, KeysOf(m.second));
    }
}

// The whole file: the scheme, what it differs in from the ready-made one, and the card.
void Write(const PortControls &c)
{
  const std::string path = FilePath();
  FILE *f = NULL;
  if (path.empty() || fopen_s(&f, path.c_str(), "wb") != 0 || f == NULL)
    return;
  static const char *const kSchemes[] = {"classic", "grid", "wasd"};
  static const char *const kLayouts[] = {"classic", "grid", "right"};
  std::string t = std::string("{\r\n  \"scheme\": \"") + kSchemes[c.nScheme] + "\",\r\n  \"layout\": \"" +
                  kLayouts[c.nLayout] + "\",\r\n  \"fast\": " + (c.bFast ? "true" : "false");
  std::string part;
  for (const auto &kv : c.card)
    part += (part.empty() ? "" : ",") + std::string("\r\n    \"") + std::to_string(kv.first) + "\": \"" + kv.second + "\"";
  if (!part.empty())
    t += ",\r\n  \"card\": {" + part + "\r\n  }";
  part.clear();
  const PortControls ready = PortControlsReady(c.nScheme);
  for (int i = 0; i < PORT_ACTS; ++i) {
    if (c.keys[i] == ready.keys[i])
      continue;
    std::string keys;
    for (unsigned k : c.keys[i])
      keys += (keys.empty() ? "" : ", ") + PortJsonQuote(KeyText(k, false));
    part += (part.empty() ? "" : ",") + std::string("\r\n    \"") + ActId(i) + "\": [" + keys + "]";
  }
  t += ",\r\n  \"binds\": {" + part + (part.empty() ? "}" : "\r\n  }") + "\r\n}\r\n";
  fwrite(t.data(), 1, t.size(), f);
  fclose(f);
}

bool IsFKey(unsigned nKey) { return (nKey & 0xFF) >= VK_F1 && (nKey & 0xFF) <= VK_F12; }

bool IsLetter(unsigned nKey) { return (nKey & 0xFF) >= 'A' && (nKey & 0xFF) <= 'Z'; }

const int kScrolls[] = {PORT_ACT_UP, PORT_ACT_LEFT, PORT_ACT_DOWN, PORT_ACT_RIGHT};

// Whether a letter, lower case, moves the map; and whether it does anything of its own.
bool MovesMap(const PortControls &c, char ch)
{
  for (int a : kScrolls)
    if (Has(c.keys[a], static_cast<unsigned>(toupper(static_cast<unsigned char>(ch)))))
      return true;
  return false;
}

bool Taken(const PortControls &c, char ch)
{
  return PortControlsOf(c, static_cast<unsigned>(toupper(static_cast<unsigned char>(ch)))) >= 0;
}

}  // namespace

bool PortControls::operator==(const PortControls &o) const
{
  if (nScheme != o.nScheme || nLayout != o.nLayout || bFast != o.bFast || card != o.card)
    return false;
  for (int i = 0; i < PORT_ACTS; ++i)
    if (keys[i] != o.keys[i])
      return false;
  return true;
}

PortControls PortControlsReady(int nScheme)
{
  PortControls c;
  c.nScheme = nScheme;
  for (int i = 0; i < PORT_ACTS; ++i)
    c.keys[i] = ClassicKeys(i);
  if (nScheme == PORT_SCHEME_GRID)
    c.nLayout = PORT_CARD_GRID;
  if (nScheme == PORT_SCHEME_WASD) {
    c.nLayout = PORT_CARD_RIGHT;
    c.bFast = true;
    PortControlsWasdSet(&c, true, NULL);
    c.keys[PORT_ACT_IDLE].push_back('Q');
    c.keys[PORT_ACT_ARMY].push_back('E');
    c.keys[PORT_ACT_SCREEN].push_back(PORT_KEY_CTRL | 'A');
  }
  return c;
}

const PortControls &PortControlsNow(void)
{
  if (!g_bLoaded)
    PortControlsLoad();
  return g_now;
}

static void Use(void)
{
  g_bLoaded = true;
  PortCardsRead();
  for (int r = 0; r < 2; ++r)
    g_cardKeys[r].Make(g_now, r == 1);
}

void PortControlsLoad(void)
{
  Read(&g_now);
  Use();
}

void PortControlsSet(const PortControls &c)
{
  g_now = c;
  Write(c);
  Use();
  if (gwGameMode == 3)
    accel_apply_profile();
}

int PortControlsOf(const PortControls &c, unsigned nKey)
{
  for (int i = 0; i < PORT_ACTS; ++i)
    if (Has(c.keys[i], nKey))
      return i;
  return -1;
}

std::string PortActName(int nAct)
{
  int n;
  const Act &a = ActOf(nAct, &n);
  return a.nCount == 1 ? std::string(PortText(a.pszName)) : PortTextF(a.pszName, {std::to_string(n + 1)});
}

std::string PortActAbout(int nAct)
{
  const Act &a = ActOf(nAct);
  return a.pszAbout != NULL ? PortText(a.pszAbout) : "";
}

bool PortActShown(int nAct) { return ActOf(nAct).bShown; }

bool PortControlsWasd(const PortControls &c)
{
  return Has(c.keys[PORT_ACT_UP], 'W') && Has(c.keys[PORT_ACT_LEFT], 'A') && Has(c.keys[PORT_ACT_DOWN], 'S') &&
         Has(c.keys[PORT_ACT_RIGHT], 'D');
}

void PortControlsWasdSet(PortControls *p, bool bOn, std::vector<int> *pLost)
{
  static const char kKeys[] = "WASD";
  for (int i = 0; i < 4; ++i) {
    const unsigned k = static_cast<unsigned char>(kKeys[i]);
    const int nHas = PortControlsOf(*p, k);
    if (nHas >= 0) {
      std::vector<unsigned> &v = p->keys[nHas];
      v.erase(std::remove(v.begin(), v.end(), k), v.end());
      if (bOn && nHas != kScrolls[i] && pLost != NULL)
        pLost->push_back(nHas);
    }
    if (bOn) {
      // beside the arrow, in place of a second key it had
      std::vector<unsigned> &v = p->keys[kScrolls[i]];
      if (v.size() >= 2)
        v.resize(1);
      v.push_back(k);
    }
  }
}

int PortControlsLayout(const PortControls &c)
{
  if (c.nLayout == PORT_CARD_GRID)
    for (const char *p = kGrid; *p != 0; ++p)
      if (MovesMap(c, *p))
        return PORT_CARD_RIGHT;
  return c.nLayout;
}

// ---------------------------------------------------------------------------
// The command cards.

namespace {

std::vector<PortCard> g_cards;
std::vector<PortCommand> g_commands;
void *g_pOwnStrs;  // stat_txt.tbl for the menus, where no game has it

const char *StatStr(unsigned nStr)
{
  if (sgpStatStrs != NULL)
    return status_get_str(static_cast<WORD>(nStr));
  if (g_pOwnStrs == NULL)
    g_pOwnStrs = reinterpret_cast<void *>(str_load_table(reinterpret_cast<intptr_t>("rez\\stat_txt.tbl"),
                                                         reinterpret_cast<intptr_t>(&load_game_data),
                                                         reinterpret_cast<intptr_t>(__FILE__), __LINE__));
  return g_pOwnStrs != NULL ? reinterpret_cast<const char *>(str_get_string(g_pOwnStrs, static_cast<WORD>(nStr))) : "";
}

// A string's first line without the marks of its colours.
std::string Plain(const char *psz)
{
  std::string s;
  for (; psz != NULL && *psz != '\0' && *psz != '\n'; ++psz)
    if (static_cast<unsigned char>(*psz) >= 0x20)
      s += *psz;
  return PortJsonUtf8(s);
}

}  // namespace

std::string PortStatText(unsigned nStr) { return Plain(StatStr(nStr)); }

const std::vector<PortCard> &PortCards(void) { return g_cards; }

const std::vector<PortCommand> &PortCommands(void) { return g_commands; }

// Two strings are one command where they stand in one place of one card with one letter (Cloak and
// Decloak) or have one name and one letter (the two races' Build Structure).
void PortCardsRead(void)
{
  g_cards.clear();
  g_commands.clear();
  if (g_pOwnStrs != NULL) {
    mem_free(g_pOwnStrs, __FILE__, __LINE__);  // the language may have changed
    g_pOwnStrs = NULL;
  }
  std::map<unsigned, int> command;
  const auto Merge = [&](unsigned nA, unsigned nB) {
    const int a = command[nA], b = command[nB];
    if (a == b)
      return;
    for (auto &kv : command)
      if (kv.second == b)
        kv.second = a;
  };
  std::map<std::pair<std::string, char>, unsigned> byName;
  int nButtons = 0;
  for (int nCard = 0;; ++nCard) {
    const statcmd_btn_t *pBtns = NULL;
    int nCount = 0;
    if (!StatcmdCardButtons(nCard, &pBtns, &nCount))
      break;
    PortCard card = {nCard};
    for (int i = 0; pBtns != NULL && i < nCount; ++i) {
      const unsigned nStr = pBtns[i].wStatusStrId;
      const char *psz = nStr != 0 ? StatStr(nStr) : NULL;
      if (psz == NULL || psz[0] == '\0' || pBtns[i].wMinIndex < 1 || pBtns[i].wMinIndex > 9)
        continue;
      const char cOwn = static_cast<char>(tolower(static_cast<unsigned char>(psz[0])));
      card.buttons.push_back({pBtns[i].wMinIndex, nStr, cOwn, 0});
      if (command.find(nStr) == command.end())
        command[nStr] = nButtons++;
      const auto name = std::make_pair(Plain(psz + 2), cOwn);
      const auto had = byName.find(name);
      if (had == byName.end())
        byName[name] = nStr;
      else
        Merge(had->second, nStr);
      for (const PortCardButton &b : card.buttons)
        if (b.nSlot == pBtns[i].wMinIndex && b.cOwn == cOwn)
          Merge(b.nStr, nStr);
    }
    if (!card.buttons.empty())
      g_cards.push_back(card);
  }
  // numbered as the cards first show them
  std::map<int, int> number;
  for (PortCard &card : g_cards)
    for (PortCardButton &b : card.buttons) {
      const auto at = number.insert({command[b.nStr], static_cast<int>(g_commands.size())});
      if (at.second)
        g_commands.push_back({Plain(StatStr(b.nStr) + 2), {}});
      b.nCommand = at.first->second;
      std::vector<unsigned> &strs = g_commands[b.nCommand].strs;
      if (std::find(strs.begin(), strs.end(), b.nStr) == strs.end())
        strs.push_back(b.nStr);
    }
}

char PortCardKeys::Key(unsigned nStr, int nSlot, char cOwn) const
{
  const auto m = moved.find(nStr);
  if (m != moved.end())
    return m->second;
  const auto o = own.find(nStr);
  if (o != own.end())
    return o->second;
  // a button whose key is no letter keeps it: Cancel's Escape
  if (nLayout != PORT_CARD_LETTERS && nSlot >= 1 && nSlot <= 9 && isalnum(static_cast<unsigned char>(cOwn)))
    return (nLayout == PORT_CARD_GRID ? kGrid : kRight)[nSlot - 1];
  return cOwn;
}

char PortCardFreeKey(const PortControls &c, const PortCardKeys &keys, int nCommand)
{
  std::string taken;
  int nSlot = 0;
  for (const PortCard &card : g_cards) {
    bool bHere = false;
    for (const PortCardButton &b : card.buttons)
      if (b.nCommand == nCommand) {
        bHere = true;
        nSlot = nSlot == 0 ? b.nSlot : nSlot;
      }
    for (const PortCardButton &b : card.buttons)
      if (bHere && b.nCommand != nCommand)
        taken += keys.Key(b.nStr, b.nSlot, b.cOwn);
  }
  // the key of its place beside W A S D first
  std::string order = nSlot > 0 ? std::string(1, kRight[nSlot - 1]) : std::string();
  order += "rtyfghvbnqezxcujikolpmwasd";
  for (char ch : order)
    if (taken.find(ch) == std::string::npos && !Taken(c, ch))
      return ch;
  return 0;
}

void PortCardKeys::Make(const PortControls &c, bool bReplay)
{
  // a replay's card goes by the letters, as its buttons are not where a unit's are
  nLayout = bReplay ? PORT_CARD_LETTERS : PortControlsLayout(c);
  own = c.card;
  moved.clear();
  // Attack first, the command given most, then the commands as the cards show them
  std::vector<int> order;
  for (const PortCard &card : g_cards)
    for (const PortCardButton &b : card.buttons)
      if (MovesMap(c, Key(b.nStr, b.nSlot, b.cOwn)) && std::find(order.begin(), order.end(), b.nCommand) == order.end())
        order.insert(b.nStr == 666 ? order.begin() : order.end(), b.nCommand);
  for (int n : order)
    if (const char ch = PortCardFreeKey(c, *this, n))
      for (unsigned nStr : g_commands[n].strs)
        moved[nStr] = ch;
}

const PortCardKeys &PortCardKeysNow(void)
{
  if (!g_bLoaded)
    PortControlsLoad();
  return g_cardKeys[gPlayback ? 1 : 0];
}

// ---------------------------------------------------------------------------
// The keys, in a game.

namespace {

bool g_abMoving[256];  // the keys down that move the map
bool g_bEat;           // the key just taken has its character still to come

// The action of a key held with its modifiers; the map's and the chat's keys whatever is held
// with them, a letter's with Shift, which queues orders, and the selection's with Shift.
int Held(unsigned nKey)
{
  int nAct = PortControlsOf(g_now, nKey);
  if (nAct >= 0)
    return nAct;
  if ((nKey & (C | M)) == 0 && (nKey & S) != 0) {
    nAct = PortControlsOf(g_now, nKey & ~S);
    if (nAct >= 0 && (IsLetter(nKey) || nAct == PORT_ACT_KIND || nAct == PORT_ACT_ALERT))
      return nAct;
  }
  if ((nKey & S) != 0 && Has(g_now.keys[PORT_ACT_TERRAIN], nKey & ~S))
    return PORT_ACT_TERRAIN;
  nAct = PortControlsOf(g_now, nKey & 0xFF);
  return nAct >= 0 && (nAct <= PORT_ACT_RIGHT || nAct == PORT_ACT_CHAT) ? nAct : -1;
}

// Whether classic's own code does the action by this key.
bool ClassicDoes(int nAct, unsigned nKey)
{
  const Kind kind = ActOf(nAct).kind;
  if (kind == OWN)
    return false;
  const std::vector<unsigned> v = ClassicKeys(nAct);
  return Has(v, nKey) || ((kind == SCROLL || nAct == PORT_ACT_CHAT) && Has(v, nKey & 0xFF));
}

void Do(void *hWnd, int nAct, bool bRepeat, bool bShift)
{
  int n;
  const Act &a = ActOf(nAct, &n);
  if (a.kind == COMMAND) {
    if (!bRepeat)
      WinMsgSend(hWnd, WM_COMMAND, (a.nArg + n) | (1u << 16), 0);
    return;
  }
  if (a.kind == CHAR) {
    if (!bRepeat)
      EventGameChar(static_cast<WORD>(n == 9 ? '0' : a.nArg + n));
    return;
  }
  // the zoom goes on while its key is held, the rest do not
  if (nAct == PORT_ACT_CLOSER || nAct == PORT_ACT_FURTHER) {
    PortViewZoomKey(nAct == PORT_ACT_FURTHER ? 1 : -1);
    return;
  }
  if (bRepeat)
    return;
  const char *pszWhy = NULL;
  switch (nAct) {
    case PORT_ACT_ZOOM_RESET: PortViewZoomReset(); break;
    case PORT_ACT_ZOOM_FIT: PortViewZoomFit(); break;
    case PORT_ACT_FOLLOW: PortFollowToggle(); break;
    case PORT_ACT_TV:
      if (gPlayback)
        PortTvToggle();
      break;
    case PORT_ACT_ARMY: PortHudPressButton(PORT_HUD_BTN_ARMY, &pszWhy); break;
    case PORT_ACT_IDLE: PortHudPressButton(PORT_HUD_BTN_IDLE, &pszWhy); break;
    case PORT_ACT_SCREEN: PortHudSelectScreen(); break;
    case PORT_ACT_KIND: SelectionSubgroupStep(bShift ? -1 : 1); break;
    case PORT_ACT_TERRAIN: PortMinimapTerrainKey(); break;
    case PORT_ACT_VIEW: PortViewToggle(); break;
    case PORT_ACT_ART: PortGpuHdToggle(); break;
    case PORT_ACT_DEBUG: PortDebugViewCycle(); break;
  }
}

}  // namespace

void PortControlsDo(void *hWnd, int nAct) { Do(hWnd, nAct, false, false); }

bool PortControlsMsg(void *hWnd, unsigned uMsg, unsigned long long wParam, long long lParam, bool bFree)
{
  if (gwGameMode != 3) {
    g_bEat = false;
    return false;
  }
  if (uMsg == WM_CHAR || uMsg == WM_SYSCHAR) {
    const bool bEat = g_bEat;
    g_bEat = false;
    return bEat;
  }
  const unsigned vk = static_cast<unsigned>(wParam & 0xFF);
  const bool bDown = uMsg == WM_KEYDOWN || uMsg == WM_SYSKEYDOWN;
  if (!bDown && uMsg != WM_KEYUP && uMsg != WM_SYSKEYUP)
    return false;
  g_abMoving[vk] = false;
  if (!bDown)
    return false;
  g_bEat = false;
  if (vk == VK_SHIFT || vk == VK_CONTROL || vk == VK_MENU || vk == VK_ESCAPE)
    return false;
  if (!g_bLoaded)
    PortControlsLoad();
  const unsigned nKey = PortHotkeyHeld(vk);
  const int nAct = Held(nKey);
  // what makes no character may be taken from a dialog, as these keys always were
  const bool bPlain = IsFKey(nKey) || vk == VK_TAB;
  if (nAct < 0) {
    // classic's key for an action that has others now; over the chat line, one that types nothing
    if (!bFree && !(gbInMsgMode && IsFKey(nKey)))
      return false;
    for (int i = 0; i < PORT_ACTS; ++i)
      if (ClassicDoes(i, nKey) && !Has(g_now.keys[i], nKey) && !Has(g_now.keys[i], nKey & 0xFF)) {
        g_bEat = !IsFKey(nKey);
        return true;
      }
    return false;
  }
  if (ClassicDoes(nAct, nKey))
    return false;
  const Kind kind = ActOf(nAct).kind;
  if (!bFree) {
    const bool bSelects = nAct == PORT_ACT_ARMY || nAct == PORT_ACT_IDLE || nAct == PORT_ACT_SCREEN ||
                          nAct == PORT_ACT_KIND || nAct == PORT_ACT_TERRAIN;
    if (!bPlain || kind != OWN || (bSelects && gbInMsgMode))
      return false;
  }
  if ((nAct == PORT_ACT_KIND && !SelectionWide()) || (nAct == PORT_ACT_DEBUG && !PortDebugViewAvailable()))
    return false;
  g_bEat = !IsFKey(nKey);
  if (kind == SCROLL)
    g_abMoving[vk] = true;
  else
    Do(hWnd, nAct, (lParam & 0x40000000) != 0, (nKey & S) != 0);
  return true;
}

void PortControlsScroll(int *pnX, int *pnY)
{
  *pnX = *pnY = 0;
  static const int kX[] = {0, -1, 0, 1}, kY[] = {-1, 0, 1, 0};
  for (int i = 0; i < 4; ++i)
    for (unsigned k : g_now.keys[kScrolls[i]])
      if (g_abMoving[k & 0xFF] && WinMsgKeyState(static_cast<int>(k & 0xFF)) < 0) {
        *pnX += kX[i];
        *pnY += kY[i];
        break;
      }
}

bool PortControlsFast(void) { return g_now.bFast && WinMsgKeyState(VK_SHIFT) < 0; }

std::string PortKeyName(unsigned nKey) { return KeyText(nKey, true); }
