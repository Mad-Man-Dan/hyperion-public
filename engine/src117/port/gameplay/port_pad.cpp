// port_pad.cpp -- a controller (port_pad.h). It moves the window's own pointer and presses the
// mouse's buttons, and does the rest by the actions the keyboard has (port_controls.cpp), so
// every menu, dialog and HUD works with it and a game records the commands it always did.
//
// The buttons are read as the window is pumped, which may be while a game frame runs on another
// thread: what a press does is posted, and done with the window's other messages.
#include <windows.h>
#include <math.h>
#include <stdio.h>
#include <string.h>
#include <algorithm>
#include <SDL3/SDL.h>
#include "oc_data.h"
#include "port_pad.h"
#include "port_controls.h"
#include "port_touch.h"
#include "../front/port_front.h"       // PortFrontActive
#include "../front/port_frontscreens.h"  // ProfileFolder
#include "../front/port_text.h"
#include "../hud/port_hudpad.h"
#include "../hud/port_low.h"
#include "../platform/port_json.h"
#include "../platform/port_winmsg.h"
#include "../render/port_present.h"
#include "../render/port_view.h"
#include "../tools/port_control.h"
#include "../../h/CUnitGUI.h"     // unit_gui_reset
#include "../../h/event_Win.h"    // EventKeysFree
#include "../../h/statbtn.h"      // target_is_on, placebox_is_on
#include "../../gen/globals117.h"
#include "../platform/port_globals117.h"

void __fastcall order_attack(WORD, BYTE);  // order.cpp

namespace {

// ---------------------------------------------------------------------------
// The actions and the schemes.

// How an action goes: at once, at the pointer, from the press to the release, or on while held.
enum Kind { NOW, POINT, DRAG, HELD };

struct Act {
  const char *pszId;  // in the file, with its number after for one of several
  const char *pszName;
  const char *pszAbout;
  int nCount;
  Kind kind;
  int nKey;  // the keyboard's action that does it (PORT_ACT_*), or -1
};

const Act kActs[] = {
    {"none", PT_("Nothing"), PT_("Does nothing."), 1, NOW, -1},
    {"choose", PT_("Select"), PT_("Selects the unit or building there, or picks the place an order waits for."), 1, POINT, -1},
    {"addone", PT_("Add or take out"), PT_("Adds that unit to your selection, or takes it out."), 1, POINT, -1},
    {"type", PT_("All of that type"), PT_("Selects every unit of that type on the screen."), 1, POINT, -1},
    {"box", PT_("Draw a box"), PT_("Hold it and move: selects your units in the box."), 1, DRAG, -1},
    {"sweep", PT_("Paint over units"), PT_("Hold it and move: selects every unit you pass over."), 1, DRAG, -1},
    {"army", PT_("Whole army"), PT_("Selects every fighting unit you have, wherever it is."), 1, NOW, PORT_ACT_ARMY},
    {"screen", PT_("All on screen"), PT_("Selects every fighting unit of yours in sight."), 1, NOW, PORT_ACT_SCREEN},
    {"idle", PT_("Idle worker"), PT_("Selects the next worker with nothing to do, and looks at it."), 1, NOW, PORT_ACT_IDLE},
    {"kind", PT_("Next kind selected"), PT_("With several kinds selected, chooses whose commands are shown."), 1, NOW, PORT_ACT_KIND},
    {"clear", PT_("Select nothing"), PT_("Lets go of your selection."), 1, NOW, -1},
    {"order", PT_("Send them"), PT_("The usual order: attack an enemy, gather, or go there."), 1, POINT, -1},
    {"move", PT_("Move"), PT_("They go there and ignore enemies."), 1, POINT, -1},
    {"amove", PT_("Attack-move"), PT_("They go there and fight what they meet."), 1, POINT, -1},
    {"attackbox", PT_("Attack Box"), PT_("Hold it and move: they attack everything in the red box. Needs Group attack, under Mouse."), 1, DRAG, -1},
    {"wheel", PT_("Order wheel"), PT_("Hold it, push a stick to an order and let go: it is given where the pointer is. The Select button gives it too, and the wheel stays for more while you hold."), 1, DRAG, -1},
    {"stop", PT_("Stop"), PT_("They stand still."), 1, NOW, -1},
    {"hold", PT_("Hold position"), PT_("They stay and shoot what comes near."), 1, NOW, -1},
    {"patrol", PT_("Patrol"), PT_("They walk back and forth between here and there."), 1, POINT, -1},
    {"ability", PT_("Special ability"), PT_("The first ability of the units shown, or what a building makes first."), 1, NOW, -1},
    {"queue", PT_("One after another"), PT_("While you hold it, orders wait for the last one and selecting adds, as Shift does."), 1, HELD, -1},
    {"cardprev", PT_("Command panel: left"), PT_("Moves the light on the command buttons."), 1, NOW, -1},
    {"cardnext", PT_("Command panel: right"), PT_("Moves the light on the command buttons."), 1, NOW, -1},
    {"cardup", PT_("Command panel: up"), PT_("Moves the light on the command buttons."), 1, NOW, -1},
    {"carddown", PT_("Command panel: down"), PT_("Moves the light on the command buttons."), 1, NOW, -1},
    {"cardgive", PT_("Give the lit order"), PT_("Gives the order that is lit, where the pointer is."), 1, POINT, -1},
    {"cancel", PT_("Cancel"), PT_("Drops the order being aimed. With none, lets go of your selection."), 1, NOW, -1},
    {"closer", PT_("Zoom in"), PT_("Comes one step closer."), 1, NOW, PORT_ACT_CLOSER},
    {"further", PT_("Zoom out"), PT_("Goes one step further out."), 1, NOW, PORT_ACT_FURTHER},
    {"lookarmy", PT_("Look at your selection"), PT_("Moves the view to the units you selected."), 1, NOW, PORT_ACT_LOOK},
    {"base", PT_("Look at your base"), PT_("Moves the view to your base, and to the next one when pressed again."), 1, NOW, -1},
    {"alert", PT_("Look at the last alert"), PT_("Moves the view to where something happened."), 1, NOW, PORT_ACT_ALERT},
    {"group", PT_("Group {0}"), PT_("Selects the group, or makes it of your selection when it is empty. Press it twice to look at it."), 10, NOW, -1},
    {"set", PT_("Make group {0}"), PT_("Makes the group of the units you selected."), 10, NOW, -1},
    {"menu", PT_("Menu"), PT_("Opens the game\xE2\x80\x99s menu."), 1, NOW, PORT_ACT_MENU},
    {"help", PT_("Show the controls"), PT_("Lists what every button does."), 1, NOW, -1},
    {"terrain", PT_("Minimap terrain on or off"), PT_("Shows or hides the ground on the minimap."), 1, NOW, PORT_ACT_TERRAIN},
    {"viewshape", PT_("Switch 4:3 and wide view"), PT_("Changes the shape of the picture."), 1, NOW, PORT_ACT_VIEW},
    {"lownext", PT_("Lower screen: next page"), PT_("Turns the lower screen to its next page."), 1, NOW, -1},
    {"lowprev", PT_("Lower screen: page before"), PT_("Turns the lower screen back a page."), 1, NOW, -1},
    {"chat", PT_("Chat"), PT_("Opens the chat line. While it is open, every key types."), 1, NOW, PORT_ACT_CHAT},
};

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

int ActByName(const std::string &s)
{
  for (int i = 0; i < PAD_ACTS; ++i)
    if (ActId(i) == s)
      return i;
  return -1;
}

const char *const kButtonIds[PAD_BUTTONS] = {"south", "east", "west", "north", "up", "down", "left", "right",
                                             "lb", "rb", "lt", "rt", "l3", "r3", "select", "start"};
const char *const kStickIds[PAD_STICKS] = {"ls", "rs"};
const char *const kHowIds[PAD_HOWS] = {"press", "hold", "twice"};
const char *const kUseIds[PAD_STICK_USES] = {"none", "pointer", "aim", "map"};
const char *const kSchemeIds[PAD_SCHEMES] = {"onejob", "panel", "mouse"};
const char *const kNamesIds[PAD_NAMES] = {"auto", "xbox", "nintendo", "playstation"};

template <int N>
int IndexOf(const char *const (&a)[N], const std::string &s, int nElse)
{
  for (int i = 0; i < N; ++i)
    if (s == a[i])
      return i;
  return nElse;
}

const int G = PAD_ACT_GROUP, T = PAD_ACT_SET;

const PortPadRule kOneJob[] = {
    {PAD_SOUTH, PAD_PRESS, -1, PAD_ACT_CHOOSE}, {PAD_SOUTH, PAD_TWICE, -1, PAD_ACT_TYPE},
    {PAD_SOUTH, PAD_HOLD, -1, PAD_ACT_SWEEP},   {PAD_EAST, PAD_PRESS, -1, PAD_ACT_CANCEL},
    {PAD_WEST, PAD_PRESS, -1, PAD_ACT_ORDER},   {PAD_NORTH, PAD_PRESS, -1, PAD_ACT_ATTACK},
    {PAD_UP, PAD_PRESS, -1, PAD_ACT_ALERT},     {PAD_DOWN, PAD_PRESS, -1, PAD_ACT_BASE},
    {PAD_LEFT, PAD_PRESS, -1, PAD_ACT_IDLE},    {PAD_RIGHT, PAD_PRESS, -1, PAD_ACT_KIND},
    {PAD_LB, PAD_PRESS, -1, PAD_ACT_ARMY},      {PAD_RB, PAD_PRESS, -1, PAD_ACT_SCREEN},
    {PAD_LT, PAD_PRESS, -1, PAD_ACT_QUEUE},     {PAD_RT, PAD_PRESS, -1, PAD_ACT_WHEEL},
    {PAD_L3, PAD_PRESS, -1, PAD_ACT_LOOK},      {PAD_R3, PAD_PRESS, -1, PAD_ACT_CLOSER},
    {PAD_SELECT, PAD_PRESS, -1, PAD_ACT_HELP},  {PAD_START, PAD_PRESS, -1, PAD_ACT_MENU},
    {PAD_UP, PAD_PRESS, PAD_LT, G},             {PAD_RIGHT, PAD_PRESS, PAD_LT, G + 1},
    {PAD_DOWN, PAD_PRESS, PAD_LT, G + 2},       {PAD_LEFT, PAD_PRESS, PAD_LT, G + 3}};

const PortPadRule kPanel[] = {
    {PAD_SOUTH, PAD_PRESS, -1, PAD_ACT_CHOOSE}, {PAD_SOUTH, PAD_TWICE, -1, PAD_ACT_TYPE},
    {PAD_SOUTH, PAD_HOLD, -1, PAD_ACT_SWEEP},   {PAD_EAST, PAD_PRESS, -1, PAD_ACT_ORDER},
    {PAD_WEST, PAD_PRESS, -1, PAD_ACT_CARDGIVE}, {PAD_NORTH, PAD_PRESS, -1, PAD_ACT_ARMY},
    {PAD_UP, PAD_PRESS, -1, PAD_ACT_CARDUP},    {PAD_DOWN, PAD_PRESS, -1, PAD_ACT_CARDDOWN},
    {PAD_LEFT, PAD_PRESS, -1, PAD_ACT_CARDPREV}, {PAD_RIGHT, PAD_PRESS, -1, PAD_ACT_CARDNEXT},
    {PAD_LB, PAD_PRESS, -1, PAD_ACT_QUEUE},     {PAD_RB, PAD_PRESS, -1, PAD_ACT_KIND},
    {PAD_LT, PAD_PRESS, -1, G},                 {PAD_RT, PAD_PRESS, -1, G + 1},
    {PAD_LT, PAD_HOLD, -1, T},                  {PAD_RT, PAD_HOLD, -1, T + 1},
    {PAD_L3, PAD_PRESS, -1, PAD_ACT_CANCEL},    {PAD_R3, PAD_PRESS, -1, PAD_ACT_ALERT},
    {PAD_SELECT, PAD_PRESS, -1, PAD_ACT_HELP},  {PAD_START, PAD_PRESS, -1, PAD_ACT_MENU}};

const PortPadRule kMouse[] = {
    {PAD_SOUTH, PAD_PRESS, -1, PAD_ACT_CHOOSE}, {PAD_SOUTH, PAD_TWICE, -1, PAD_ACT_TYPE},
    {PAD_SOUTH, PAD_HOLD, -1, PAD_ACT_BOX},     {PAD_EAST, PAD_PRESS, -1, PAD_ACT_ORDER},
    {PAD_WEST, PAD_PRESS, -1, PAD_ACT_ATTACK},  {PAD_NORTH, PAD_PRESS, -1, PAD_ACT_WHEEL},
    {PAD_UP, PAD_PRESS, -1, G},                 {PAD_RIGHT, PAD_PRESS, -1, G + 1},
    {PAD_DOWN, PAD_PRESS, -1, G + 2},           {PAD_LEFT, PAD_PRESS, -1, G + 3},
    {PAD_UP, PAD_HOLD, -1, T},                  {PAD_RIGHT, PAD_HOLD, -1, T + 1},
    {PAD_DOWN, PAD_HOLD, -1, T + 2},            {PAD_LEFT, PAD_HOLD, -1, T + 3},
    {PAD_LB, PAD_PRESS, -1, PAD_ACT_QUEUE},     {PAD_RB, PAD_PRESS, -1, PAD_ACT_ABILITY},
    {PAD_LT, PAD_PRESS, -1, PAD_ACT_IDLE},      {PAD_RT, PAD_PRESS, -1, PAD_ACT_ARMY},
    {PAD_L3, PAD_PRESS, -1, PAD_ACT_CANCEL},    {PAD_R3, PAD_PRESS, -1, PAD_ACT_ALERT},
    {PAD_SELECT, PAD_PRESS, -1, PAD_ACT_HELP},  {PAD_START, PAD_PRESS, -1, PAD_ACT_MENU}};

const char *const kMenuIds[PAD_MENUS] = {"press", "back", "main", "second", "tabbefore",
                                        "tabafter", "pagebefore", "pageafter", "profile", "menu"};

PortPadScheme g_now;
PortPadMenus g_menus;
bool g_bLoaded;
unsigned g_nSet;  // g_now's changes

std::string FilePath(void)
{
  const std::string folder = FrontKit::ProfileFolder();
  return folder.empty() ? std::string() : folder + "\\controller.json";
}

void Read(PortPadScheme *p, PortPadMenus *pMenus)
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
  // every one has a button and no two the same, or they are as they began
  *pMenus = PortPadMenus();
  const PortJson &menus = j["menus"];
  unsigned nSeen = 0;
  int nGood = 0;
  PortPadMenus read;
  for (int i = 0; i < PAD_MENUS; ++i) {
    const int n = IndexOf(kButtonIds, menus[kMenuIds[i]].Str(), -1);
    if (n < 0 || (nSeen >> n & 1) != 0)
      break;
    nSeen |= 1u << n;
    read.anButton[i] = n;
    ++nGood;
  }
  if (nGood == PAD_MENUS)
    *pMenus = read;
  if (menus["on"].kind == PortJson::BOOL)
    pMenus->bOn = menus["on"].b;
  *p = PortPadReady(IndexOf(kSchemeIds, j["scheme"].Str(), PAD_SCHEME_ONEJOB));
  p->nNames = IndexOf(kNamesIds, j["names"].Str(), PAD_NAMES_AUTO);
  for (int i = 0; i < PAD_STICKS; ++i)
    p->anStick[i] = IndexOf(kUseIds, j["sticks"][kStickIds[i]].Str(), p->anStick[i]);
  for (int i = 0; i < PAD_FEELS; ++i) {
    const PortPadFeel &r = kPortPadFeels[i];
    p->afFeel[i] = SDL_clamp(static_cast<float>(j["feel"][r.pszId].Num(p->afFeel[i])), r.fLeast, r.fMost);
  }
  if (j["buttons"].kind != PortJson::ARRAY)
    return;
  p->rules.clear();
  for (const PortJson &r : j["buttons"].items) {
    PortPadRule rule = {IndexOf(kButtonIds, r["button"].Str(), -1), IndexOf(kHowIds, r["how"].Str(), PAD_PRESS),
                        IndexOf(kButtonIds, r["with"].Str(), -1), ActByName(r["does"].Str())};
    if (rule.nButton >= 0 && rule.nAct > PAD_ACT_NONE && rule.nWith != rule.nButton &&
        PortPadRuleOf(*p, rule.nButton, rule.nHow, rule.nWith) < 0)
      p->rules.push_back(rule);
  }
}

void Write(const PortPadScheme &s, const PortPadMenus &menus)
{
  const std::string path = FilePath();
  FILE *f = NULL;
  if (path.empty() || fopen_s(&f, path.c_str(), "wb") != 0 || f == NULL)
    return;
  const PortPadScheme ready = PortPadReady(s.nReady);
  std::string t = std::string("{\r\n  \"scheme\": \"") + kSchemeIds[s.nReady] + "\",\r\n  \"names\": \"" +
                  kNamesIds[s.nNames] + "\",\r\n  \"sticks\": {";
  for (int i = 0; i < PAD_STICKS; ++i)
    t += std::string(i > 0 ? ", " : "") + "\"" + kStickIds[i] + "\": \"" + kUseIds[s.anStick[i]] + "\"";
  t += "},\r\n  \"feel\": {";
  for (int i = 0; i < PAD_FEELS; ++i) {
    char sz[64];
    snprintf(sz, sizeof sz, "%s\"%s\": %.2f", i > 0 ? ", " : "", kPortPadFeels[i].pszId, s.afFeel[i]);
    t += sz;
  }
  t += "}";
  if (!(menus == PortPadMenus())) {
    t += std::string(",\r\n  \"menus\": {\"on\": ") + (menus.bOn ? "true" : "false");
    for (int i = 0; i < PAD_MENUS; ++i)
      t += std::string(", \"") + kMenuIds[i] + "\": \"" + kButtonIds[menus.anButton[i]] + "\"";
    t += "}";
  }
  if (!(s.rules == ready.rules)) {
    std::string rows;
    for (const PortPadRule &r : s.rules)
      rows += std::string(rows.empty() ? "" : ",") + "\r\n    {\"button\": \"" + kButtonIds[r.nButton] + "\", \"how\": \"" +
              kHowIds[r.nHow] + "\"" + (r.nWith >= 0 ? std::string(", \"with\": \"") + kButtonIds[r.nWith] + "\"" : "") +
              ", \"does\": \"" + ActId(r.nAct) + "\"}";
    t += ",\r\n  \"buttons\": [" + rows + "\r\n  ]";
  }
  t += "\r\n}\r\n";
  fwrite(t.data(), 1, t.size(), f);
  fclose(f);
}

}  // namespace

const PortPadFeel kPortPadFeels[PAD_FEELS] = {{"hold", 0.12f, 0.70f, 0.02f, 0.30f},  {"twice", 0.18f, 0.60f, 0.02f, 0.34f},
                                              {"map", 0.4f, 2.5f, 0.1f, 1.0f},       {"pointer", 0.4f, 2.0f, 0.1f, 1.0f},
                                              {"dead", 0.05f, 0.40f, 0.01f, 0.16f},  {"pull", 0.0f, 1.0f, 0.1f, 0.6f}};

bool PortPadScheme::operator==(const PortPadScheme &o) const
{
  if (nReady != o.nReady || nNames != o.nNames || !(rules == o.rules))
    return false;
  for (int i = 0; i < PAD_STICKS; ++i)
    if (anStick[i] != o.anStick[i])
      return false;
  for (int i = 0; i < PAD_FEELS; ++i)
    if (fabsf(afFeel[i] - o.afFeel[i]) > 0.001f)
      return false;
  return true;
}

PortPadScheme PortPadReady(int nScheme)
{
  PortPadScheme s;
  s.nReady = nScheme;
  if (nScheme == PAD_SCHEME_PANEL)
    s.rules.assign(kPanel, kPanel + sizeof kPanel / sizeof kPanel[0]);
  else if (nScheme == PAD_SCHEME_MOUSE)
    s.rules.assign(kMouse, kMouse + sizeof kMouse / sizeof kMouse[0]);
  else
    s.rules.assign(kOneJob, kOneJob + sizeof kOneJob / sizeof kOneJob[0]);
  for (int i = 0; i < PAD_FEELS; ++i)
    s.afFeel[i] = kPortPadFeels[i].fDefault;
  return s;
}

void PortPadLoad(void)
{
  Read(&g_now, &g_menus);
  ++g_nSet;
  g_bLoaded = true;
}

const PortPadScheme &PortPadNow(void)
{
  if (!g_bLoaded)
    PortPadLoad();
  return g_now;
}

void PortPadSet(const PortPadScheme &s)
{
  g_now = s;
  ++g_nSet;
  g_bLoaded = true;
  Write(s, g_menus);
}

bool PortPadMenus::operator==(const PortPadMenus &o) const
{
  return bOn == o.bOn && std::equal(anButton, anButton + PAD_MENUS, o.anButton);
}

const PortPadMenus &PortPadMenusNow(void)
{
  if (!g_bLoaded)
    PortPadLoad();
  return g_menus;
}

void PortPadMenusSet(const PortPadMenus &m)
{
  PortPadNow();
  g_menus = m;
  Write(g_now, m);
}

int PortPadMenuButton(int nButton)
{
  static const PortPadMenus kFirst;
  for (int i = 0; i < PAD_MENUS; ++i)
    if (kFirst.anButton[i] == nButton)
      return PortPadMenusNow().anButton[i];
  return nButton;
}

PortPadScheme PortPadTurning(const PortPadScheme &s, bool bOn)
{
  PortPadScheme t = s;
  if (!bOn) {
    const int nPress = PortPadRuleOf(s, PAD_SELECT, PAD_PRESS, -1), nHold = PortPadRuleOf(s, PAD_SELECT, PAD_HOLD, -1);
    if (nPress >= 0 && nHold >= 0 && s.rules[nPress].nAct == PAD_ACT_LOWNEXT && s.rules[nHold].nAct == PAD_ACT_HELP) {
      t.rules[nPress].nAct = PAD_ACT_HELP;
      t.rules.erase(t.rules.begin() + nHold);
    }
    return t;
  }
  for (const PortPadRule &r : s.rules)
    if (r.nAct == PAD_ACT_LOWNEXT || r.nAct == PAD_ACT_LOWPREV)
      return t;
  const int n = PortPadRuleOf(s, PAD_SELECT, PAD_PRESS, -1);
  if (n < 0) {
    t.rules.push_back(PortPadRule{PAD_SELECT, PAD_PRESS, -1, PAD_ACT_LOWNEXT});
  } else if (s.rules[n].nAct == PAD_ACT_HELP) {
    t.rules[n].nAct = PAD_ACT_LOWNEXT;
    if (PortPadRuleOf(s, PAD_SELECT, PAD_HOLD, -1) < 0)
      t.rules.push_back(PortPadRule{PAD_SELECT, PAD_HOLD, -1, PAD_ACT_HELP});
  }
  return t;
}

const PortPadScheme &PortPadWorn(void)
{
  static PortPadScheme s_worn;
  static unsigned s_nOf;
  static bool s_bLow;
  const PortPadScheme &now = PortPadNow();
  const bool bLow = PortLowInUse();
  if (s_nOf != g_nSet || s_bLow != bLow) {
    s_worn = PortPadTurning(now, bLow);
    s_nOf = g_nSet;
    s_bLow = bLow;
  }
  return s_worn;
}

int PortPadRuleOf(const PortPadScheme &s, int nButton, int nHow, int nWith)
{
  for (size_t i = 0; i < s.rules.size(); ++i)
    if (s.rules[i].nButton == nButton && s.rules[i].nHow == nHow && s.rules[i].nWith == nWith)
      return static_cast<int>(i);
  return -1;
}

std::string PortPadActName(int nAct)
{
  int n;
  const Act &a = ActOf(nAct, &n);
  return a.nCount == 1 ? std::string(PortText(a.pszName)) : PortTextF(a.pszName, {std::to_string(n + 1)});
}

std::string PortPadActAbout(int nAct) { return PortText(ActOf(nAct).pszAbout); }

int PortPadActKind(int nAct) { return ActOf(nAct).kind; }
std::string PortPadActId(int nAct) { return ActId(nAct); }
int PortPadActBy(const std::string &id) { return ActByName(id); }

// ---------------------------------------------------------------------------
// The controllers.

namespace {

std::vector<SDL_Gamepad *> g_pads;
int g_nType;             // PAD_NAMES_*, the last one used
std::string g_device;
bool g_bInit, g_bTried;

// A state a test sets over the live channel, in place of a controller's.
struct State {
  bool abDown[PAD_BUTTONS] = {};
  float afX[PAD_STICKS] = {}, afY[PAD_STICKS] = {};
};
State g_test;
bool g_bTest;

int NamesOf(SDL_Gamepad *p)
{
  switch (SDL_GetGamepadType(p)) {
    case SDL_GAMEPAD_TYPE_PS3:
    case SDL_GAMEPAD_TYPE_PS4:
    case SDL_GAMEPAD_TYPE_PS5: return PAD_NAMES_PLAYSTATION;
    case SDL_GAMEPAD_TYPE_NINTENDO_SWITCH_PRO:
    case SDL_GAMEPAD_TYPE_NINTENDO_SWITCH_JOYCON_LEFT:
    case SDL_GAMEPAD_TYPE_NINTENDO_SWITCH_JOYCON_RIGHT:
    case SDL_GAMEPAD_TYPE_NINTENDO_SWITCH_JOYCON_PAIR: return PAD_NAMES_NINTENDO;
    default: return PAD_NAMES_XBOX;
  }
}

void Used(SDL_Gamepad *p)
{
  g_nType = NamesOf(p);
  const char *psz = SDL_GetGamepadName(p);
  g_device = psz != NULL ? psz : "";
}

// Every controller's state as one: any of them down, the stick pushed furthest.
State ReadPads(void)
{
  if (g_bTest)
    return g_test;
  static const SDL_GamepadButton kButtons[PAD_BUTTONS] = {
      SDL_GAMEPAD_BUTTON_SOUTH, SDL_GAMEPAD_BUTTON_EAST, SDL_GAMEPAD_BUTTON_WEST, SDL_GAMEPAD_BUTTON_NORTH,
      SDL_GAMEPAD_BUTTON_DPAD_UP, SDL_GAMEPAD_BUTTON_DPAD_DOWN, SDL_GAMEPAD_BUTTON_DPAD_LEFT, SDL_GAMEPAD_BUTTON_DPAD_RIGHT,
      SDL_GAMEPAD_BUTTON_LEFT_SHOULDER, SDL_GAMEPAD_BUTTON_RIGHT_SHOULDER, SDL_GAMEPAD_BUTTON_INVALID,
      SDL_GAMEPAD_BUTTON_INVALID, SDL_GAMEPAD_BUTTON_LEFT_STICK, SDL_GAMEPAD_BUTTON_RIGHT_STICK,
      SDL_GAMEPAD_BUTTON_BACK, SDL_GAMEPAD_BUTTON_START};
  static bool s_abTrigger[2];  // down past half, up again under a third
  State s;
  bool abTrigger[2] = {};
  for (SDL_Gamepad *p : g_pads) {
    bool bUsed = false;
    for (int i = 0; i < PAD_BUTTONS; ++i)
      if (kButtons[i] != SDL_GAMEPAD_BUTTON_INVALID && SDL_GetGamepadButton(p, kButtons[i]))
        s.abDown[i] = bUsed = true;
    for (int i = 0; i < 2; ++i) {
      const int n = SDL_GetGamepadAxis(p, i == 0 ? SDL_GAMEPAD_AXIS_LEFT_TRIGGER : SDL_GAMEPAD_AXIS_RIGHT_TRIGGER);
      if (n > (s_abTrigger[i] ? 10000 : 16000))
        abTrigger[i] = bUsed = true;
    }
    for (int i = 0; i < PAD_STICKS; ++i) {
      const float x = SDL_GetGamepadAxis(p, i == PAD_LS ? SDL_GAMEPAD_AXIS_LEFTX : SDL_GAMEPAD_AXIS_RIGHTX) / 32767.0f;
      const float y = SDL_GetGamepadAxis(p, i == PAD_LS ? SDL_GAMEPAD_AXIS_LEFTY : SDL_GAMEPAD_AXIS_RIGHTY) / 32767.0f;
      if (hypotf(x, y) > hypotf(s.afX[i], s.afY[i])) {
        s.afX[i] = x;
        s.afY[i] = y;
        bUsed = bUsed || hypotf(x, y) > 0.3f;
      }
    }
    if (bUsed)
      Used(p);
  }
  for (int i = 0; i < 2; ++i)
    s.abDown[PAD_LT + i] = s_abTrigger[i] = abTrigger[i];
  return s;
}

}  // namespace

bool PortPadConnected(void) { return !g_pads.empty() || g_bTest; }

std::string PortPadDevice(void) { return g_device; }

static int MakeOf(const PortPadScheme &s)
{
  return s.nNames != PAD_NAMES_AUTO ? s.nNames : g_nType != 0 ? g_nType : static_cast<int>(PAD_NAMES_XBOX);
}

int PortPadMake(void) { return MakeOf(PortPadNow()); }

// Whether the controller tells its buttons by the letters on them and not by their places. Android
// does, so with Nintendo's names its A is PAD_SOUTH though it stands at the right.
static bool ByLetter(const PortPadScheme &s)
{
#ifdef SDL_PLATFORM_ANDROID
  return MakeOf(s) == PAD_NAMES_NINTENDO && g_nType != PAD_NAMES_NINTENDO;
#else
  (void)s;
  return false;
#endif
}

int PortPadPlace(const PortPadScheme &s, int nButton)
{
  return ByLetter(s) && nButton >= PAD_SOUTH && nButton <= PAD_NORTH ? nButton ^ 1 : nButton;
}

int PortPadLetter(int nButton)
{
  const bool bSwap = PortPadMake() == PAD_NAMES_NINTENDO && !ByLetter(PortPadNow());
  return bSwap && nButton >= PAD_SOUTH && nButton <= PAD_NORTH ? nButton ^ 1 : nButton;
}

std::string PortPadButtonName(const PortPadScheme &s, int nButton)
{
  static const char *const kNames[3][PAD_BUTTONS] = {
      {"A", "B", "X", "Y", PT_("D-pad up"), PT_("D-pad down"), PT_("D-pad left"), PT_("D-pad right"), "LB", "RB", "LT", "RT",
       PT_("Left stick click"), PT_("Right stick click"), PT_("View button"), PT_("Menu button")},
      {"B", "A", "Y", "X", PT_("D-pad up"), PT_("D-pad down"), PT_("D-pad left"), PT_("D-pad right"), "L", "R", "ZL", "ZR",
       PT_("Left stick click"), PT_("Right stick click"), PT_("Minus button"), PT_("Plus button")},
      {PT_("Cross"), PT_("Circle"), PT_("Square"), PT_("Triangle"), PT_("D-pad up"), PT_("D-pad down"), PT_("D-pad left"),
       PT_("D-pad right"), "L1", "R1", "L2", "R2", "L3", "R3", PT_("Create button"), PT_("Options button")}};
  const int n = MakeOf(s);
  if (nButton < 0 || nButton >= PAD_BUTTONS)
    return std::string();
  const char *psz = kNames[n - 1][PortPadPlace(s, nButton)];
  return strlen(psz) > 3 ? PortText(psz) : psz;
}

void PortPadEvent(const SDL_Event &e)
{
  if (e.type == SDL_EVENT_GAMEPAD_ADDED) {
    if (SDL_Gamepad *p = SDL_OpenGamepad(e.gdevice.which)) {
      g_pads.push_back(p);
      Used(p);
    }
  } else if (e.type == SDL_EVENT_GAMEPAD_REMOVED) {
    for (size_t i = g_pads.size(); i-- != 0;)
      if (SDL_GetGamepadID(g_pads[i]) == e.gdevice.which) {
        SDL_CloseGamepad(g_pads[i]);
        g_pads.erase(g_pads.begin() + static_cast<long>(i));
      }
    if (g_pads.empty())
      g_device.clear();
  }
}

// ---------------------------------------------------------------------------
// The buttons, by the scheme's rules.

namespace {

enum { PHASE_DO, PHASE_BEGIN, PHASE_END, PHASE_PICK, PHASE_GIVE, PHASE_CLOSE };

struct Button {
  bool bOn = false;
  bool bDone = false;   // its press has done something, or is not to
  bool bUsed = false;   // held for another button's sake
  double fDown = 0;     // when it went down, in seconds
  double fLast = -10;   // its last press done, for the second of two
  int nDrag = 0;        // the action going on until it is let go
  float fX = 0, fY = 0;  // where the pointer was as it went down
  bool bHeld = false;   // Shift down for it
};
Button g_buttons[PAD_BUTTONS];
State g_state;
double g_fNow, g_fStart;       // the step's time; how long Start has been down
bool g_bStartDone;
bool g_bPlay;                  // the buttons are a game's, not a menu's
bool g_bMenuLeft;              // A holds the left button in a menu
double g_afRepeat[4];          // the d-pad's next repeat in a menu
double g_fWheel;               // the wheel's part of a notch in a menu
int g_nShift;                  // how many buttons hold Shift

PortPadView g_view;
bool g_bRingStays;             // the wheel stays open without its button
bool g_bRingGiven;             // an order has been given from it since it was opened
bool g_bRingAside;             // out of the way while a building is placed, its button held
bool g_bRingPage;              // it shows a builder's page
bool g_bRingAgain;             // a finger has come back to a wheel that stayed
int g_nRingMore;               // orders asked for while the last one takes its place
double g_fRingKeep;            // until then, an order may hide the card for its aim
PortHudButton g_aRingCard[9];  // the card before that
double g_fAimUntil;            // until then, an order that takes a place is given at g_lAimAt
LONG_PTR g_lAimAt;
double g_fRingAgain;           // until then, a page of buttons opens the wheel again

float g_fX, g_fY, g_fW, g_fH;  // the pointer and the window, in the window's pixels
double g_fPush;                // how long the pointer's stick has been pushed right out
bool g_bMoved;                 // the stick moved the pointer in the last step
bool g_bOnUnit;
double g_fLookAt;              // when the units near the pointer were last looked at
bool g_bSnap;                  // the pointer goes to a unit it was let go near
double g_fSnapUntil;
float g_fSnapX, g_fSnapY;

bool g_bPan;
double g_fPanX, g_fPanY;       // the map's movement still to be taken, in the game's pixels
double g_fPanAt;

LONG_PTR At(void)
{
  return MAKELONG(static_cast<int>(floorf(g_fX)), static_cast<int>(floorf(g_fY)));
}

void Post(int nAct, int nPhase)
{
  WinMsgPost(NULL, PORT_PAD_MSG, static_cast<UINT_PTR>(nAct | nPhase << 8), At());
}

void ShiftHold(Button *b, bool bOn)
{
  if (b->bHeld == bOn)
    return;
  b->bHeld = bOn;
  g_nShift += bOn ? 1 : -1;
  if (g_nShift == (bOn ? 1 : 0))
    WinMsgRemoteKey(VK_SHIFT, bOn, 0);
}

void DragEnd(Button *b)
{
  if (b->nDrag == PAD_ACT_BOX)
    WinMsgRemoteMouse(WM_LBUTTONUP, static_cast<int>(g_fX), static_cast<int>(g_fY));
  else if (b->nDrag == PAD_ACT_ATTACKBOX)
    WinMsgRemoteMouse(WM_RBUTTONUP, static_cast<int>(g_fX), static_cast<int>(g_fY));
  else if (b->nDrag != 0)
    Post(b->nDrag, PHASE_END);
  b->nDrag = 0;
}

// The rule for a button, one with a button now held before one without.
const PortPadRule *Rule(int nButton, int nHow)
{
  const PortPadRule *pPlain = NULL;
  for (const PortPadRule &r : PortPadWorn().rules)
    if (r.nButton == nButton && r.nHow == nHow) {
      if (r.nWith >= 0 && g_buttons[r.nWith].bOn)
        return &r;
      if (r.nWith < 0)
        pPlain = &r;
    }
  return pPlain;
}

bool IsWith(int nButton)
{
  for (const PortPadRule &r : PortPadWorn().rules)
    if (r.nWith == nButton)
      return true;
  return false;
}

void Fire(const PortPadRule &r, Button *b)
{
  if (r.nWith >= 0) {
    // the one held is held for this, not to queue
    g_buttons[r.nWith].bUsed = true;
    ShiftHold(&g_buttons[r.nWith], false);
  }
  if (g_view.bHelp) {
    Post(PAD_ACT_HELP, PHASE_CLOSE);
    return;
  }
  if (g_view.bRing && g_bRingStays && r.nAct != PAD_ACT_CANCEL) {
    if (r.nAct == PAD_ACT_WHEEL) {
      g_bRingStays = false;
      b->nDrag = PAD_ACT_WHEEL;
    } else {
      Post(PAD_ACT_WHEEL, PHASE_PICK);
    }
    return;
  }
  switch (ActOf(r.nAct).kind) {
    case HELD: ShiftHold(b, true); return;
    case DRAG:
      b->nDrag = r.nAct;
      if (r.nAct == PAD_ACT_BOX)
        WinMsgRemoteMouse(WM_LBUTTONDOWN, static_cast<int>(g_fX), static_cast<int>(g_fY));
      else if (r.nAct == PAD_ACT_ATTACKBOX)
        WinMsgRemoteMouse(WM_RBUTTONDOWN, static_cast<int>(g_fX), static_cast<int>(g_fY));
      else
        Post(r.nAct, PHASE_BEGIN);
      return;
    default: Post(r.nAct, PHASE_DO); return;
  }
}

// Whether a drag on a button that is also held for others begins: as the pointer or the map moves,
// since until then it may be held for another's sake. The wheel, which nothing need move for, begins
// once it has been held as long as a hold is.
bool DragBegins(const Button &b, const PortPadRule *r, double fHold)
{
  if (r == NULL || ActOf(r->nAct).kind != DRAG)
    return false;
  return g_bPan || fabsf(g_fX - b.fX) + fabsf(g_fY - b.fY) > 4 || (r->nAct == PAD_ACT_WHEEL && g_fNow - b.fDown > fHold);
}

// The button that gives the wheel's order: the one that selects, or the menus' own where that one is
// taken or opens the wheel.
int GiveButton(void)
{
  int nWheel = -1, nSelect = -1;
  for (const PortPadRule &r : PortPadWorn().rules) {
    if (r.nAct == PAD_ACT_WHEEL && (nWheel < 0 || g_buttons[r.nButton].bOn))
      nWheel = r.nButton;
    if (r.nAct == PAD_ACT_CHOOSE && r.nHow == PAD_PRESS && r.nWith < 0)
      nSelect = r.nButton;
  }
  if (nSelect >= 0 && nSelect != nWheel)
    return nSelect;
  const int nMenus = PortPadLetter(PAD_SOUTH);
  return nMenus != nWheel ? nMenus : nMenus ^ 1;
}

bool RingHeld(void)
{
  for (const Button &b : g_buttons)
    if (b.nDrag == PAD_ACT_WHEEL)
      return true;
  return false;
}

// A button that may be held for something, pressed twice or held for another waits for its
// release; any other does its press at once.
void ButtonStep(int i)
{
  Button &b = g_buttons[i];
  const PortPadScheme &s = PortPadNow();
  const bool bDown = g_state.abDown[i];
  if (bDown && !b.bOn && g_view.bRing && i == GiveButton()) {
    b.bOn = b.bDone = true;
    b.bUsed = false;
    b.fLast = -10;
    Post(PAD_ACT_WHEEL, g_bRingStays ? PHASE_PICK : PHASE_GIVE);
  } else if (bDown && !b.bOn) {
    b.bOn = true;
    b.bDone = b.bUsed = false;
    b.fDown = g_fNow;
    b.fX = g_fX;
    b.fY = g_fY;
    const PortPadRule *r = Rule(i, PAD_PRESS);
    if (r != NULL && (r->nWith >= 0 || (Rule(i, PAD_HOLD) == NULL && (!IsWith(i) || ActOf(r->nAct).kind == HELD)))) {
      const PortPadRule *q = g_fNow - b.fLast < s.afFeel[PAD_FEEL_TWICE] ? Rule(i, PAD_TWICE) : NULL;
      Fire(q != NULL ? *q : *r, &b);
      b.bDone = true;
      b.fLast = q != NULL ? -10 : g_fNow;
    }
  } else if (bDown && !b.bDone && !b.bUsed && Rule(i, PAD_HOLD) == NULL && DragBegins(b, Rule(i, PAD_PRESS), s.afFeel[PAD_FEEL_HOLD])) {
    // from where the pointer was at the press
    const float fX = g_fX, fY = g_fY;
    g_fX = b.fX;
    g_fY = b.fY;
    b.bDone = true;
    Fire(*Rule(i, PAD_PRESS), &b);
    g_fX = fX;
    g_fY = fY;
  } else if (bDown && !b.bDone && !b.bUsed && g_fNow - b.fDown > s.afFeel[PAD_FEEL_HOLD]) {
    if (const PortPadRule *r = Rule(i, PAD_HOLD)) {
      b.bDone = true;
      Fire(*r, &b);
    }
  } else if (!bDown && b.bOn) {
    b.bOn = false;
    if (b.nDrag != 0)
      DragEnd(&b);
    ShiftHold(&b, false);
    if (!b.bDone && !b.bUsed) {
      const PortPadRule *q = g_fNow - b.fLast < s.afFeel[PAD_FEEL_TWICE] ? Rule(i, PAD_TWICE) : NULL;
      const PortPadRule *r = q != NULL ? q : Rule(i, PAD_PRESS);
      if (r != NULL) {
        Fire(*r, &b);
        if (b.nDrag != 0)
          DragEnd(&b);
        ShiftHold(&b, false);
      }
      b.fLast = q != NULL ? -10 : g_fNow;
    }
  }
}

// What is going on is ended, and a button still down does nothing until it is let go.
void LetGo(void)
{
  for (Button &b : g_buttons) {
    if (b.nDrag == PAD_ACT_WHEEL)
      Post(PAD_ACT_WHEEL, PHASE_CLOSE);
    else if (b.nDrag != 0)
      DragEnd(&b);
    b.nDrag = 0;
    ShiftHold(&b, false);
    b.bDone = true;
  }
  if (g_bMenuLeft)
    WinMsgRemoteMouse(WM_LBUTTONUP, static_cast<int>(g_fX), static_cast<int>(g_fY));
  g_bMenuLeft = false;
  g_bPan = g_bSnap = false;
}

void Tap(int vk)
{
  WinMsgRemoteKey(vk, true, 0);
  WinMsgRemoteKey(vk, false, 0);
}

// The buttons in a menu or over a dialog. Hyperion's menus take them first (PortFrontPadButton);
// what they leave, and every other dialog: A the left button, B and Start Escape, the d-pad the
// arrow keys, the shoulder buttons the tabs, and the right stick the wheel. The letter on a button
// says which it is, so Nintendo's A and B, X and Y are the other way round, unless the controller
// tells its buttons by letter (ByLetter).
void MenuStep(double fStep)
{
  const PortPadMenus &menus = PortPadMenusNow();
  static const PortPadMenus kFirst;
  const bool bUp = PortFrontPadUp(), bMenus = bUp && menus.bOn;
  const bool bSwap = PortPadMake() == PAD_NAMES_NINTENDO && !ByLetter(PortPadNow());
  for (int nAt = 0; nAt < PAD_BUTTONS; ++nAt) {
    int i = bSwap && nAt <= PAD_NORTH ? nAt ^ 1 : nAt;
    // what that button does here, by the button that work begins on; with the menus' buttons off,
    // the left click, Escape and the Menu, where they always were
    if (i < PAD_UP || i > PAD_RIGHT) {
      int nWork = 0;
      while (nWork < PAD_MENUS && (menus.bOn ? menus : kFirst).anButton[nWork] != i)
        ++nWork;
      i = nWork < PAD_MENUS ? kFirst.anButton[nWork] : static_cast<int>(PAD_BUTTONS);
    }
    if (bUp && !menus.bOn && i != PAD_SOUTH && i != PAD_EAST && i != PAD_START)
      i = PAD_BUTTONS;
    Button &b = g_buttons[nAt];
    const bool bDown = g_state.abDown[nAt], bNew = bDown && !b.bOn;
    const bool bRelease = !bDown && b.bOn;
    b.bOn = bDown;
    if (bNew)
      b.bDone = false;
    b.bDone = b.bDone || bDown;
    const bool bWay = i >= PAD_UP && i <= PAD_RIGHT;
    if (bMenus && !bWay && i != PAD_BUTTONS && i != PAD_LB && i != PAD_RB && (bNew || (bRelease && !(i == PAD_SOUTH && g_bMenuLeft))) &&
        PortFrontPadButton(i, bNew))
      continue;
    if (i == PAD_SOUTH && (bNew || (bRelease && g_bMenuLeft))) {
      g_bMenuLeft = bNew;
      WinMsgRemoteMouse(bNew ? WM_LBUTTONDOWN : WM_LBUTTONUP, static_cast<int>(g_fX), static_cast<int>(g_fY));
    } else if (bNew && i == PAD_START && bUp) {
      Tap(VK_F10);
    } else if (bNew && (i == PAD_EAST || (i == PAD_START && gwGameMode == 3))) {
      Tap(VK_ESCAPE);
    } else if (bNew && (i == PAD_LB || i == PAD_RB)) {
      PortFrontTabStep(i == PAD_LB ? -1 : 1);
    } else if (i >= PAD_UP && i <= PAD_RIGHT && bDown) {
      static const int kKeys[] = {VK_UP, VK_DOWN, VK_LEFT, VK_RIGHT};
      if (bNew || g_fNow >= g_afRepeat[i - PAD_UP]) {
        g_afRepeat[i - PAD_UP] = g_fNow + (bNew ? 0.4 : 0.12);
        if (!PortFrontPadButton(i, true))
          Tap(kKeys[i - PAD_UP]);
      }
    }
  }
  const float y = g_state.afY[PAD_RS];
  if (fabsf(y) > 0.25f) {
    g_fWheel -= y * fStep * 10;
    const int n = static_cast<int>(g_fWheel);
    if (n != 0) {
      g_fWheel -= n;
      WinMsgPost(NULL, WM_MOUSEWHEEL, (static_cast<UINT_PTR>(static_cast<WORD>(n * WHEEL_DELTA)) << 16) | PORT_TEST_MOUSE, At());
    }
  } else {
    g_fWheel = 0;
  }
}

// ---------------------------------------------------------------------------
// The sticks.

struct Push {
  double x = 0, y = 0, m = 0;
};

// A stick past its dead zone, finer near the middle.
Push PushOf(int nStick)
{
  Push p;
  const double x = g_state.afX[nStick], y = g_state.afY[nStick], m = hypot(x, y);
  const double fDead = PortPadNow().afFeel[PAD_FEEL_DEAD];
  if (m < fDead)
    return p;
  p.m = pow(SDL_min(1.0, (m - fDead) / (0.98 - fDead)), 1.6);
  p.x = x / m * p.m;
  p.y = y / m * p.m;
  return p;
}

Push StickFor(int nUse)
{
  Push best;
  for (int i = 0; i < PAD_STICKS; ++i)
    if (PortPadNow().anStick[i] == nUse) {
      const Push p = PushOf(i);
      if (p.m > best.m)
        best = p;
    }
  return best;
}

// Whether an order just given is asking for its place, when the card has nothing but Cancel.
bool RingKept(void)
{
  if (g_fNow >= g_fRingKeep)
    return false;
  PortHudButton aCard[9];
  PortHudCard(aCard);
  for (int i = 0; i < 9; ++i)
    if (aCard[i].bShown && aCard[i].cHotkey != 0x1B)
      return false;
  return true;
}

// The wheel's order in the direction a stick is pushed; let go, it stays on the last.
void RingStep(void)
{
  const int n = hypotf(g_state.afX[PAD_RS], g_state.afY[PAD_RS]) > hypotf(g_state.afX[PAD_LS], g_state.afY[PAD_LS]) ? PAD_RS
                                                                                                                  : PAD_LS;
  const double x = g_state.afX[n], y = g_state.afY[n];
  if (hypot(x, y) < 0.5)
    return;
  int anPlace[9];
  PortHudButton aCard[9];
  const int nRound = PortPadRing(anPlace, aCard);
  double fTurn = atan2(x, -y) / (2 * 3.14159265358979) * nRound;
  const int nAt = (static_cast<int>(floor(fTurn + 0.5)) + nRound) % nRound;
  g_view.nPick = anPlace[nAt];
}

void SticksStep(double fStep, bool bRest)
{
  const PortPadScheme &s = PortPadNow();
  // in a menu the left stick always, as the right one turns the wheel
  const Push pointer = g_bPlay ? StickFor(PAD_STICK_POINTER) : PushOf(PAD_LS), map = StickFor(PAD_STICK_MAP), aim = StickFor(PAD_STICK_AIM);
  const Push &p = aim.m > 0 && g_bPlay ? aim : pointer;
  g_fPush = p.m > 0.85 ? g_fPush + fStep : 0;
  const double fPull = g_bPlay ? s.afFeel[PAD_FEEL_PULL] : 0;
  // the window's heights a second: slow, then fast once the stick has been out a while
  double fSpeed = (0.55 + 1.15 * SDL_min(1.0, g_fPush / 0.4)) * g_fH * s.afFeel[PAD_FEEL_POINTER];
  if (g_bOnUnit)
    fSpeed *= 1 - 0.6 * fPull;

  if (pointer.m > 0) {
    if (!g_bPlay)
      PortFrontPadStick(false, &g_fX, &g_fY);
    g_fX = static_cast<float>(SDL_clamp(g_fX + pointer.x * fSpeed * fStep, 0.0, g_fW - 1.0));
    g_fY = static_cast<float>(SDL_clamp(g_fY + pointer.y * fSpeed * fStep, 0.0, g_fH - 1.0));
    g_bSnap = false;
    if (!g_bPlay)
      PortFrontPadStick(true, &g_fX, &g_fY);
    PortPointerPut(g_fX, g_fY);
  }
  // the units near the pointer, sixty times a second at most
  const bool bLook = bRest && fPull > 0 && g_fNow - g_fLookAt > 0.016;
  if (pointer.m > 0 && bLook) {
    float x, y;
    g_fLookAt = g_fNow;
    g_bOnUnit = PortHudUnitNear(g_fX, g_fY, static_cast<float>(g_fH * 0.02), &x, &y);
  } else if (pointer.m == 0 && g_bMoved && bRest) {
    g_bOnUnit = false;
    if (fPull > 0 && PortHudUnitNear(g_fX, g_fY, static_cast<float>(g_fH * (0.012 + 0.04 * fPull)), &g_fSnapX, &g_fSnapY)) {
      g_bSnap = true;
      g_fSnapUntil = g_fNow + 0.12;
    }
  }
  if (pointer.m > 0 || bRest)
    g_bMoved = pointer.m > 0;
  if (g_bSnap) {
    const float f = static_cast<float>(1 - exp(-fStep / 0.03));
    g_fX += (g_fSnapX - g_fX) * f;
    g_fY += (g_fSnapY - g_fY) * f;
    PortPointerPut(g_fX, g_fY);
    g_bSnap = g_fNow < g_fSnapUntil;
  }

  double fPanX = map.x * 1.5 * g_fH * s.afFeel[PAD_FEEL_MAP], fPanY = map.y * 1.5 * g_fH * s.afFeel[PAD_FEEL_MAP];
  if (s.anStick[PAD_LS] == PAD_STICK_AIM || s.anStick[PAD_RS] == PAD_STICK_AIM) {
    fPanX += aim.x * fSpeed;
    fPanY += aim.y * fSpeed;
    if (aim.m > 0) {
      g_fX = g_fW / 2;
      g_fY = g_fH / 2;
      PortPointerPut(g_fX, g_fY);
    }
  }
  const bool bPan = g_bPlay && (map.m > 0 || aim.m > 0);
  if (bPan) {
    float fScaleX, fScaleY;
    PortPointerScale(&fScaleX, &fScaleY);
    if (!g_bPan || g_fNow - g_fPanAt > 0.25)
      g_fPanX = g_fPanY = 0;
    g_fPanX += fPanX * fScaleX * fStep;
    g_fPanY += fPanY * fScaleY * fStep;
  }
  g_bPan = bPan;
}

}  // namespace

void PortPadPost(int nAct, float fX, float fY, int nWhen)
{
  static const int kPhases[] = {PHASE_DO, PHASE_BEGIN, PHASE_END};
  WinMsgPost(NULL, PORT_PAD_MSG, static_cast<UINT_PTR>(nAct | kPhases[nWhen] << 8),
             MAKELONG(static_cast<int>(floorf(fX)), static_cast<int>(floorf(fY))));
}

void PortPadRingTouch(int nWhat, float fX, float fY)
{
  auto Tell = [&](int nPhase) {
    WinMsgPost(NULL, PORT_PAD_MSG, static_cast<UINT_PTR>(PAD_ACT_WHEEL | nPhase << 8),
               MAKELONG(static_cast<int>(floorf(fX)), static_cast<int>(floorf(fY))));
  };
  g_view.bTouch = true;
  if (nWhat == PAD_RING_OPEN) {
    g_bRingAgain = g_view.bRing;
    if (!g_view.bRing) {
      Tell(PHASE_BEGIN);
      return;
    }
  }
  if (!g_view.bRing)
    return;
  if (nWhat == PAD_RING_END) {
    Tell(!g_bRingAgain ? PHASE_END : g_view.nPick >= 0 ? PHASE_PICK : PHASE_CLOSE);
    return;
  }
  int nW = 0, nH = 0, anPlace[9];
  PortPresentClientSize(&nW, &nH);
  PortHudButton aCard[9];
  const int nRound = PortPadRing(anPlace, aCard);
  const float e = nH * PORT_PAD_RING_ROOM;
  const float x = fX - SDL_clamp(g_view.fRingX, e, (std::max)(e, nW - e)), y = fY - SDL_clamp(g_view.fRingY, e, (std::max)(e, nH - e));
  const float d = hypotf(x, y), R = nH * PORT_PAD_RING;
  const int nAt = (static_cast<int>(floorf(atan2f(x, -y) / (2 * 3.14159265f) * nRound + 0.5f)) + nRound) % nRound;
  g_view.nPick = d > R * 0.4f && (!g_bRingAgain || d < R * 1.6f) ? anPlace[nAt] : -1;
}

unsigned PortPadButtonsDown(void)
{
  unsigned n = 0;
  for (int i = 0; i < PAD_BUTTONS; ++i)
    n |= g_state.abDown[i] ? 1u << i : 0u;
  return n;
}

bool PortPadBusy(void)
{
  if (PortTouchBusy())
    return true;
  if (!PortPadConnected())
    return false;
  for (int i = 0; i < PAD_STICKS; ++i)
    if (hypotf(g_state.afX[i], g_state.afY[i]) > 0.05f)
      return true;
  return PortPadButtonsDown() != 0 || g_bSnap;
}

bool PortPadPan(double fZoom, int *pnX, int *pnY)
{
  *pnX = *pnY = 0;
  if (!g_bPan)
    return false;
  *pnX = static_cast<int>(g_fPanX * fZoom);
  *pnY = static_cast<int>(g_fPanY * fZoom);
  g_fPanX -= *pnX / fZoom;
  g_fPanY -= *pnY / fZoom;
  g_fPanAt = g_fNow;
  return true;
}

const PortPadView &PortPadShown(void) { return g_view; }

void PortPadStep(bool bRest)
{
  if (!g_bTried) {
    // once there is a window; a hidden run has no player at a controller
    if (WinMsgWindowHandle() == NULL)
      return;
    g_bTried = true;
    g_bInit = PortPointerPlayers() && SDL_InitSubSystem(SDL_INIT_GAMEPAD);
    PortControlCommand("pad", [](const PortJson &j, std::string *pAnswer) {
      // a test's controller: {down: [...], ls: [x, y], rs: [x, y]}, as it is until the next; {off: true}
      g_test = State();
      g_bTest = !(j["off"].kind == PortJson::BOOL && j["off"].b);
      for (const PortJson &b : j["down"].items) {
        const int n = IndexOf(kButtonIds, b.Str(), -1);
        if (n < 0) {
          *pAnswer = "no button " + b.Str();
          return false;
        }
        g_test.abDown[n] = true;
      }
      for (int i = 0; i < PAD_STICKS; ++i) {
        g_test.afX[i] = static_cast<float>(j[kStickIds[i]].At(0).Num());
        g_test.afY[i] = static_cast<float>(j[kStickIds[i]].At(1).Num());
      }
      char sz[160];
      snprintf(sz, sizeof sz, "\"x\":%.1f,\"y\":%.1f,\"play\":%s,\"ring\":%s,\"pick\":%d,\"light\":%d", g_fX, g_fY,
               g_bPlay ? "true" : "false", g_view.bRing ? "true" : "false", g_view.nPick, g_view.nLight);
      *pAnswer = sz;
      return true;
    });
  }
  // by touch alone it still carries out what the wheel and the orders wait for
  if (g_pads.empty() && !g_bTest && !(PortTouchOn() && gwGameMode == 3)) {
    if (g_state.abDown[0] || PortPadButtonsDown() != 0 || g_bPan) {
      g_state = State();  // pulled out while in use
      LetGo();
    }
    return;
  }
  const double fNow = SDL_GetTicksNS() / 1e9;
  if (fNow - g_fNow < 0.001)
    return;
  const double fStep = SDL_min(fNow - g_fNow, 0.1);
  g_fNow = fNow;
  float x, y;
  g_state = ReadPads();
  if (PortTouchOn())
    for (int i = 0; i < PAD_STICKS; ++i)
      if (PortPadButtonsDown() != 0 || hypotf(g_state.afX[i], g_state.afY[i]) > 0.25f)
        PortTouchOff();
  if (!PortPointerGet(&x, &y, &g_fW, &g_fH)) {
    LetGo();  // another window has the player
    return;
  }
  // the mouse has moved it: from there
  if (fabsf(x - floorf(g_fX)) > 1.5f || fabsf(y - floorf(g_fY)) > 1.5f) {
    g_fX = x;
    g_fY = y;
    g_bSnap = false;
  }
  g_view.fX = g_fX;
  g_view.fY = g_fY;
  const bool bPlay = gwGameMode == 3 && !PortFrontActive() && EventKeysFree();
  if (bPlay != g_bPlay) {
    LetGo();
    g_bPlay = bPlay;
    if (!bPlay)
      Post(PAD_ACT_HELP, PHASE_CLOSE);
  }
  if (!g_bPlay) {
    MenuStep(fStep);
    SticksStep(fStep, false);
    return;
  }
  // Start held opens the menu, whatever it is set to
  if (g_state.abDown[PAD_START]) {
    g_fStart += fStep;
    if (g_fStart > 1 && !g_bStartDone) {
      g_bStartDone = true;
      Post(PAD_ACT_MENU, PHASE_DO);
    }
  } else {
    g_fStart = 0;
    g_bStartDone = false;
  }
  for (int i = 0; i < PAD_BUTTONS; ++i) {
    ButtonStep(i);
    // the units the pointer has come over since, as the map moves under it too
    static double s_fSwept;
    if (g_buttons[i].nDrag == PAD_ACT_SWEEP && g_fNow - s_fSwept > 0.03) {
      s_fSwept = g_fNow;
      Post(PAD_ACT_SWEEP, PHASE_DO);
    }
  }
  if (g_fNow < g_fAimUntil && bRest && target_is_on()) {
    g_fAimUntil = 0;
    WinMsgPost(NULL, PORT_PAD_MSG, PAD_ACT_ORDER, g_lAimAt);
  }
  // a builder's page, shown a frame after its button: the wheel goes on with it
  if (g_fNow < g_fRingAgain && bRest && !g_view.bRing && PortHudCardIsPage()) {
    g_view.bRing = g_bRingStays = true;
    g_fRingAgain = 0;
  }
  // a building to place has the pointer; the wheel is back once it stands or is dropped
  if (bRest && g_view.bRing && !g_bRingStays && placebox_is_on() && RingHeld()) {
    g_view.bRing = false;
    g_bRingAside = true;
  } else if (bRest && g_bRingAside && !placebox_is_on()) {
    g_bRingAside = false;
    if (RingHeld()) {
      g_view.bRing = g_bRingGiven = true;
      g_view.fRingX = g_fX;
      g_view.fRingY = g_fY;
      g_view.nPick = -1;
    }
  }
  if (g_view.bRing) {
    g_view.nGive = g_view.bTouch ? -1 : GiveButton();
    // the page's buildings are not the orders that were in their places
    if (bRest && PortHudCardIsPage() != g_bRingPage) {
      g_bRingPage = !g_bRingPage;
      g_bRingGiven = g_bRingGiven && !g_bRingPage;
      g_view.nPick = -1;
    }
    if (g_nRingMore > 0 && bRest && !RingKept()) {
      --g_nRingMore;
      Post(PAD_ACT_WHEEL, PHASE_GIVE);
    }
    RingStep();
    g_bPan = false;
  } else {
    SticksStep(fStep, bRest);
  }
}

// ---------------------------------------------------------------------------
// What the presses do, on the window's thread between the game's frames.

namespace {

void Say(const char *psz)
{
  g_view.say = psz;
  g_view.nSayUntil = SDL_GetTicks() + 1800;
}

// A click where the pointer was at the press, with Shift or Ctrl held for it.
void Click(void *hWnd, bool bRight, LONG_PTR lAt, int vkWith = 0)
{
  const bool bWith = vkWith != 0 && WinMsgKeyState(vkWith) >= 0;
  if (bWith)
    WinMsgSend(hWnd, WM_KEYDOWN, vkWith, 1);
  const UINT_PTR w = PORT_TEST_MOUSE;
  WinMsgSend(hWnd, WM_MOUSEMOVE, w, lAt);
  WinMsgSend(hWnd, bRight ? WM_RBUTTONDOWN : WM_LBUTTONDOWN, w | (bRight ? MK_RBUTTON : MK_LBUTTON), lAt);
  WinMsgSend(hWnd, bRight ? WM_RBUTTONUP : WM_LBUTTONUP, w, lAt);
  if (bWith)
    WinMsgSend(hWnd, WM_KEYUP, vkWith, static_cast<LONG_PTR>(0xC0000001u));
}

bool Aiming(void) { return target_is_on() != 0 || placebox_is_on() != 0; }

// The card's button at a place, its order given where the pointer was when it takes a place.
bool Give(int nPlace, LONG_PTR lAt)
{
  PortHudButton aCard[9];
  PortHudCard(aCard);
  const char *pszWhy = NULL;
  if (nPlace < 0 || nPlace > 8 || !aCard[nPlace].bShown)
    return false;
  if (!PortHudPress(nPlace, &pszWhy)) {
    Say(PortHudPlain(aCard[nPlace].szText).c_str());
    return false;
  }
  // the button acts a frame or more later (PortPadStep)
  g_fAimUntil = g_fNow + 0.5;
  g_lAimAt = lAt;
  return true;
}

// The card's button for one of the orders every unit has, by its string.
bool GiveOrder(unsigned nStr, LONG_PTR lAt)
{
  const int nPlace = PortHudCardPlace(nStr);
  if (nPlace < 0)
    return false;
  Give(nPlace, lAt);
  return true;
}

void RingClose(void)
{
  g_view.bRing = false;
  g_view.nPick = -1;
  g_bRingStays = g_bRingGiven = g_bRingAside = g_bRingPage = false;
  g_nRingMore = 0;
  g_fRingKeep = 0;
}

// The order picked is given and the wheel stays, as its button is still down.
void RingGive(void)
{
  if (!g_view.bRing || g_view.nPick < 0)
    return;
  if (RingKept()) {
    g_nRingMore = (std::min)(g_nRingMore + 1, 5);
    return;
  }
  PortHudCard(g_aRingCard);
  if (Give(g_view.nPick, MAKELONG(static_cast<int>(g_view.fRingX), static_cast<int>(g_view.fRingY)))) {
    g_bRingGiven = true;
    g_fRingKeep = g_fNow + 0.6;
  }
}

void RingPick(void)
{
  const int nPlace = g_view.nPick;
  if (nPlace < 0) {
    RingClose();
    return;
  }
  const bool bPage = PortHudCardIsPage();
  RingClose();
  if (Give(nPlace, MAKELONG(static_cast<int>(g_view.fRingX), static_cast<int>(g_view.fRingY))) && !bPage)
    g_fRingAgain = g_fNow + 0.3;
}

void Wheel(int nPhase, LONG_PTR lAt)
{
  if (nPhase == PHASE_BEGIN) {
    PortHudButton aCard[9];
    PortHudCard(aCard);
    bool bAny = false;
    for (const PortHudButton &b : aCard)
      bAny = bAny || b.bShown;
    if (!bAny) {
      Say(PortText("Select units first. Their orders open here."));
      return;
    }
    g_view.bRing = true;
    g_view.bTouch = PortTouchOn();
    g_view.fRingX = static_cast<float>(static_cast<short>(LOWORD(lAt)));
    g_view.fRingY = static_cast<float>(static_cast<short>(HIWORD(lAt)));
    g_view.nPick = -1;
    g_view.nSayUntil = 0;
    g_bRingStays = g_bRingGiven = g_bRingAside = false;
    g_bRingPage = PortHudCardIsPage();
    g_nRingMore = 0;
    g_fRingKeep = 0;
  } else if (nPhase == PHASE_GIVE) {
    RingGive();
  } else if (nPhase == PHASE_CLOSE || (nPhase == PHASE_END && g_bRingGiven)) {
    RingClose();
  } else if (g_view.bRing) {
    // let go with no order: it stays for a second look
    if (nPhase == PHASE_END && g_view.nPick < 0)
      g_bRingStays = true;
    else
      RingPick();
  }
}

// The light on the card moved, to the nearest button shown that way.
void Light(int nAct)
{
  PortHudButton aCard[9];
  PortHudCard(aCard);
  int &n = g_view.nLight;
  if (n < 0 || !aCard[n].bShown) {
    for (n = 0; n < 9 && !aCard[n].bShown; ++n)
      ;
    if (n == 9)
      n = -1;
    return;
  }
  const int nStep = nAct == PAD_ACT_CARDPREV ? -1 : nAct == PAD_ACT_CARDNEXT ? 1 : nAct == PAD_ACT_CARDUP ? -3 : 3;
  if (nStep == -1 || nStep == 1) {
    for (int i = 1; i < 9; ++i) {
      const int at = (n + nStep * i + 9) % 9;
      if (aCard[at].bShown) {
        n = at;
        return;
      }
    }
    return;
  }
  // a row up or down, round to the other end; the same column first, then the ones beside it
  for (int i = 1; i < 3; ++i) {
    const int nRow = (n / 3 + (nStep > 0 ? i : 3 - i)) % 3;
    for (int k : {n % 3, (n + 1) % 3, (n + 2) % 3})
      if (aCard[nRow * 3 + k].bShown) {
        n = nRow * 3 + k;
        return;
      }
  }
}

// The first ability on the card: the last row, where a unit's own are, else the first button.
void Ability(LONG_PTR lAt)
{
  PortHudButton aCard[9];
  PortHudCard(aCard);
  const bool bUnit = PortHudCardPlace(664) >= 0;  // Move
  for (int i : {6, 7, 8, 0, 1, 2, 3, 4, 5}) {
    if (bUnit && i < 6)
      break;
    if (aCard[i].bShown && aCard[i].bEnabled && aCard[i].cHotkey != 0x1B) {
      Give(i, lAt);
      return;
    }
  }
}

// What is aimed is dropped, then a page of the card, then the selection.
void Cancel(void)
{
  if (g_view.bRing) {
    RingClose();
    return;
  }
  if (Aiming()) {
    unit_gui_reset();
    return;
  }
  const char *pszWhy = NULL;
  if (PortHudCardIsPage()) {
    PortHudPress(8, &pszWhy);
    return;
  }
  PortHudSelectNone();
}

void Group(void *hWnd, int n, bool bSet)
{
  PortHudState s;
  PortHudGet(&s);
  const int nKey = (n + 1) % 10;
  if (!bSet && s.anGroups[nKey] == 0) {
    if (s.nSelected == 0) {
      Say(PortTextF("Group {0} is empty.", {std::to_string(n + 1)}).c_str());
      return;
    }
    bSet = true;
  }
  if (bSet && s.nSelected > 0)
    // {0} a control group's number
    Say(PortTextF("Group {0} made.", {std::to_string(n + 1)}).c_str());
  PortControlsDo(hWnd, (bSet ? PORT_ACT_SET : PORT_ACT_GROUP) + n);
}

}  // namespace

int PortPadRing(int anPlace[9], PortHudButton aCard[9])
{
  // the card's places round the wheel, up first and on to the right
  static const int kRound[8] = {1, 2, 5, 8, 7, 6, 3, 0};
  if (RingKept())
    std::copy(g_aRingCard, g_aRingCard + 9, aCard);
  else
    PortHudCard(aCard);
  int nShown = 0;
  for (int i = 0; i < 9; ++i)
    nShown += aCard[i].bShown ? 1 : 0;
  if (nShown == 9) {
    for (int i = 0; i < 9; ++i)
      anPlace[i] = i;
    return 9;
  }
  for (int i = 0; i < 8; ++i)
    anPlace[i] = aCard[kRound[i]].bShown ? kRound[i] : -1;
  anPlace[8] = -1;
  if (aCard[4].bShown)
    for (int i : {2, 3, 1, 4, 6, 5, 7, 0})  // the middle's to the right, or the nearest with room
      if (anPlace[i] < 0) {
        anPlace[i] = 4;
        break;
      }
  return 8;
}

void PortPadMsg(void *hWnd, unsigned long long wParam, long long lParam)
{
  const int nAct = static_cast<int>(wParam & 0xFF), nPhase = static_cast<int>(wParam >> 8 & 0xFF);
  const LONG_PTR lAt = static_cast<LONG_PTR>(lParam);
  if (nAct <= PAD_ACT_NONE || nAct >= PAD_ACTS)
    return;
  if (nPhase == PHASE_CLOSE) {
    g_view.bHelp = false;
    if (nAct == PAD_ACT_WHEEL || !g_bPlay)
      RingClose();
    return;
  }
  // the game may have ended, or a dialog opened, since the press
  if (gwGameMode != 3 || PortFrontActive() || !EventKeysFree())
    return;
  // an order of the wheel's may still wait for its place
  if (nAct != PAD_ACT_WHEEL)
    g_fAimUntil = 0;
  int n;
  const Act &a = ActOf(nAct, &n);
  if (nAct >= PAD_ACT_GROUP && nAct < PAD_ACT_SET + 10) {
    Group(hWnd, n, nAct >= PAD_ACT_SET);
    return;
  }
  if (a.nKey >= 0) {
    PortControlsDo(hWnd, a.nKey);
    return;
  }
  switch (nAct) {
    case PAD_ACT_CHOOSE: Click(hWnd, false, lAt); break;
    case PAD_ACT_ADDONE: Click(hWnd, false, lAt, VK_SHIFT); break;
    case PAD_ACT_TYPE: Click(hWnd, false, lAt, Aiming() ? 0 : VK_CONTROL); break;
    case PAD_ACT_SWEEP: {
      g_view.bSweep = nPhase != PHASE_END;
      if (nPhase != PHASE_END)
        PortHudSweep(static_cast<short>(LOWORD(lAt)), static_cast<short>(HIWORD(lAt)), g_fH * PORT_PAD_SWEEP,
                     nPhase == PHASE_BEGIN, g_nShift > 0);
      break;
    }
    case PAD_ACT_CLEAR: PortHudSelectNone(); break;
    // the right button would drop what is being aimed
    case PAD_ACT_ORDER: Click(hWnd, !Aiming(), lAt); break;
    case PAD_ACT_MOVE: GiveOrder(664, lAt); break;
    case PAD_ACT_ATTACK:
      if (Aiming()) {
        Click(hWnd, false, lAt);
      } else if (PortHudOwnUnits()) {
        order_attack(0, 0);
        Click(hWnd, false, lAt);
      }
      break;
    case PAD_ACT_WHEEL: Wheel(nPhase, lAt); break;
    case PAD_ACT_STOP: GiveOrder(665, lAt); break;
    case PAD_ACT_STAND: GiveOrder(668, lAt); break;
    case PAD_ACT_PATROL: GiveOrder(667, lAt); break;
    case PAD_ACT_ABILITY: Ability(lAt); break;
    case PAD_ACT_CARDPREV:
    case PAD_ACT_CARDNEXT:
    case PAD_ACT_CARDUP:
    case PAD_ACT_CARDDOWN: Light(nAct); break;
    case PAD_ACT_CARDGIVE:
      if (Aiming())
        Click(hWnd, false, lAt);
      else
        Give(g_view.nLight, lAt);
      break;
    case PAD_ACT_CANCEL: Cancel(); break;
    case PAD_ACT_BASE: PortHudLookAtBase(); break;
    case PAD_ACT_HELP: g_view.bHelp = !g_view.bHelp; break;
    case PAD_ACT_LOWNEXT:
    case PAD_ACT_LOWPREV:
      if (PortLowInUse())
        PortLowTurn(nAct == PAD_ACT_LOWNEXT ? 1 : -1);
      break;
  }
}

// Before the overlay draws: the light kept on a button that is shown.
void PortPadLightKeep(void)
{
  bool bCard = false;
  for (const PortPadRule &r : PortPadWorn().rules)
    bCard = bCard || r.nAct == PAD_ACT_CARDGIVE;
  if (!bCard || !PortPadConnected()) {
    g_view.nLight = -1;
    return;
  }
  PortHudButton aCard[9];
  PortHudCard(aCard);
  if (g_view.nLight < 0 || !aCard[g_view.nLight].bShown) {
    g_view.nLight = -1;
    Light(PAD_ACT_CARDNEXT);
  }
}
