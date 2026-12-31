// port_low.cpp -- a device's second screen during a game (port_low.h). Sizes are the design's, in units
// of a screen 775 x 675, fitted to the screen there is.
//
// Everything on it is read from the player's own side: their units, their queues, what they mined.
#include <windows.h>
#include <math.h>
#include <stdio.h>
#include <string.h>
#include <algorithm>
#include <map>
#include <memory>
#include <set>
#include <string>
#include <vector>
#include <SDL3/SDL.h>
#include "CUnit.h"
#include "CSprite.h"
#include "oc_data.h"
#include "port_hud.h"
#include "port_hudbind.h"
#include "port_hudfile.h"
#include "port_hudinput.h"
#include "port_hudpad.h"
#include "port_hudplay.h"
#include "port_hudstate.h"
#include "port_low.h"
#include "port_lowdraw.h"
#include "../front/port_front.h"     // PortFrontActive
#include "../front/port_frontkit.h"  // PadIconDraw
#include "../front/port_text.h"
#include "../front/port_ui.h"
#include "../gameplay/port_controls.h"
#include "../gameplay/port_pad.h"
#include "../gameplay/port_touchdraw.h"  // PortTouchPaintNeeds
#include "../platform/port_lowscreen.h"
#include "../platform/port_paths.h"
#include "../platform/port_posix.h"  // PortNativePath
#include "../platform/port_settings.h"
#include "../platform/port_winmsg.h"
#include "../render/port_console.h"   // PortConsoleHudOn
#include "port_wiresheet.h"
#include "../render/port_maptext.h"   // MapTextUtf8
#include "../render/port_present.h"   // PortPresentGpu
#include "../render/port_view.h"      // PortViewCameraCentre
#include "../tools/port_control.h"
#include "../platform/port_json.h"
#include "../../h/CUnitMisc.h"        // get_unit_name_from_type
#include "../../h/event_Win.h"        // EventKeysFree
#include "../../h/hxrules.h"          // HxRules
#include "../../h/playertables.h"
#include "../../h/select.h"           // select_units
#include "../../h/selectlimits.h"
#include "../../h/statbtn.h"          // target_is_on, placebox_is_on
#include "../../gen/globals117.h"
#include "../platform/port_globals117.h"

namespace {

const float W = 775, H = 675;
enum { MAP, ORDERS, ARMY, BUILD, INCOME, CHOSEN, GROUPS, AUTO };
const int kPages[5] = {MAP, ORDERS, ARMY, BUILD, INCOME};
const int kBay[5] = {CHOSEN, GROUPS, ARMY, BUILD, INCOME};
const int kCards[4] = {MAP, ORDERS, ARMY, BUILD};
const char *const kNames[] = {PT_("Map"), PT_("Orders"), PT_("Army"), PT_("Build"), PT_("Income"), PT_("Chosen"), PT_("Groups")};
const char *const kViewIds[LOW_VIEWS] = {"pages", "console", "trade"};
const char *const kFiles[LOW_VIEWS] = {"low-pages.json", "low-console.json", "low-trade.json"};

// ---------------------------------------------------------------------------
// The player's picks, and what is up.

PortLowOptions g_now;
bool g_bRead;
bool g_bLateGroups;  // the groups 6 to 0 are shown, not 1 to 5
int g_nPage = 1, g_nBay = 0, g_nBig = 1;  // of kPages, kBay and kCards
bool g_bHeld;        // the wheel is held above, and the orders are up for it
bool g_bTurned;      // the page changed since the plates last heard
bool g_bWake = true;  // drawn again at once, not at its pace

bool Pages(void) { return PortLowNow().nView == LOW_PAGES; }
int PageNow(void) { return g_bHeld ? 1 : g_nPage; }
int BigNow(void) { return g_bHeld ? 1 : g_nBig; }

void Wake(void) { g_bWake = true; }

void Turned(void)
{
  g_bTurned = true;
  Wake();
}

// ---------------------------------------------------------------------------
// What is read from the game.

const int NO_UNIT = 0xE4;
const unsigned MINUTE = 1429;  // game frames at Fastest, 42 ms each

// A sieged tank is a tank.
int TypeOf(int n) { return n == 0x1E ? 0x05 : n == 0x19 ? 0x17 : n; }
bool Building(int n) { return n < 228 && (gulUnitTypeFlags[n] & 1) != 0; }
bool Worker(int n) { return n == 0x07 || n == 0x29 || n == 0x40; }
int Cost(int t) { return t < 228 ? static_cast<int>(guwUnitMineralsCost[t]) + static_cast<int>(guwUnitGasesCost[t]) : 0; }
bool Hatchery(int n) { return n >= 0x83 && n <= 0x85; }
// The buildings units are made in: Command Center, Barracks, Factory, Starport, the Hatchery and what
// it becomes, Nexus, Robotics Facility, Gateway, Stargate.
bool Maker(int n)
{
  return n == 0x6A || n == 0x6F || n == 0x71 || n == 0x72 || Hatchery(n) || n == 0x9A || n == 0x9B || n == 0xA0 || n == 0xA7;
}

struct Kind {
  int nType = 0, nCount = 0;
  float fLife = 0;    // all their life, then a share of it
  bool bChosen = true;
};
struct Make {
  CUnit *pUnit = NULL;  // read only once Alive gives it back
  int nType = 0, nIndex = 0, nQueue = 0, anQueue[5] = {};
  float fDone = 0;
  bool bChosen = false;
  int nLarvae = -1;   // a Hatchery's, -1 for a building with a queue
};
struct Game {
  std::vector<Kind> chosen, army;
  int nKind = 0;      // of chosen, the one whose orders are shown
  std::vector<Make> makers;
  int nWaiting = 0;   // of makers, those with nothing to make
  int nRising = -1;   // a building going up, its type
  float fRising = 0;
  int nArmy = 0, nArmySupply = 0, nArmyWorth = 0;
  int nWorkers = 0, nWorkerWorth = 0, nBuildingWorth = 0;
  int nLost = 0, nLostWorth = 0, nKilled = 0, nKilledWorth = 0;
  int nAlertAgo = -1;  // seconds
  int nChosenQueue = 0, anChosenQueue[5] = {};
  float fChosenDone = 0;
};
PortHudState g_st;
Game g_game;

float LifeOf(CUnit *p)
{
  const int nMost = p->GetLife();
  return nMost > 0 ? SDL_clamp(static_cast<float>(p->lHitPoints) / 256 / nMost, 0.0f, 1.0f) : 0.0f;
}

void QueueOf(CUnit *p, int *pnQueue, int anQueue[5], float *pfDone)
{
  *pnQueue = 0;
  for (int i = 0; i < 5; ++i) {
    const int n = p->GetBuildUnit(i);
    if (n < 228)
      anQueue[(*pnQueue)++] = n;
  }
  CUnit *pNew = *pnQueue > 0 ? p->GetConstructionTarget() : NULL;
  *pfDone = pNew != NULL && pNew != p ? SDL_clamp(pNew->GetBuildPercentage() / 100.0f, 0.0f, 1.0f) : 0.0f;
}

Kind &KindIn(std::vector<Kind> *pKinds, int nType)
{
  for (Kind &k : *pKinds)
    if (k.nType == nType)
      return k;
  pKinds->push_back(Kind());
  pKinds->back().nType = nType;
  return pKinds->back();
}

void Read(void)
{
  PortHudGet(&g_st);
  Game g;
  const int nMe = static_cast<int>(g_LocalNationID);
  std::set<const CUnit *> chosen;
  for (int i = 0; i < g_st.nSelected; ++i) {
    CUnit *p = StatUnits()[i];
    if (p == NULL)
      continue;
    chosen.insert(p);
    Kind &k = KindIn(&g.chosen, TypeOf(p->wType));
    ++k.nCount;
    k.fLife += LifeOf(p);
  }
  if (gpStatUnit != NULL)
    for (size_t i = 0; i < g.chosen.size(); ++i)
      if (g.chosen[i].nType == TypeOf(gpStatUnit->wType))
        g.nKind = static_cast<int>(i);
  if (gpStatUnit != NULL && Building(gpStatUnit->wType) && gpStatUnit->bPlayer == nMe)
    QueueOf(gpStatUnit, &g.nChosenQueue, g.anChosenQueue, &g.fChosenDone);
  std::map<const CUnit *, int> larvae;
  for (CUnit *p = CUnit::GetUsedList(); p != NULL; p = p->pNext) {
    if (p->bPlayer != nMe || p->wType >= 228 || p->IsDead() || (p->dwFlags & 0x40000000) != 0)
      continue;
    const int t = p->wType;
    if (t == 0x23) {
      ++larvae[reinterpret_cast<const CUnit *>(p->pUnion80.v)];
      continue;
    }
    const bool bDone = (p->dwFlags & 1) != 0;
    if (Building(t)) {
      if (!bDone) {
        if (g.nRising < 0) {
          g.nRising = t;
          g.fRising = SDL_clamp(p->GetBuildPercentage() / 100.0f, 0.0f, 1.0f);
        }
        continue;
      }
      g.nBuildingWorth += Cost(t);
      if (Maker(t)) {
        Make m;
        m.pUnit = p;
        m.nType = t;
        QueueOf(p, &m.nQueue, m.anQueue, &m.fDone);
        m.bChosen = chosen.count(p) != 0;
        g.makers.push_back(m);
        if (Hatchery(t))
          g.makers.back().nLarvae = 0;
      }
      continue;
    }
    if (!bDone)
      continue;
    if (Worker(t)) {
      ++g.nWorkers;
      g.nWorkerWorth += Cost(t);
    } else if (PortHudIsArmy(p)) {
      ++g.nArmy;
      g.nArmySupply += gubUnitFoodUsed[t];
      g.nArmyWorth += Cost(t);
      Kind &k = KindIn(&g.army, TypeOf(t));
      ++k.nCount;
      k.fLife += LifeOf(p);
      k.bChosen = k.bChosen && chosen.count(p) != 0;
    }
  }
  g.nArmySupply = (g.nArmySupply + 1) / 2;
  // in an order that stays, so a building keeps its place in the list; numbered within its kind
  std::sort(g.makers.begin(), g.makers.end(), [](const Make &a, const Make &b) {
    return a.nType != b.nType ? a.nType < b.nType : a.pUnit < b.pUnit;
  });
  std::map<int, int> seen;
  for (Make &m : g.makers) {
    m.nIndex = ++seen[m.nType];
    if (m.nLarvae >= 0)
      m.nLarvae = larvae.count(m.pUnit) != 0 ? larvae[m.pUnit] : 0;
    if (m.nQueue == 0 && m.nLarvae <= 0)
      ++g.nWaiting;
  }
  std::sort(g.army.begin(), g.army.end(), [](const Kind &a, const Kind &b) { return a.nType < b.nType; });
  for (std::vector<Kind> *pKinds : {&g.chosen, &g.army})
    for (Kind &k : *pKinds)
      k.fLife /= k.nCount;
  if (nMe < PORT_HUD_PLAYERS)
    PortHudLosses(nMe, &g.nLost, &g.nLostWorth, &g.nKilled, &g.nKilledWorth);
  static unsigned s_nSerial, s_nAlertAt;
  static bool s_bAlert;
  PortHudEvent events[64];
  for (int n; (n = PortHudEventsSince(s_nSerial, events, 64)) > 0;)
    for (int i = 0; i < n; ++i) {
      s_nSerial = events[i].nSerial;
      if (events[i].nKind == PORT_HUD_GAME_START)
        s_bAlert = false;
      else if (events[i].nKind == PORT_HUD_ALERT_ATTACK)
        s_bAlert = true, s_nAlertAt = events[i].nFrame;
    }
  if (s_bAlert && g_st.nFrame >= s_nAlertAt)
    g.nAlertAgo = static_cast<int>((g_st.nFrame - s_nAlertAt) * 42 / 1000);
  g_game = std::move(g);
}

// What came in and went out, every two seconds of the game.
struct Sample {
  unsigned nFrame;
  int nMined, nHave;
};
const unsigned SAMPLE = 48;
std::vector<Sample> g_samples;
struct Flow {
  int nIn, nOut;
};
std::vector<Flow> g_flow;

Flow FlowNow(void)
{
  Flow f = {0, 0};
  if (g_samples.size() < 6)
    return f;
  const Sample &b = g_samples.back();
  const Sample *a = &g_samples.front();
  for (const Sample &s : g_samples)
    if (b.nFrame - s.nFrame >= MINUTE)
      a = &s;
  const double k = static_cast<double>(MINUTE) / SDL_max(1u, b.nFrame - a->nFrame);
  f.nIn = static_cast<int>((b.nMined - a->nMined) * k + 0.5);
  f.nOut = static_cast<int>(SDL_max(0, (b.nMined - a->nMined) - (b.nHave - a->nHave)) * k + 0.5);
  return f;
}

// ---------------------------------------------------------------------------
// Drawing.

struct Box {
  float x, y, w, h;
  bool Has(float px, float py) const { return px >= x && py >= y && px <= x + w && py <= y + h; }
};
Box Inside(const Box &b, float m) { return Box{b.x + m, b.y + m, b.w - 2 * m, b.h - 2 * m}; }
Box Across(const Box &b, int n, int i, float fGap)
{
  const float w = (b.w - fGap * (n - 1)) / n;
  return Box{b.x + i * (w + fGap), b.y, w, b.h};
}

// The plates' design and the colours its style gives.
struct Plates {
  std::string key;
  bool bOk = false;
  HudDesign design;
  HudPlayer player;
  HudEnv env;
  std::vector<std::string> errors, warnings;
  unsigned nLoads = 0, nSerial = 0;
  int nWidth = 0, nHeight = 0;
  Uint64 nLastMs = 0;
};
Plates *g_pPlates;
struct Look {
  UiColor text, label, figure, lcd, lamp, lampHot, lit, litDeep, litLine, plain, plainDeep, plainLine;
};
Look C;
const UiColor kWarn = {1.0f, 0.76f, 0.29f, 1}, kBad = {1.0f, 0.35f, 0.28f, 1}, kOver = {1.0f, 0.48f, 0.42f, 1},
              kWell = {0.02f, 0.027f, 0.04f, 1};
float g_fK = 1, g_fX = 0, g_fY = 0;  // pixels a unit, and the design's corner

float X(float x) { return g_fX + x * g_fK; }
float Y(float y) { return g_fY + y * g_fK; }
UiColor Faint(UiColor c, float a) { return UiColor{c.r, c.g, c.b, c.a * a}; }
UiColor LifeColour(float f) { return f > 0.66f ? UiColor{0.25f, 0.82f, 0.48f, 1} : f > 0.33f ? kWarn : kBad; }

void Fill(const Box &b, UiColor c) { UiFill(X(b.x), Y(b.y), b.w * g_fK, b.h * g_fK, c); }
void Bar(float x, float y, float w, float h, float f, UiColor c)
{
  Fill(Box{x, y, w, h}, kWell);
  Fill(Box{x, y, w * SDL_clamp(f, 0.0f, 1.0f), h}, c);
}

enum { LEFT, MIDDLE, RIGHT };
// Text with its middle at y; past fMost wide it is made smaller, and then cut.
void Text(std::string s, float x, float y, float fSize, UiColor c, int nAlign = LEFT, float fMost = 0, bool bBold = false)
{
  const UiFace face = bBold ? UI_FACE_PETCH_BOLD : UI_FACE_PETCH_SEMI;
  float fPx = fSize * g_fK, w = UiTextWidth(face, fPx, 0, s.c_str());
  if (fMost > 0 && w > fMost * g_fK) {
    fPx = SDL_max(SDL_min(fPx, 14 * g_fK), fPx * fMost * g_fK / w * 0.98f);
    w = UiTextWidth(face, fPx, 0, s.c_str());
    while (w > fMost * g_fK && s.size() > 4) {
      if (s.size() > 3 && s.compare(s.size() - 3, 3, "\xE2\x80\xA6") == 0)
        s.resize(s.size() - 3);
      do
        s.pop_back();
      while (!s.empty() && (static_cast<unsigned char>(s.back()) & 0xC0) == 0x80);
      if (!s.empty() && static_cast<unsigned char>(s.back()) >= 0xC0)
        s.pop_back();
      s += "\xE2\x80\xA6";
      w = UiTextWidth(face, fPx, 0, s.c_str());
    }
  }
  float fAscent = 0, fDescent = 0, fGap = 0;
  UiFontMetrics(face, fPx, &fAscent, &fDescent, &fGap);
  UiText(X(x) - (nAlign == MIDDLE ? w / 2 : nAlign == RIGHT ? w : 0), Y(y) + (fAscent + fDescent) / 2, face, fPx, 0, c, s.c_str());
}
void Text(int n, float x, float y, float fSize, UiColor c, int nAlign = LEFT, float fMost = 0, bool bBold = true)
{
  std::string s = std::to_string(n);
  for (int i = static_cast<int>(s.size()) - 3; i > (n < 0 ? 1 : 0); i -= 3)
    s.insert(static_cast<size_t>(i), ",");
  Text(s, x, y, fSize, c, nAlign, fMost, bBold);
}

// A cell in the console's own colours, its top right and bottom left corners cut.
enum { NONE, PLAIN, LIT, HOT };
void Cell(const Box &b, int nState, float fCut = 9)
{
  const bool bLit = nState == LIT || nState == HOT;
  const float a = nState == NONE ? 0.35f : 1.0f, x = X(b.x), y = Y(b.y), w = b.w * g_fK, h = b.h * g_fK, k = fCut * g_fK;
  UiGradient(x, y, w, h, Faint(bLit ? C.lit : C.plain, a), Faint(bLit ? C.litDeep : C.plainDeep, a), false, -k);
  if (nState == HOT) {
    UiRing(x - 5 * g_fK, y - 5 * g_fK, w + 10 * g_fK, h + 10 * g_fK, Faint(C.lamp, 0.16f), -k, 5 * g_fK);
    UiRing(x - 2.5f * g_fK, y - 2.5f * g_fK, w + 5 * g_fK, h + 5 * g_fK, Faint(C.lamp, 0.28f), -k, 2.5f * g_fK);
  }
  UiRing(x, y, w, h, Faint(nState == HOT ? C.lampHot : nState == LIT ? C.lamp : C.plainLine, a), -k,
         (nState == HOT ? 3.0f : 1.4f) * g_fK);
}

// A unit's wireframe, one colour for its health.
void Wire(int nType, float x, float y, float fSide, float fLife = 1)
{
  PortWireDraw(nType, X(x), Y(y), fSide * g_fK, LifeColour(fLife));
}

// A type's name without its race: "Marine".
std::string NameOf(int nType) { return PortHudUnitName(nType); }

// A controller's button, its picture or its name, from x on; how wide it is.
float Button(int nButton, float x, float y, float h, bool bDraw = true)
{
  if (nButton < 0)
    return 0;
  if ((nButton > PAD_NORTH && nButton < PAD_LB) || nButton == PAD_L3 || nButton == PAD_R3) {
    const std::string s = PortPadButtonName(PortPadNow(), nButton);
    if (bDraw)
      Text(s, x, y, h * 0.72f, C.lampHot);
    return UiTextWidth(UI_FACE_PETCH_SEMI, h * 0.72f * g_fK, 0, s.c_str()) / g_fK;
  }
  const int n = PortPadLetter(nButton);
  if (bDraw)
    FrontKit::PadIconDraw(n, X(x), Y(y - h / 2), h * g_fK, false, 1.0f);
  return FrontKit::PadIconWidth(n) * h;
}
// The button that does an action by itself, -1 for none.
int ButtonOf(int nAct)
{
  if (PortPadConnected())
    for (const PortPadRule &r : PortPadWorn().rules)
      if (r.nAct == nAct && r.nHow == PAD_PRESS && r.nWith < 0)
        return r.nButton;
  return -1;
}

// The marks on the tabs and the keys, r units from the middle to an edge.
void Line(float x0, float y0, float x1, float y1, UiColor c, float w) { UiLine(X(x0), Y(y0), X(x1), Y(y1), c, w * g_fK); }
void Frame(const Box &b, UiColor c, float w) { UiRing(X(b.x), Y(b.y), b.w * g_fK, b.h * g_fK, c, 0, w * g_fK); }
void Disc(float x, float y, float r, UiColor c) { UiFill(X(x - r), Y(y - r), 2 * r * g_fK, 2 * r * g_fK, c, r * g_fK); }
void Mark(int nId, float x, float y, float r, UiColor c)
{
  const float w = r * 0.14f;
  auto box = [&](float a, float b, float bw, float bh) { Frame(Box{x + a * r, y + b * r, bw * r, bh * r}, c, w); };
  auto fill = [&](float a, float b, float bw, float bh) { Fill(Box{x + a * r, y + b * r, bw * r, bh * r}, c); };
  auto line = [&](float a, float b, float d, float e) { Line(x + a * r, y + b * r, x + d * r, y + e * r, c, w); };
  switch (nId) {
    case MAP:
      box(-1, -0.85f, 2, 1.7f);
      line(-1, 0.2f, -0.3f, -0.25f);
      line(-0.3f, -0.25f, 0.2f, 0.3f);
      line(0.2f, 0.3f, 1, -0.3f);
      fill(0.3f, -0.6f, 0.32f, 0.32f);
      break;
    case ORDERS:
      for (int i = 0; i < 9; ++i)
        fill(-0.9f + (i % 3) * 0.66f, -0.9f + (i / 3) * 0.66f, 0.48f, 0.48f);
      break;
    case BUILD:
      box(-1, -0.2f, 2, 1.05f);
      line(-1, -0.2f, -0.3f, -0.85f);
      line(-0.3f, -0.85f, -0.3f, -0.2f);
      line(-0.3f, -0.2f, 0.4f, -0.85f);
      line(0.4f, -0.85f, 0.4f, -0.2f);
      fill(-0.7f, 0.25f, 0.9f, 0.25f);
      break;
    case INCOME:
      fill(-0.9f, 0.2f, 0.34f, 0.7f);
      fill(-0.4f, -0.15f, 0.34f, 1.05f);
      fill(0.1f, 0, 0.34f, 0.9f);
      fill(0.6f, -0.75f, 0.34f, 1.65f);
      break;
    case GROUPS:
      for (int i = 0; i < 4; ++i)
        box(i % 2 ? 0.1f : -1, i / 2 ? 0.15f : -0.85f, 0.85f, 0.75f);
      break;
    case CHOSEN:
      for (int i = 0; i < 4; ++i) {
        const float a = i % 2 ? 1.0f : -1.0f, b = i / 2 ? 1.0f : -1.0f;
        line(a, b, a, b * 0.4f);
        line(a, b, a * 0.4f, b);
      }
      Disc(x, y, r * 0.3f, c);
      break;
    case AUTO: {  // round, with a point on its end
      float fX = 0.86f * sinf(-4.1f), fY = -0.86f * cosf(-4.1f);
      for (int i = 1; i <= 20; ++i) {
        const float t = -4.1f + i * 0.25f, fToX = 0.86f * sinf(t), fToY = -0.86f * cosf(t);
        line(fX, fY, fToX, fToY);
        fX = fToX;
        fY = fToY;
      }
      line(fX + 0.04f, fY + 0.04f, fX + 0.04f, fY - 0.56f);
      line(fX + 0.04f, fY + 0.04f, fX - 0.56f, fY + 0.04f);
      break;
    }
    default:  // three soldiers
      for (int i = 0; i < 3; ++i) {
        const float a = i == 0 ? -0.62f : i == 1 ? 0.62f : 0.0f, b = i == 2 ? -0.45f : 0.1f;
        Disc(x + a * r, y + b * r, 0.25f * r, c);
        UiFill(X(x + (a - 0.42f) * r), Y(y + (b + 0.36f) * r), 0.84f * r * g_fK, 0.42f * r * g_fK, c, 0.2f * r * g_fK);
      }
  }
}

// ---------------------------------------------------------------------------
// The places a finger can go, as last drawn, the last on top.

enum { AT_TAB, AT_SMALL, AT_FOLLOW, AT_MAP, AT_ORDER, AT_KIND, AT_ARMY_KIND, AT_GROUP, AT_GROUPS_TURN, AT_ARMY, AT_IDLE, AT_ALERT, AT_MAKER };
struct Hit {
  int nWhat;
  int n;       // the tab, the card's place, the type, the group
  CUnit *p;    // a building, only compared until Alive gives it back
  Box b;
  bool Same(const Hit &o) const { return nWhat == o.nWhat && n == o.n && p == o.p; }
};
std::vector<Hit> g_hits;
struct Press {
  bool bOn = false, bDone = false;
  Hit hit = {};
  Uint64 nAt = 0, nAgain = 0;
};
Press g_press;
int g_nNeeds = -1;     // the grey order whose needs are shown, and until when
Uint64 g_nNeedsUntil;
int g_nLitPlace = -1;  // the order just tapped
Uint64 g_nLitUntil;
Hit g_last = {-1, 0, NULL, {}};  // the last tap, for one that comes twice
Uint64 g_nLastAt;

void At(int nWhat, int n, const Box &b, CUnit *p = NULL) { g_hits.push_back(Hit{nWhat, n, p, b}); }

// ---------------------------------------------------------------------------
// The pages.

void Tile(const Box &b, const char *pszName, const std::string &value, const std::string &sub, int nState = PLAIN)
{
  Cell(b, nState);
  Text(PortText(pszName), b.x + 12, b.y + b.h * 0.22f, 18, C.label, LEFT, b.w - 20);
  Text(value, b.x + 12, b.y + b.h * (sub.empty() ? 0.64f : 0.54f), SDL_min(34.0f, b.h * 0.38f), nState == LIT ? C.lampHot : C.figure,
       LEFT, b.w - 22, true);
  if (!sub.empty())
    Text(sub, b.x + 12, b.y + b.h * 0.83f, 18, C.label, LEFT, b.w - 20);
}
std::string Num(int n)
{
  std::string s = std::to_string(n);
  for (int i = static_cast<int>(s.size()) - 3; i > 0; i -= 3)
    s.insert(static_cast<size_t>(i), ",");
  return s;
}

// The army, the idle workers and the last alert, each a button.
void Three(const Box &b, bool bSay)
{
  const Box a = Across(b, 3, 0, 7), i = Across(b, 3, 1, 7), l = Across(b, 3, 2, 7);
  Tile(a, PT_("Whole army"), Num(g_game.nArmy), bSay && HxRules() ? PortText("tap to select") : "");
  Tile(i, PT_("Idle workers"), Num(g_st.nIdleWorkers), !bSay ? "" : g_st.nIdleWorkers > 0 ? PortText("tap: next one") : PortText("none"),
       g_st.nIdleWorkers > 0 ? LIT : PLAIN);
  // {0} seconds since the last alert
  Tile(l, PT_("Last alert"), g_game.nAlertAgo >= 0 ? PortTextF("{0} s ago", {Num(g_game.nAlertAgo)}) : std::string(PortText("None")),
       bSay && g_game.nAlertAgo >= 0 ? PortText("tap to look") : "");
  At(AT_ARMY, 0, a);
  At(AT_IDLE, 0, i);
  At(AT_ALERT, 0, l);
}

void DrawMap(const Box &b, bool bLive)
{
  const float s = SDL_min(b.w, b.h);
  const Box m = {b.x + (b.w - s) / 2, b.y, s, s};
  PortHudMinimap(X(m.x), Y(m.y), s * g_fK);
  if (bLive)
    At(AT_MAP, 0, m);
}

void KindBox(const Box &b, const Kind &k, bool bLit)
{
  Cell(b, bLit ? LIT : PLAIN);
  const float s = SDL_min(b.w * 0.56f, b.h * 0.62f);
  Wire(k.nType, b.x + 5, b.y + 8, s, k.fLife);
  Text(k.nCount, b.x + b.w - 8, b.y + b.h * 0.34f, b.w < 100 ? 27.0f : 34.0f, bLit ? C.lampHot : C.figure, RIGHT);
  Text(NameOf(k.nType), b.x + 10, b.y + b.h * 0.78f, 18, C.label, LEFT, b.w - 18);
  Bar(b.x + 10, b.y + b.h - 13, b.w - 20, 5, k.fLife, LifeColour(k.fLife));
}

// The kinds chosen, the one whose orders are shown lit.
void Kinds(const Box &b, bool bLive)
{
  const int n = static_cast<int>(g_game.chosen.size());
  if (n == 0) {
    Text(PortText("Nothing selected"), b.x + 8, b.y + b.h / 2, 22, C.label);
    return;
  }
  const float w = SDL_min(150.0f, (b.w - 7 * (n - 1)) / n);
  for (int i = 0; i < n; ++i) {
    const Kind &k = g_game.chosen[i];
    const Box q = {b.x + i * (w + 7), b.y, w, b.h};
    const bool bOn = i == g_game.nKind;
    Cell(q, bOn ? LIT : PLAIN);
    Wire(k.nType, q.x + 6, q.y + 5, SDL_min(b.h - 26, w * 0.6f), k.fLife);
    Text(k.nCount, q.x + w - 12, q.y + b.h * 0.36f, 32, bOn ? C.lampHot : C.figure, RIGHT, w * 0.5f);
    Bar(q.x + 10, q.y + b.h - 14, w - 20, 5, k.fLife, LifeColour(k.fLife));
    if (bLive)
      At(AT_KIND, k.nType, q);
  }
}

// The order lit: the one the wheel's stick is on, the one just tapped, or the light a button moves.
int HotPlace(void)
{
  const PortPadView &v = PortPadShown();
  if (v.bRing)
    return v.nPick;
  if (g_nLitPlace >= 0 && SDL_GetTicks() < g_nLitUntil)
    return g_nLitPlace;
  return ButtonOf(PAD_ACT_CARDGIVE) >= 0 ? v.nLight : -1;
}
bool Aiming(void) { return target_is_on() != 0 || placebox_is_on() != 0; }

void Order(int nPlace, const PortHudButton &c, const Box &b, int nHot, bool bSmall)
{
  const bool bHot = nPlace == nHot && c.bShown;
  Cell(b, !c.bShown ? NONE : bHot ? HOT : PLAIN, SDL_min(12.0f, b.h * 0.12f));
  if (!c.bShown)
    return;
  const float a = c.bEnabled ? 1.0f : 0.38f;
  const std::string name = PortHudCardName(c);
  const bool bPriced = PortHudPriced(c);
  if (bSmall) {
    const float s = SDL_min(b.w * 0.72f, b.h * 0.8f);
    PortHudIcon(c.nIcon, X(b.x + (b.w - s) / 2), Y(b.y + (b.h - s) / 2), s * g_fK, UiColor{1, 1, 1, a});
    return;
  }
  // a name too long for the cell takes two lines, parted where they come out most alike
  const UiColor ink = Faint(bHot ? C.lampHot : C.text, c.bEnabled ? 1 : 0.5f);
  const float fSize = SDL_clamp(b.h * 0.17f, 18.0f, 24.0f);
  size_t nPart = std::string::npos;
  if (UiTextWidth(UI_FACE_PETCH_SEMI, fSize * g_fK, 0, name.c_str()) > (b.w - 12) * g_fK * (bPriced ? 1.12f : 1.0f))
    for (size_t i = name.find(' '); i != std::string::npos; i = name.find(' ', i + 1))
      if (nPart == std::string::npos || SDL_max(i, name.size() - i) < SDL_max(nPart, name.size() - nPart))
        nPart = i;
  const bool bTwo = nPart != std::string::npos;
  const float f = SDL_max(16.0f, fSize * 0.84f), hPrice = SDL_min(34.0f, b.h * 0.26f);
  const float fLines = bPriced ? b.h - hPrice - 7 - f * 1.6f : b.h * 0.69f;
  const float z = SDL_min(b.w * 0.62f, bPriced && bTwo ? fLines - f * 0.5f - b.h * 0.03f : b.h * (bPriced ? 0.46f : bTwo ? 0.52f : 0.62f));
  PortHudIcon(c.nIcon, X(b.x + (b.w - z) / 2), Y(b.y + b.h * (bPriced ? 0.03f : bTwo ? 0.05f : 0.07f)), z * g_fK, UiColor{1, 1, 1, a});
  if (bTwo) {
    Text(name.substr(0, nPart), b.x + b.w / 2, b.y + fLines, f, ink, MIDDLE, b.w - 10);
    Text(name.substr(nPart + 1), b.x + b.w / 2, b.y + fLines + f * 1.02f, f, ink, MIDDLE, b.w - 10);
  } else {
    Text(name, b.x + b.w / 2, b.y + b.h * (bPriced ? 0.6f : 0.83f), fSize, ink, MIDDLE, b.w - 12);
  }
  if (bPriced) {
    const float h = hPrice, x = b.x + 5, y = b.y + b.h - h - 5, w = b.w - 10;
    UiGradient(X(x), Y(y), w * g_fK, h * g_fK, UiRgb(0x03060A), UiRgb(0x0D1620), false, -h * 0.28f * g_fK);
    UiRing(X(x), Y(y), w * g_fK, h * g_fK, Faint(C.litLine, 0.55f), -h * 0.28f * g_fK, SDL_max(1.0f, g_fK));
    PortHudPrices(c, X(x + w / 2), Y(y + h * 0.53f), h * 0.76f * g_fK, w * 0.92f * g_fK, Faint(C.lcd, c.bEnabled ? 1 : 0.5f),
                  c.bEnabled ? PortHudDress("short", 0xFF7A6A) : Faint(C.lcd, 0.5f));
  }
  if (bHot) {
    const PortPadView &v = PortPadShown();
    const float h = b.w > 130 ? 30.0f : 24.0f;
    Button(v.bRing ? v.nGive : ButtonOf(PAD_ACT_CARDGIVE), b.x + (b.w > 130 ? 8 : 3), b.y + (b.w > 130 ? 21 : 15), h);
  }
  At(AT_ORDER, nPlace, b);
}

void Orders(const Box &b, bool bSmall)
{
  const PortHudButton *aCard = g_st.aCard;
  const int nHot = HotPlace();
  bool bAny = false;
  for (int i = 0; i < 9; ++i)
    bAny = bAny || aCard[i].bShown;
  if (PortLowNow().bWheel && !bSmall) {
    // round as the wheel above is, the middle's units in the middle
    int anPlace[9];
    PortHudButton aRing[9];
    const int nRound = PortPadRing(anPlace, aRing);
    const float s = SDL_min(b.w, b.h), z = s * (nRound > 8 ? 0.235f : 0.265f), q = s / 2 - z / 2 - 5, cx = b.x + b.w / 2, cy = b.y + b.h / 2;
    const float kx = SDL_min(1.25f, (b.w / 2 - z / 2 - 5) / q);
    for (int i = 0; i < nRound; ++i) {
      const float a = i * 2 * 3.14159265f / nRound, k = nRound == 8 && i % 2 != 0 ? 1.1f : 1.0f;
      PortHudButton none = {};
      Order(anPlace[i], anPlace[i] >= 0 ? aRing[anPlace[i]] : none,
            Box{cx + sinf(a) * q * kx * k - z / 2, cy - cosf(a) * q * k - z / 2, z, z}, nHot, false);
    }
    if (!g_game.chosen.empty()) {
      const Kind &k = g_game.chosen[g_game.nKind];
      Wire(k.nType, cx - z * 0.42f, cy - z * 0.55f, z * 0.84f, k.fLife);
      Text(k.nCount, cx, cy + z * 0.46f, 26, C.figure, MIDDLE);
    }
  } else {
    const float fGap = bSmall ? 4.0f : 7.0f, w = (b.w - fGap * 4) / 3, h = (b.h - fGap * 4) / 3;
    for (int i = 0; i < 9; ++i)
      Order(i, aCard[i], Box{b.x + fGap + (i % 3) * (w + fGap), b.y + fGap + (i / 3) * (h + fGap), w, h}, nHot, bSmall);
  }
  if (!bAny && !bSmall) {
    Fill(Box{b.x + 8, b.y + b.h / 2 - 34, b.w - 16, 68}, UiColor{0.016f, 0.027f, 0.04f, 0.82f});
    Text(PortText("Select units above, and their orders are here"), b.x + b.w / 2, b.y + b.h / 2, 21, C.label, MIDDLE, b.w - 40);
  }
}

// One line on what the next press does: words, with a button in the place of each {n}.
void Line(const Box &b)
{
  if (g_st.nSelected == 0)
    return;
  std::string words;
  int anButton[2] = {-1, -1};
  bool bHot = false;
  if (PortPadShown().bRing) {
    // {0} and {1} are a controller's buttons
    words = PortText("Tilt to an order, {0} gives it. The wheel stays while {1} is held.");
    anButton[0] = PortPadShown().nGive;
    anButton[1] = ButtonOf(PAD_ACT_WHEEL);
  } else if (Aiming()) {
    words = PortText("Aim above, then {0} gives the order.");
    anButton[0] = ButtonOf(PAD_ACT_CHOOSE);
    bHot = true;
  } else if (ButtonOf(PAD_ACT_CARDGIVE) >= 0) {
    words = PortText("{0} gives the lit order. Or tap one.");
    anButton[0] = ButtonOf(PAD_ACT_CARDGIVE);
  } else if (ButtonOf(PAD_ACT_WHEEL) >= 0) {
    words = PortText("Tap an order here, or hold {0} for the wheel above.");
    anButton[0] = ButtonOf(PAD_ACT_WHEEL);
  } else {
    words = PortText("Tap an order.");
  }
  struct Part {
    std::string s;
    int nButton;
    float w;
  };
  std::vector<Part> parts;
  float w = 0;
  for (size_t i = 0; i < words.size();) {
    const size_t n = words.find('{', i);
    if (n > i) {
      const std::string s = words.substr(i, n == std::string::npos ? n : n - i);
      parts.push_back(Part{s, -1, UiTextWidth(UI_FACE_PETCH_SEMI, 20 * g_fK, 0, s.c_str()) / g_fK});
    }
    if (n == std::string::npos || n + 2 >= words.size())
      break;
    const int nButton = anButton[words[n + 1] == '1' ? 1 : 0];
    parts.push_back(Part{std::string(), nButton, Button(nButton, 0, 0, 27, false)});
    i = n + 3;
  }
  for (const Part &p : parts)
    w += p.w;
  const float k = SDL_min(1.0f, (b.w - 12) / SDL_max(1.0f, w));
  float x = b.x + (b.w - w * k) / 2;
  for (const Part &p : parts) {
    if (p.s.empty())
      Button(p.nButton, x, b.y + b.h / 2, 27 * k);
    else
      Text(p.s, x, b.y + b.h / 2, 20 * k, bHot ? C.lampHot : C.label);
    x += p.w * k;
  }
}

// Five control groups, each with up to three kinds of its units, the strongest the largest, and a key
// for the other five.
void Groups(const Box &b, bool bLive)
{
  const float KEY = 50, Z = 22, m = 7;
  const Box five = {b.x, b.y, b.w - KEY - 7, b.h}, key = {b.x + b.w - KEY, b.y, KEY, b.h};
  int nUsed = 0;
  for (int i = 0; i < 5; ++i)
    nUsed += g_st.anGroups[((g_bLateGroups ? 0 : 5) + i + 1) % 10] > 0;
  Cell(key, PLAIN);
  Text(std::string(g_bLateGroups ? "1\xE2\x80\x93" "5" : "6\xE2\x80\x93" "0"), key.x + KEY / 2, key.y + key.h * (nUsed > 0 ? 0.36f : 0.5f), 21, C.text, MIDDLE,
       KEY - 6, true);
  if (nUsed > 0)  // {0} how many of the groups not in view have units
    Text(PortTextF("{0} used", {std::to_string(nUsed)}), key.x + KEY / 2, key.y + key.h * 0.7f, 16, C.label, MIDDLE, KEY - 5);
  if (bLive)
    At(AT_GROUPS_TURN, 0, key);
  for (int k = 0; k < 5; ++k) {
    const int i = (g_bLateGroups ? 5 : 0) + k, g = (i + 1) % 10;
    const PortHudKind *pKinds = g_st.aGroupKinds[g];
    const Box q = Across(five, 5, k, 7);
    const bool bHas = g_st.anGroups[g] > 0, bChosen = g_st.abGroupChosen[g], bTall = q.h > q.w * 1.4f;
    const UiColor count = bChosen ? C.lampHot : C.figure;
    Cell(q, bChosen ? LIT : bHas ? PLAIN : NONE);
    if (bHas) {
      const bool bMany = pKinds[1].nCount > 0;
      const float fTop = bTall ? Z * 1.15f : Z * 0.2f, h = q.h - fTop - m, w = q.w - 2 * m, w0 = bMany ? w * 0.6f : w, s = SDL_min(h, w0);
      Wire(pKinds[0].nType, q.x + m + (w0 - s) / 2, q.y + fTop + (h - s) / 2, s);
      for (int n = 1; n < PORT_HUD_GROUP_KINDS && pKinds[n].nCount > 0; ++n) {
        const float hk = h / 2, sk = SDL_min(hk * 0.94f, w * 0.4f), y = q.y + fTop + (n - 1) * hk;
        Wire(pKinds[n].nType, q.x + q.w - m - sk, y + (hk - sk) / 2, sk);
        Text(pKinds[n].nCount, q.x + q.w - m * 0.8f, y + hk - Z * 0.36f, Z * 0.8f, count, RIGHT);
      }
      Text(pKinds[0].nCount, q.x + m + w0, q.y + q.h - m - Z * 0.45f, Z, count, RIGHT);
      Text(g, q.x + m, q.y + Z * 0.72f, Z, C.lamp);
    } else {
      Text(g, q.x + q.w / 2, q.y + q.h / 2, Z * 1.15f, C.label, MIDDLE);
    }
    if (q.h > 90)
      for (const PortPadRule &r : PortPadWorn().rules)
        if (PortPadConnected() && r.nAct == PAD_ACT_GROUP + i && r.nHow == PAD_PRESS) {
          float x = q.x + 6;
          if (r.nWith >= 0)
            x += Button(r.nWith, x, q.y + q.h - 16, 20) + 3;
          Button(r.nButton, x, q.y + q.h - 16, 20);
          break;
        }
    if (bLive)
      At(AT_GROUP, i, q);
  }
}

void Army(const Box &b, bool bLive, bool bWide)
{
  const Game &g = g_game;
  const int n = static_cast<int>(g.army.size());
  // {0} what units cost, minerals and gas together; {0} the supply the army takes
  const std::string lost = PortTextF("worth {0}", {Num(g.nLostWorth)}), killed = PortTextF("worth {0}", {Num(g.nKilledWorth)});
  const std::string supply = PortTextF("supply {0}", {Num(g.nArmySupply)});
  if (bWide) {
    const Box l = {b.x, b.y, b.w * 0.44f, b.h}, r = {b.x + b.w * 0.44f + 8, b.y, b.w * 0.56f - 8, b.h};
    Tile(Across(l, 3, 0, 7), PT_("Army"), Num(g.nArmy), supply);
    Tile(Across(l, 3, 1, 7), PT_("Lost"), Num(g.nLost), lost);
    Tile(Across(l, 3, 2, 7), PT_("Killed"), Num(g.nKilled), killed);
    const int nShown = SDL_min(n, 6);
    for (int i = 0; i < nShown; ++i) {
      const Box q = Across(r, SDL_max(3, nShown), i, 7);
      KindBox(q, g.army[i], g.army[i].bChosen);
      if (bLive)
        At(AT_ARMY_KIND, g.army[i].nType, q);
    }
    if (n == 0)
      Text(PortText("No army yet"), r.x + r.w / 2, r.y + r.h / 2, 22, C.label, MIDDLE);
    return;
  }
  const float fHead = SDL_min(94.0f, b.h * 0.2f), fFoot = SDL_min(104.0f, b.h * 0.2f);
  const Box t = {b.x, b.y, b.w, fHead};
  Tile(Across(t, 4, 0, 7), PT_("Army"), Num(g.nArmy), supply);
  Tile(Across(t, 4, 1, 7), PT_("Worth"), Num(g.nArmyWorth), PortText("with gas"));
  Tile(Across(t, 4, 2, 7), PT_("Lost"), Num(g.nLost), lost);
  Tile(Across(t, 4, 3, 7), PT_("Killed"), Num(g.nKilled), killed);
  // a row a kind, in two columns once they would be too low to read
  const float y = b.y + fHead + 8, h = b.h - fHead - fFoot - 16;
  const int nCols = n > 5 ? 2 : 1, nRows = SDL_max(3, (n + nCols - 1) / nCols);
  const float fRow = SDL_min(96.0f, (h - 7 * (nRows - 1)) / nRows), fCol = (b.w - 7 * (nCols - 1)) / nCols;
  for (int i = 0; i < n; ++i) {
    const Kind &k = g.army[i];
    const Box q = {b.x + (i % nCols) * (fCol + 7), y + (i / nCols) * (fRow + 7), fCol, fRow};
    Cell(q, k.bChosen ? LIT : PLAIN);
    const float s = q.h - 10, x = q.x + s + 22, w = fCol * 0.42f;
    Wire(k.nType, q.x + 8, q.y + 5, s, k.fLife);
    Text(NameOf(k.nType), x, q.y + q.h * 0.34f, 25, C.text, LEFT, fCol - s - 90);
    Bar(x, q.y + q.h * 0.66f, w, 9, k.fLife, LifeColour(k.fLife));
    if (nCols == 1)
      Text(PortTextF("{0}% health", {std::to_string(static_cast<int>(k.fLife * 100 + 0.5f))}), x + w + 14, q.y + q.h * 0.7f, 18, C.label);
    Text(k.nCount, q.x + q.w - 18, q.y + q.h / 2, SDL_min(42.0f, q.h * 0.6f), k.bChosen ? C.lampHot : C.figure, RIGHT);
    if (bLive)
      At(AT_ARMY_KIND, k.nType, q);
  }
  if (n == 0)
    Text(PortText("No army yet"), b.x + b.w / 2, y + h / 2, 24, C.label, MIDDLE);
  Groups(Box{b.x, b.y + b.h - fFoot, b.w, fFoot}, bLive);
}

std::string MakerName(const Make &m)
{
  int nOf = 0;
  for (const Make &o : g_game.makers)
    nOf += o.nType == m.nType;
  return NameOf(m.nType) + (nOf > 1 ? " " + std::to_string(m.nIndex) : "");
}

// A building that makes units: what it makes, its queue, and how far the first is. A tap selects it.
void Maker(const Box &b, const Make &m, bool bLive, bool bWide)
{
  Cell(b, m.bChosen ? LIT : PLAIN);
  const float s = bWide ? SDL_min(54.0f, b.h * 0.36f) : b.h * 0.56f, x = b.x + s + 18, w = b.w - s - 26;
  const bool bIdle = m.nQueue == 0 && m.nLarvae <= 0;
  Wire(m.nType, b.x + 8, b.y + 6, s);
  Text(MakerName(m), x, b.y + (bWide ? 22 : b.h * 0.24f), bWide ? 18.0f : 23.0f, C.text, LEFT, w);
  const std::string makes = m.nQueue > 0     ? NameOf(m.anQueue[0])
                            : m.nLarvae > 0  ? PortTextF("Larvae: {0}", {std::to_string(m.nLarvae)})  // {0} how many
                            : m.nLarvae == 0 ? std::string(PortText("No larvae"))
                                             : std::string(PortText("Idle"));
  Text(makes, x, b.y + (bWide ? 44 : b.h * 0.47f), 18, bIdle ? kWarn : C.label, LEFT, w);
  if (m.nLarvae < 0 || m.nQueue > 0) {
    const float q = SDL_min(46.0f, (b.w - 20 - 4 * 5) / 5), y = b.y + b.h - (bWide ? 58 : b.h * 0.36f), h = SDL_min(q, b.h * 0.3f - 6);
    for (int i = 0; i < 5; ++i) {
      const Box c = {b.x + 10 + i * (q + 5), y, q, h};
      Fill(c, kWell);
      Frame(c, Faint(C.litLine, i < m.nQueue ? 1 : 0.25f), 1);
      if (i < m.nQueue)
        Wire(m.anQueue[i], c.x + (q - h) / 2, y, h);
    }
    Bar(b.x + 10, b.y + b.h - 13, b.w - 20, 5, m.fDone, C.lamp);
  }
  if (bLive)
    At(AT_MAKER, m.nType, b, m.pUnit);
}

void Build(const Box &b, bool bLive, bool bWide)
{
  const Game &g = g_game;
  const int n = static_cast<int>(g.makers.size());
  if (bWide) {
    const int nShown = SDL_min(n, 5);
    // those with nothing to make, then the rest, when they are not all in sight
    std::vector<int> order;
    for (int nPass = 0; nPass < 2; ++nPass)
      for (int i = 0; i < n; ++i)
        if (n <= 5 ? nPass == 0 : (g.makers[i].nQueue > 0 || g.makers[i].nLarvae > 0) == (nPass == 1))
          order.push_back(i);
    for (int i = 0; i < nShown; ++i)
      Maker(Across(b, SDL_max(3, nShown), i, 7), g.makers[order[i]], bLive, true);
    if (n == 0)
      Text(PortText("No building that makes units"), b.x + b.w / 2, b.y + b.h / 2, 22, C.label, MIDDLE);
    return;
  }
  const float fFoot = SDL_min(76.0f, b.h * 0.14f), h = b.h - fFoot - 8;
  const int nCols = n > 8 ? 3 : n > 4 ? 2 : 1, nMost = nCols * (nCols == 1 ? 4 : 5), nShown = SDL_min(n, nMost);
  const int nRows = SDL_max(1, (nShown + nCols - 1) / nCols);
  const float fRow = SDL_min(140.0f, h / nRows - 7), fCol = (b.w - 7 * (nCols - 1)) / nCols;
  for (int i = 0; i < nShown; ++i)
    Maker(Box{b.x + (i % nCols) * (fCol + 7), b.y + (i / nCols) * (fRow + 7), fCol, fRow}, g.makers[i], bLive, false);
  if (n == 0)
    Text(PortText("No building that makes units"), b.x + b.w / 2, b.y + h / 2, 24, C.label, MIDDLE);
  const Box f = {b.x, b.y + b.h - fFoot, b.w, fFoot}, l = Across(f, 2, 0, 7), r = Across(f, 2, 1, 7);
  const int nUsed = g_st.nSupplyUsed, nCap = g_st.nSupplyMax;
  Cell(l, PLAIN);
  Text(PortText("Supply"), l.x + 12, l.y + fFoot * 0.32f, 18, C.label);
  Text(std::to_string(nUsed) + " / " + std::to_string(nCap), l.x + l.w - 12, l.y + fFoot * 0.34f, 25, nUsed >= nCap ? kOver : C.figure, RIGHT, 0, true);
  Bar(l.x + 12, l.y + fFoot - 18, l.w - 24, 7, nCap > 0 ? static_cast<float>(nUsed) / nCap : 0, nUsed >= nCap - 4 ? kWarn : C.lamp);
  Cell(r, g.nRising >= 0 ? LIT : NONE);
  Text(g.nRising >= 0 ? NameOf(g.nRising) : std::string(PortText("Nothing being built")), r.x + 12, r.y + fFoot * 0.36f, 19,
       g.nRising >= 0 ? C.text : C.label, LEFT, r.w - 22);
  if (g.nRising >= 0)
    Bar(r.x + 12, r.y + fFoot - 18, r.w - 24, 7, g.fRising, C.lamp);
}

void Income(const Box &b, bool bLive, bool bWide)
{
  const Game &g = g_game;
  const Flow f = FlowNow();
  const int nIdle = g_st.nIdleWorkers;
  const float h = bWide ? b.h : SDL_min(104.0f, b.h * 0.2f);
  const Box t = {b.x, b.y, bWide ? b.w * 0.62f : b.w, h}, i3 = Across(t, 4, 3, 7);
  Tile(Across(t, 4, 0, 7), PT_("Minerals"), Num(f.nIn), PortText("a minute"));
  Tile(Across(t, 4, 1, 7), PT_("Spent"), Num(f.nOut), PortText("a minute"));
  Tile(Across(t, 4, 2, 7), PT_("Workers"), Num(g.nWorkers), PortTextF("{0} at work", {Num(SDL_max(0, g.nWorkers - nIdle))}));
  Tile(i3, PT_("Idle"), Num(nIdle), nIdle > 0 ? PortText("tap: next one") : PortText("none"), nIdle > 0 ? LIT : PLAIN);
  if (bLive)
    At(AT_IDLE, 0, i3);
  const Box c = bWide ? Box{b.x + b.w * 0.62f + 8, b.y, b.w * 0.38f - 8, b.h} : Box{b.x, b.y + h + 8, b.w, b.h - h - 16 - 150};
  Cell(c, PLAIN);
  int nTop = 400;
  for (const Flow &v : g_flow)
    nTop = SDL_max(nTop, SDL_max(v.nIn, v.nOut));
  const float x = c.x + 12, y = c.y + 34, w = c.w - 24, gh = c.h - 46;
  Text(PortText("In"), c.x + 12, c.y + 18, 18, C.lamp);
  Text(PortText("Out"), c.x + 62, c.y + 18, 18, kWarn);
  const int n = SDL_max(12, static_cast<int>(g_flow.size()));
  Text(n > 59 ? std::string(PortText("last 2 min")) : PortTextF("last {0} s", {std::to_string(n * 2)}), c.x + c.w - 12, c.y + 18, 18, C.label, RIGHT,
       c.w - 120);
  for (int k = 0; k < 2; ++k)
    for (size_t j = 1; j < g_flow.size(); ++j) {
      auto at = [&](size_t q, float *px, float *py) {
        *px = x + w * (static_cast<int>(q) + n - static_cast<int>(g_flow.size())) / (n - 1);
        *py = y + gh * (1 - static_cast<float>(k == 0 ? g_flow[q].nIn : g_flow[q].nOut) / nTop);
      };
      float x0, y0, x1, y1;
      at(j - 1, &x0, &y0);
      at(j, &x1, &y1);
      Line(x0, y0, x1, y1, k == 0 ? C.lamp : kWarn, 2.5f);
    }
  if (bWide)
    return;
  const Box d = {b.x, b.y + b.h - 150, b.w, 150};
  Cell(d, PLAIN);
  Text(PortText("What you have, by what it cost"), d.x + 12, d.y + 20, 18, C.label, LEFT, d.w - 24);
  const char *const apszNames[3] = {PT_("Workers"), PT_("Army"), PT_("Buildings")};
  const int anWorth[3] = {g.nWorkerWorth, g.nArmyWorth, g.nBuildingWorth};
  const UiColor aColours[3] = {C.lamp, C.lampHot, C.label};
  const float fAll = SDL_max(1.0f, static_cast<float>(anWorth[0] + anWorth[1] + anWorth[2]));
  float dx = d.x + 12;
  for (int k = 0; k < 3; ++k) {
    const float dw = (d.w - 24) * anWorth[k] / fAll, lx = d.x + 12 + k * (d.w - 24) / 3;
    Fill(Box{dx, d.y + 40, SDL_max(0.0f, dw - 3), 26}, aColours[k]);
    dx += dw;
    Fill(Box{lx, d.y + 86, 16, 16}, aColours[k]);
    Text(PortText(apszNames[k]), lx + 24, d.y + 95, 19, C.text, LEFT, (d.w - 24) / 3 - 30);
    Text(anWorth[k], lx + 24, d.y + 124, 25, C.figure);
  }
}

// What is selected, in the strip: one unit or building in full, several by kind, or with nothing the
// three ways to select something.
void Chosen(const Box &b, bool bLive)
{
  if (g_game.chosen.empty()) {
    Three(b, true);
    return;
  }
  const Kind &k = g_game.chosen[g_game.nKind];
  if (g_game.chosen.size() > 1 || (k.nCount > 1 && !Building(k.nType))) {
    Kinds(b, bLive);
    return;
  }
  const float s = b.h - 8, x = b.x + s + 22, f = g_st.nHpMax > 0 ? static_cast<float>(g_st.nHp) / g_st.nHpMax : 0;
  const bool bQueue = Building(k.nType) && (Maker(k.nType) || g_game.nChosenQueue > 0);
  const float fMost = bQueue ? b.x + b.w - 340 - 14 - x : 330;
  Wire(k.nType, b.x + 4, b.y + 4, s, f);
  Text(NameOf(k.nType) + (k.nCount > 1 ? ", " + std::to_string(k.nCount) : ""), x, b.y + b.h * 0.2f, 27, C.figure, LEFT, fMost);
  std::string life = Num(g_st.nHp) + " / " + Num(g_st.nHpMax);
  if (g_st.bShields)
    life += "   " + PortTextF("Shields {0}", {Num(g_st.nShields)});
  if (g_st.bEnergy)
    life += "   " + PortTextF("Energy {0}", {Num(g_st.nEnergy)});
  Text(life, x, b.y + b.h * 0.45f, 22, LifeColour(f), LEFT, fMost);
  Bar(x, b.y + b.h * 0.6f, SDL_min(260.0f, fMost), 8, f, LifeColour(f));
  if (bQueue) {
    const float z = 62;
    for (int i = 0; i < 5; ++i) {
      const Box q = {b.x + b.w - (5 - i) * (z + 6), b.y + 14, z, z};
      Cell(q, i < g_game.nChosenQueue ? LIT : NONE, 7);
      if (i < g_game.nChosenQueue)
        Wire(g_game.anChosenQueue[i], q.x + 5, q.y + 5, z - 10);
    }
    Bar(b.x + b.w - 5 * 68, b.y + 90, 5 * 68 - 6, 7, g_game.fChosenDone, C.lamp);
    Text(g_game.nChosenQueue > 0 ? PortTextF("Training, {0} of 5", {std::to_string(g_game.nChosenQueue)}) : std::string(PortText("Nothing in the queue")),
         b.x + b.w - 340, b.y + b.h - 24, 19, C.label);
  } else if (g_st.bKills) {
    Text(PortTextF("Kills {0}", {std::to_string(g_st.nKills)}), x, b.y + b.h * 0.82f, 20, C.label);
  }
}

bool Alarm(void) { return g_game.nAlertAgo >= 0 && g_game.nAlertAgo < 6 && SDL_GetTicks() / 450 % 2 == 0; }

void Tabs(const Box *pBoxes, const int *pIds, int nNow, bool bSide)
{
  bool bMap = false;
  for (int i = 0; i < 5; ++i)
    bMap = bMap || pIds[i] == MAP;
  for (int i = 0; i < 5; ++i) {
    const Box &b = pBoxes[i];
    const int nId = pIds[i];
    const bool bOn = i == nNow, bHot = Alarm() && (nId == MAP || (nId == ARMY && !bMap));
    const UiColor c = bHot ? kBad : bOn ? C.lampHot : C.label;
    std::string v;
    bool bIdle = false;
    if (nId == ARMY)
      v = Num(g_game.nArmy);
    else if ((nId == ORDERS || nId == CHOSEN) && g_st.nSelected > 0)
      v = Num(g_st.nSelected);
    else if (nId == BUILD || nId == INCOME) {
      const int n = nId == BUILD ? g_game.nWaiting : g_st.nIdleWorkers;
      bIdle = n > 0;
      if (bIdle)
        v = PortTextF("{0} idle", {Num(n)});  // {0} how many workers or buildings have nothing to do
    }
    const UiColor cv = bIdle ? kWarn : bOn ? C.lamp : C.label;
    if (bSide) {
      Mark(nId, b.x + b.w / 2, b.y + b.h * 0.33f, 21, c);
      Text(PortText(kNames[nId]), b.x + b.w / 2, b.y + b.h * 0.66f, 21, c, MIDDLE, b.w - 8);
      if (!v.empty())
        Text(v, b.x + b.w / 2, b.y + b.h * 0.86f, 18, cv, MIDDLE, b.w - 8);
    } else {
      Mark(nId, b.x + 27, b.y + b.h / 2, 15, c);
      Text(PortText(kNames[nId]), b.x + 50, b.y + b.h * (v.empty() ? 0.5f : 0.34f), 20, c, LEFT, b.w - 56);
      if (!v.empty())
        Text(v, b.x + 50, b.y + b.h * 0.7f, 18, cv, LEFT, b.w - 56);
    }
    At(AT_TAB, i, b);
  }
}

void Page(int nId, const Box &b, bool bPlainMap)
{
  switch (nId) {
    case MAP:
      if (bPlainMap) {
        DrawMap(b, true);
      } else {
        DrawMap(Box{b.x, b.y, b.w, b.h - 92}, true);
        Three(Box{b.x, b.y + b.h - 84, b.w, 84}, false);
      }
      break;
    case ORDERS:
      Kinds(Box{b.x + 7, b.y + 7, b.w - 14, 84}, true);
      Orders(Box{b.x, b.y + 92, b.w, b.h - 126}, false);
      Line(Box{b.x, b.y + b.h - 36, b.w, 32});
      break;
    case ARMY: Army(Inside(b, 7), true, false); break;
    case BUILD: Build(Inside(b, 7), true, false); break;
    default: Income(Inside(b, 7), true, false);
  }
}

// The boxes are tools/hud/export_low.mjs's plates.
void DrawPages(void)
{
  Box tabs[5];
  const float h = (H - 34 - 4 * 8) / 5;
  for (int i = 0; i < 5; ++i)
    tabs[i] = Box{15, 17 + i * (h + 8), 108, h};
  Tabs(tabs, kPages, PageNow(), true);
  Page(kPages[PageNow()], Box{160, 22, W - 182, H - 44}, false);
}

void DrawConsole(void)
{
  DrawMap(Box{24, 24, 340, 340}, true);
  Orders(Box{411, 24, 340, 340}, false);
  Box tabs[5];
  const float w = (W - 40 - 4 * 7) / 5;
  for (int i = 0; i < 5; ++i)
    tabs[i] = Box{20 + i * (w + 7), 402, w, 72};
  Tabs(tabs, kBay, g_nBay, false);
  const Box b = Inside(Box{24, 498, W - 48, 152}, 6);
  if (kBay[g_nBay] == CHOSEN && (PortPadShown().bRing || Aiming())) {
    Line(b);
    return;
  }
  switch (kBay[g_nBay]) {
    case CHOSEN: Chosen(b, true); break;
    case GROUPS: Groups(b, true); break;
    case ARMY: Army(b, true, true); break;
    case BUILD: Build(b, true, true); break;
    default: Income(b, true, true);
  }
}

void Small(int nId, const Box &r)
{
  const Box b = Inside(r, 5);
  switch (nId) {
    case MAP: DrawMap(b, false); break;
    case ORDERS: Orders(b, true); break;
    case ARMY:
      Mark(ARMY, b.x + 28, b.y + 30, 21, C.label);
      Text(g_game.nArmy, b.x + b.w - 6, b.y + 32, 46, C.figure, RIGHT);
      Text(PortTextF("Lost {0}", {Num(g_game.nLost)}), b.x + 6, b.y + 88, 21, C.label, LEFT, b.w - 12);
      Text(PortTextF("Killed {0}", {Num(g_game.nKilled)}), b.x + 6, b.y + 120, 21, C.label, LEFT, b.w - 12);
      break;
    default:
      for (int i = 0; i < 3 && i < static_cast<int>(g_game.makers.size()); ++i) {
        const Make &m = g_game.makers[i];
        const float y = b.y + 4 + i * 50;
        const bool bIdle = m.nQueue == 0 && m.nLarvae <= 0;
        Wire(m.nQueue > 0 ? m.anQueue[0] : m.nType, b.x + 2, y, 40);
        // {0} units waiting in a building's queue
        Text(m.nQueue > 0    ? PortTextF("{0} of 5", {std::to_string(m.nQueue)})
             : m.nLarvae > 0 ? PortTextF("Larvae: {0}", {std::to_string(m.nLarvae)})
                             : std::string(PortText("Idle")),
             b.x + 50, y + 14, 20, bIdle ? kWarn : C.text, LEFT, b.w - 54);
        Bar(b.x + 50, y + 31, b.w - 56, 6, m.fDone, C.lamp);
      }
  }
}

void DrawTrade(void)
{
  Page(kCards[BigNow()], Box{24, 24, 517, 521}, true);
  for (int i = 0, n = 0; i < 4; ++i) {
    if (i == BigNow())
      continue;
    const Box b = {584, 24 + n++ * 181.0f, 168, 159};
    Small(kCards[i], b);
    if (kCards[i] == MAP && Alarm())
      Frame(Box{b.x + 2, b.y + 2, b.w - 4, b.h - 4}, kBad, 4);
    At(AT_SMALL, i, b);
  }
  Box keys[8];
  const float w = (W - 40 - 7 * 7) / 8;
  for (int i = 0; i < 8; ++i)
    keys[i] = Box{20 + i * (w + 7), 583, w, 76};
  // over the plate's five keys, which are not where the groups' cells are
  Fill(Box{keys[0].x - 2, keys[0].y - 2, keys[4].x + w - keys[0].x + 4, 80}, kWell);
  Groups(Box{keys[0].x, keys[0].y, keys[4].x + w - keys[0].x, 76}, true);
  const int nIdle = g_st.nIdleWorkers;
  Mark(ARMY, keys[5].x + w / 2, 609, 16, C.text);
  Text(Num(g_game.nArmy), keys[5].x + w / 2, 641, 19, C.label, MIDDLE, w - 6);
  At(AT_ARMY, 0, keys[5]);
  Mark(INCOME, keys[6].x + w / 2, 609, 16, C.text);
  Text(PortTextF("{0} idle", {Num(nIdle)}), keys[6].x + w / 2, 641, 19, nIdle > 0 ? kWarn : C.label, MIDDLE, w - 6);
  At(AT_IDLE, 0, keys[6]);
  const UiColor c = PortLowFollows(g_now) ? C.lampHot : C.label;
  Mark(AUTO, keys[7].x + w / 2, 609, 15, c);
  // the key that has the orders come up by themselves
  Text(PortText("Auto"), keys[7].x + w / 2, 641, 19, c, MIDDLE, w - 6);
  At(AT_FOLLOW, 0, keys[7]);
}

// ---------------------------------------------------------------------------
// The plates, and a picture of it all.

std::string Setting(const char *pszSection, const char *pszName, const char *pszElse)
{
  char sz[256];
  return PortSettingString(pszSection, pszName, sz, sizeof sz) ? std::string(sz) : std::string(pszElse);
}

UiColor Dress(const char *pszName, unsigned nElse)
{
  float c[4];
  const auto it = g_pPlates->design.palette.find(pszName);
  if (it == g_pPlates->design.palette.end() || !HudParseColour(it->second, c))
    return UiRgb(nElse);
  return UiColor{c[0], c[1], c[2], c[3]};
}

// The layout's plates in the metal and the light of the player's Mech, which the upper screen wears.
bool PlatesLoad(void)
{
  if (g_pPlates == NULL)
    g_pPlates = new Plates;
  Plates &p = *g_pPlates;
  const std::string material = Setting("hud", "material", "gunmetal"), light = Setting("hud", "mech.light", "");
  const std::string key = std::to_string(PortLowNow().nView) + "|" + material + "|" + light;
  if (key == p.key)
    return p.bOk;
  p.key = key;
  p.errors.clear();
  p.warnings.clear();
  std::string layout, style;
  if (PortHudDesignFiles("mech", "", "", material, &layout, &style))
    layout = layout.substr(0, layout.find_last_of("/\\") + 1) + kFiles[PortLowNow().nView];
  p.bOk = PortHudRead(layout, style, light, [](const std::string &) { return std::string(); }, &p.design, &p.errors, &p.warnings);
  ++p.nLoads;
  for (const std::string &s : p.errors)
    SDL_Log("Hyperion: the lower screen: %s", s.c_str());
  if (!p.bOk)
    return false;
  p.player.Load(&p.design);
  p.nWidth = p.nHeight = 0;
  p.nSerial = PortHudSerial();
  C.text = Dress("text", 0xE4EEF6);
  C.label = Dress("label", 0x8FA3B4);
  C.figure = Dress("figure", 0xF2F8FF);
  C.lcd = Dress("lcd", 0xC4F0FF);
  C.lamp = Dress("lamp", 0x8FE3FF);
  C.lampHot = Dress("lampHot", 0xE6FBFF);
  C.lit = Dress("cellLit", 0x10283A);
  C.litDeep = Dress("cellLitDeep", 0x0B1B28);
  C.litLine = Dress("cellLitLine", 0x6CC8FF);
  const bool bBlack = material == "blackout", bGraphite = material == "graphite";
  C.plain = UiRgb(bBlack ? 0x111214 : bGraphite ? 0x181817 : 0x121A23);
  C.plainDeep = UiRgb(bBlack ? 0x0A0A0C : bGraphite ? 0x0F0F0E : 0x0C1218);
  C.plainLine = UiRgb(bBlack ? 0x36383C : bGraphite ? 0x403E3A : 0x2B3A48);
  return true;
}

bool Playing(void) { return gwGameMode == 3 && PortLowInUse() && PortHudGameStarted(); }

std::vector<UiPrim> g_prims;
bool g_bMenus;                     // the menus have the screen, and what they show
std::vector<UiPrim> g_menus;
unsigned g_nMap, g_nDrawnOn;       // the minimap and the surface the last picture had
Uint64 g_nDrawnAt, g_nReadAt;
bool g_bBlack;                     // the screen was last given nothing
std::vector<unsigned char> g_picture;
int g_nLastW, g_nLastH;

// The page that suits what was just selected; it never turns under a finger.
void Follow(void)
{
  static bool s_bHad;
  const bool bHas = g_st.nSelected > 0 && gpStatUnit != NULL && gpStatUnit->bPlayer == g_LocalNationID;
  if (bHas != s_bHad && !g_press.bOn && PortLowFollows(g_now) && g_now.nView != LOW_CONSOLE) {
    int &n = Pages() ? g_nPage : g_nBig;
    if (n != (bHas ? 1 : 0)) {
      n = bHas ? 1 : 0;
      Turned();
    }
  }
  s_bHad = bHas;
}

// ---------------------------------------------------------------------------
// What a touch does.

// A unit still there, as it was found by its address.
CUnit *Alive(const CUnit *pUnit, int nType)
{
  for (CUnit *p = CUnit::GetUsedList(); p != NULL; p = p->pNext)
    if (p == pUnit)
      return p->wType == nType && p->bPlayer == g_LocalNationID && !p->IsDead() ? p : NULL;
  return NULL;
}

void Choose(std::vector<CUnit *> units)
{
  if (units.size() > static_cast<size_t>(SelectionMax()))
    units.resize(SelectionMax());
  if (!units.empty())
    select_units(static_cast<int>(units.size()), units.data(), 1, 1);
}

void GroupUse(int i, bool bSet)
{
  const char *pszWhy = NULL;
  if (g_st.anGroups[(i + 1) % 10] == 0)
    bSet = true;
  if (!bSet || g_st.nSelected > 0)
    PortHudPressGroup((i + 1) % 10, &pszWhy, bSet ? PORT_HUD_USE_SET : PORT_HUD_USE_RECALL);
}

void OrderGive(int nPlace)
{
  if (g_st.aCard[nPlace].bShown && !g_st.aCard[nPlace].bEnabled)
    return;  // what it needs is shown instead (Needs)
  const char *pszWhy = NULL;
  g_nLitPlace = nPlace;
  g_nLitUntil = SDL_GetTicks() + 200;
  PortHudPress(nPlace, &pszWhy);
}

void Tap(void *hWnd, const Hit &h)
{
  const char *pszWhy = NULL;
  const Uint64 nNow = SDL_GetTicks();
  const bool bTwice = g_last.Same(h) && nNow - g_nLastAt < 450;
  g_last = h;
  g_nLastAt = nNow;
  switch (h.nWhat) {
    case AT_TAB:
      if (g_now.nView == LOW_CONSOLE)
        g_nBay = h.n;
      else
        g_nPage = h.n;
      Turned();
      break;
    case AT_SMALL:
      g_nBig = h.n;
      Turned();
      break;
    case AT_FOLLOW: {
      PortLowOptions o = PortLowNow();
      o.nFollow = PortLowFollows(o) ? 0 : 1;
      PortLowSet(o);
      break;
    }
    case AT_ORDER: OrderGive(h.n); break;
    case AT_KIND: PortHudKindUse(h.n, bTwice); break;
    case AT_ARMY_KIND: {
      std::vector<CUnit *> units;
      for (CUnit *p = CUnit::GetUsedList(); p != NULL; p = p->pNext)
        if (p->bPlayer == g_LocalNationID && TypeOf(p->wType) == h.n && PortHudIsArmy(p))
          units.push_back(p);
      Choose(units);
      break;
    }
    case AT_GROUP: GroupUse(h.n, false); break;
    case AT_GROUPS_TURN:
      g_bLateGroups = !g_bLateGroups;
      Turned();
      break;
    case AT_ARMY:
      if (HxRules())
        PortHudPressButton(PORT_HUD_BTN_ARMY, &pszWhy);
      break;
    case AT_IDLE: PortHudPressButton(PORT_HUD_BTN_IDLE, &pszWhy); break;
    case AT_ALERT: PortControlsDo(hWnd, PORT_ACT_ALERT); break;
    case AT_MAKER:
      if (CUnit *p = Alive(h.p, h.n)) {
        Choose(std::vector<CUnit *>(1, p));
        PortViewCameraCentre(p->wPositionX, p->wPositionY);
      }
      break;
  }
}

// A place that does more while it is held: a group is made of the selection, a unit trained goes on.
bool Repeats(const Hit &h) { return h.nWhat == AT_ORDER && g_st.aCard[h.n].bShown && g_st.aCard[h.n].bEnabled && g_st.aCard[h.n].nCostKind == 1; }

// What a grey order needs, while a finger is on it and 2.5 seconds after, over its place.
void Needs(int w, int h)
{
  if (g_nNeeds < 0)
    return;
  const Uint64 nNow = SDL_GetTicks();
  if (g_press.bOn)
    g_nNeedsUntil = nNow + 2500;
  std::string title;
  std::vector<std::string> lines;
  if (nNow > g_nNeedsUntil || !PortHudNeeds(g_st.aCard[g_nNeeds], &title, &lines)) {
    g_nNeeds = -1;
    return;
  }
  for (const Hit &one : g_hits)
    if (one.nWhat == AT_ORDER && one.n == g_nNeeds) {
      PortTouchPaintNeeds(PortTouchBox{X(one.b.x), Y(one.b.y), one.b.w * g_fK, one.b.h * g_fK}, static_cast<float>(w), static_cast<float>(h), 9.2f * g_fK,
                          title, lines);
      return;
    }
}

const int HOLD = PORT_LOW_CANCEL + 1;

}  // namespace

int PortHudKindsChosen(PortHudKindLife *pKinds, int nMost, int *pnShown)
{
  std::vector<Kind> kinds;
  PortHudState st;
  PortHudGet(&st);
  for (int i = 0; i < st.nSelected; ++i)
    if (CUnit *p = StatUnits()[i]) {
      Kind &k = KindIn(&kinds, TypeOf(p->wType));
      ++k.nCount;
      k.fLife += LifeOf(p);
    }
  *pnShown = 0;
  const int n = SDL_min(nMost, static_cast<int>(kinds.size()));
  for (int i = 0; i < n; ++i) {
    pKinds[i] = PortHudKindLife{kinds[i].nType, kinds[i].nCount, kinds[i].fLife / kinds[i].nCount};
    if (gpStatUnit != NULL && kinds[i].nType == TypeOf(gpStatUnit->wType))
      *pnShown = i;
  }
  return n;
}

void PortHudKindUse(int nType, bool bOnly)
{
  std::vector<CUnit *> units;
  for (int i = 0; i < SelectionMax() && i < byte_6AB4C0; ++i)
    if (StatUnits()[i] != NULL && TypeOf(StatUnits()[i]->wType) == nType)
      units.push_back(StatUnits()[i]);
  if (bOnly || !SelectionWide())
    Choose(units);
  else
    for (int i = 0; i < 24 && gpStatUnit != NULL && !units.empty() && TypeOf(gpStatUnit->wType) != nType; ++i)
      SelectionSubgroupStep(1);
}

const PortLowOptions &PortLowNow(void)
{
  if (!g_bRead) {
    g_bRead = true;
    g_now.bOn = Setting("low", "on", "1") != "0";
    const std::string view = Setting("low", "view", "console"), follow = Setting("low", "follow", "");
    for (int i = 0; i < LOW_VIEWS; ++i)
      if (view == kViewIds[i])
        g_now.nView = i;
    g_now.bWheel = Setting("low", "orders", "grid") == "wheel";
    g_now.nFollow = follow.empty() ? -1 : follow == "1" ? 1 : 0;
  }
  return g_now;
}

void PortLowTry(const PortLowOptions &o)
{
  PortLowNow();
  g_now = o;
  PortHudReload();  // the upper screen's design goes with it
  Turned();
}

void PortLowSet(const PortLowOptions &o)
{
  PortSettingsHold();
  PortSettingSetString("low", "on", o.bOn ? "1" : "0");
  PortSettingSetString("low", "view", kViewIds[o.nView]);
  PortSettingSetString("low", "orders", o.bWheel ? "wheel" : "grid");
  PortSettingSetString("low", "follow", o.nFollow < 0 ? "" : o.nFollow > 0 ? "1" : "0");
  PortSettingsRelease();
  PortLowTry(o);
}

bool PortLowFollows(const PortLowOptions &o) { return o.nFollow < 0 ? o.nView == LOW_TRADE : o.nFollow > 0; }

bool PortLowInUse(void)
{
  int w, h;
  return PortLowScreenHas(&w, &h) && PortLowNow().bOn && gPlayback == 0 && PortPresentGpu() != 0;
}

int PortLowPage(void) { return g_now.nView == LOW_CONSOLE ? g_nBay : PageNow(); }

bool PortLowMapAbove(void) { return Pages() && kPages[PageNow()] != MAP; }

void PortLowMenus(const UiPrim *pPrims, int nPrims)
{
  if (g_bMenus != (pPrims != NULL))
    Wake();
  g_bMenus = pPrims != NULL;
  if (g_bMenus)
    g_menus.assign(pPrims, pPrims + nPrims);
  else
    g_menus.clear();
}

void PortLowTurn(int nStep)
{
  int &n = Pages() ? g_nPage : g_now.nView == LOW_CONSOLE ? g_nBay : g_nBig;
  const int nMany = g_now.nView == LOW_TRADE ? 4 : 5;
  n = ((n + nStep) % nMany + nMany) % nMany;
  Turned();
}

void PortLowGameReset(void)
{
  g_samples.clear();
  g_flow.clear();
  g_press = Press();
  g_bHeld = false;
}

void PortLowGameFrame(void)
{
  const int nMe = static_cast<int>(g_LocalNationID);
  if (nMe >= PORT_HUD_PLAYERS || gPlayback || !PortLowInUse())
    return;
  const unsigned nNow = oc_dwReplayFrame;
  if (!g_samples.empty() && nNow < g_samples.back().nFrame) {
    g_samples.clear();
    g_flow.clear();
  }
  if (!g_samples.empty() && nNow - g_samples.back().nFrame < SAMPLE)
    return;
  g_samples.push_back(Sample{nNow, static_cast<int>(gPlayerMineralsGathered_g[nMe]), static_cast<int>(gPlayerMinerals[nMe])});
  if (g_samples.size() > 40)
    g_samples.erase(g_samples.begin());
  g_flow.push_back(FlowNow());
  if (g_flow.size() > 60)
    g_flow.erase(g_flow.begin());
}

// A test's finger and what is up: {"down": [x, y]}, {"move": [x, y]}, {"up": [x, y]} in the screen's
// pixels, {"turn": 1}, {"on", "view", "orders", "follow"} as Settings writes them, {"snap": "name"} the
// last picture as snapshots\name.png.
static bool Command(const PortJson &j, std::string *pAnswer)
{
  static const char *const kKinds[] = {"down", "move", "up"};
  for (int i = 0; i < 3; ++i)
    if (j[kKinds[i]].size() == 2)
      PortLowScreenTouchPut(i, static_cast<float>(j[kKinds[i]].At(0).Num()), static_cast<float>(j[kKinds[i]].At(1).Num()));
  if (j["turn"].Num() != 0)
    PortLowTurn(static_cast<int>(j["turn"].Num()));
  PortLowOptions o = PortLowNow();
  const std::string on = j["on"].Str(), view = j["view"].Str(), orders = j["orders"].Str(), follow = j["follow"].Str();
  if (!on.empty())
    o.bOn = on != "0";
  for (int i = 0; i < LOW_VIEWS; ++i)
    if (view == kViewIds[i])
      o.nView = i;
  if (!orders.empty())
    o.bWheel = orders == "wheel";
  if (!follow.empty())
    o.nFollow = follow == "auto" ? -1 : follow == "1";
  if (!on.empty() || !view.empty() || !orders.empty() || !follow.empty())
    PortLowSet(o);
  const std::string snap = j["snap"].Str();
  bool bSnap = false;
  if (!snap.empty() && snap.find_first_of("/\\:.") == std::string::npos && !g_picture.empty()) {
    const std::string folder = std::string(PortDataFolder()) + "snapshots\\";
    CreateDirectoryA(folder.c_str(), NULL);
    SDL_Surface *p = SDL_CreateSurfaceFrom(g_nLastW, g_nLastH, SDL_PIXELFORMAT_XBGR8888, g_picture.data(), g_nLastW * 4);
    bSnap = p != NULL && SDL_SavePNG(p, PortNativePath((folder + snap + ".png").c_str()));
    SDL_DestroySurface(p);
  }
  int w = 0, h = 0;
  PortLowScreenHas(&w, &h);
  char sz[256];
  snprintf(sz, sizeof sz, "\"width\":%d,\"height\":%d,\"used\":%s,\"shown\":%s,\"view\":\"%s\",\"page\":%d,\"big\":%d,\"places\":%d,\"saved\":%s",
           w, h, PortLowInUse() ? "true" : "false", Playing() ? "true" : "false", kViewIds[g_now.nView], PortLowPage(), BigNow(),
           static_cast<int>(g_hits.size()), bSnap ? "true" : "false");
  *pAnswer = sz;
  return true;
}

void PortLowStep(void)
{
  static bool s_bTried;
  if (!s_bTried && WinMsgWindowHandle() != NULL) {
    s_bTried = true;
    PortControlCommand("low", Command);
  }
  int w, h;
  if (!s_bTried || !PortLowScreenHas(&w, &h))
    return;
  // ours from the start, and dark while there is nothing for it
  PortLowScreenOpen(true);
  const unsigned nOn = PortLowScreenOpened();
  if (nOn != 0 && !Playing() && !g_bMenus && (!g_bBlack || g_nDrawnOn != nOn)) {
    const std::vector<Uint32> black(static_cast<size_t>(w) * h, 0xFF000000u);
    g_bBlack = PortLowScreenPost(black.data(), w, h);
    g_nDrawnOn = nOn;
  }
  PortLowTouch t;
  while (PortLowScreenTouch(&t))
    WinMsgPost(NULL, PORT_LOW_MSG, static_cast<UINT_PTR>(t.nKind), MAKELONG(static_cast<int>(t.x), static_cast<int>(t.y)));
  if (g_press.bOn && !g_press.bDone && SDL_GetTicks() >= g_press.nAgain) {
    g_press.nAgain = SDL_GetTicks() + 160;
    WinMsgPost(NULL, PORT_LOW_MSG, HOLD, 0);
  }
}

void PortLowMsg(void *hWnd, unsigned long long wParam, long long lParam)
{
  const int nKind = static_cast<int>(wParam);
  if (g_bMenus) {
    g_press = Press();
    if (nKind != HOLD)
      PortFrontLowTouch(nKind, static_cast<short>(LOWORD(lParam)), static_cast<short>(HIWORD(lParam)));
    return;
  }
  const float x = (static_cast<short>(LOWORD(lParam)) - g_fX) / g_fK, y = (static_cast<short>(HIWORD(lParam)) - g_fY) / g_fK;
  auto map = [&](int nTouch) {
    const Box &b = g_press.hit.b;
    PortHudMapTouch(nTouch, (x - b.x) / b.w, (y - b.y) / b.h);
  };
  const Uint64 nNow = SDL_GetTicks();
  Wake();
  // the game may have ended, or a dialog opened
  if (!Playing() || PortFrontActive() || !EventKeysFree()) {
    if (g_press.bOn && g_press.hit.nWhat == AT_MAP && gwGameMode == 3)
      PortHudMapTouch(PORT_LOW_CANCEL, 0, 0);
    g_press = Press();
    return;
  }
  if (nKind == PORT_LOW_DOWN) {
    g_press = Press();
    for (size_t i = g_hits.size(); i-- > 0 && !g_press.bOn;)
      if (g_hits[i].b.Has(x, y)) {
        g_press.bOn = true;
        g_press.hit = g_hits[i];
      }
    const bool bGrey = g_press.bOn && g_press.hit.nWhat == AT_ORDER && g_st.aCard[g_press.hit.n].bShown && !g_st.aCard[g_press.hit.n].bEnabled;
    g_nNeeds = bGrey ? g_press.hit.n : -1;
    g_nNeedsUntil = nNow + 2500;
    g_press.nAt = nNow;
    g_press.nAgain = nNow + (g_press.hit.nWhat == AT_GROUP ? 450 : 400);
    g_press.bDone = !(g_press.hit.nWhat == AT_GROUP || Repeats(g_press.hit));
    if (g_press.bOn && g_press.hit.nWhat == AT_MAP)
      map(PORT_LOW_DOWN);
    return;
  }
  if (!g_press.bOn)
    return;
  const Hit h = g_press.hit;
  if (nKind == HOLD) {
    if (h.nWhat == AT_GROUP) {
      g_press.bDone = true;
      g_press.bOn = false;
      GroupUse(h.n, true);
    } else if (Repeats(h)) {
      g_press.nAt = 0;  // its tap is given already
      OrderGive(h.n);
    }
  } else if (nKind == PORT_LOW_MOVE) {
    if (h.nWhat == AT_MAP)
      map(PORT_LOW_MOVE);
  } else {
    if (h.nWhat == AT_MAP)
      map(nKind);
    g_press.bOn = false;
    if (nKind == PORT_LOW_UP && h.nWhat != AT_MAP && h.b.Has(x, y) && g_press.nAt != 0)
      Tap(hWnd, h);
  }
}

bool PortLowDraw(PortLowPicture *p)
{
  const unsigned nOn = PortLowScreenOpened();
  int w = 0, h = 0;
  if (nOn != 0 && g_bMenus && PortLowScreenHas(&w, &h)) {
    const Uint64 nAt = SDL_GetTicks();
    if (nAt - g_nDrawnAt < 33 && !g_bWake)
      return false;
    if (!g_bWake && !g_bBlack && g_nDrawnOn == nOn && g_prims.size() == g_menus.size() &&
        (g_menus.empty() || memcmp(g_prims.data(), g_menus.data(), g_menus.size() * sizeof(UiPrim)) == 0))
      return false;
    g_nDrawnAt = nAt;
    g_nDrawnOn = nOn;
    g_bWake = false;
    g_prims = g_menus;
    p->nWidth = w;
    p->nHeight = h;
    p->pPrims = g_prims.data();
    p->nPrims = static_cast<int>(g_prims.size());
    return true;
  }
  if (nOn == 0 || !Playing() || !PortLowScreenHas(&w, &h) || !PortConsoleHudOn())
    return false;
  const Uint64 nNow = SDL_GetTicks();
  static unsigned s_nSerial;
  if (s_nSerial != PortHudSerial()) {
    s_nSerial = PortHudSerial();
    g_nReadAt = 0;
  }
  const bool bHeld = PortPadShown().bRing && g_now.nView != LOW_CONSOLE;
  if (bHeld != g_bHeld) {
    g_bHeld = bHeld;
    Turned();
  }
  // thirty a second at the most, and what is counted ten times
  if (nNow - g_nDrawnAt < 33 && !g_bWake)
    return false;
  if (!PlatesLoad())
    return false;
  if (g_bWake || nNow - g_nReadAt >= 100) {
    g_nReadAt = nNow;
    Read();
    Follow();
  }
  Plates &d = *g_pPlates;
  g_fK = SDL_min(w / W, h / H);
  g_fX = (w - W * g_fK) / 2;
  g_fY = (h - H * g_fK) / 2;
  if (d.nWidth != w || d.nHeight != h) {
    d.player.Layout(static_cast<int>(W * g_fK), static_cast<int>(1080 * g_fK), 0);
    d.nWidth = w;
    d.nHeight = h;
  }
  if (g_bTurned)
    d.player.Fire(HudEventOf("selection.page"));
  g_bTurned = false;
  PortHudEvent events[64];
  for (int n; (n = PortHudEventsSince(d.nSerial, events, 64)) > 0;)
    for (int i = 0; i < n; ++i) {
      d.nSerial = events[i].nSerial;
      if (events[i].nKind == PORT_HUD_ALERT_ATTACK)
        d.player.Fire(HudEventOf("alert.attack"));
    }
  const bool bRunning = !d.player.Running().empty();
  d.player.Advance(static_cast<double>(SDL_min(nNow - d.nLastMs, static_cast<Uint64>(100))));
  d.nLastMs = nNow;
  g_st.nLowPage = PortLowPage();
  g_st.bLowMap = PortLowMapAbove();
  g_st.bLowFollow = PortLowFollows(g_now);
  d.env.Fill(g_st);

  g_hits.clear();
  UiBegin(w, h);
  if (g_now.nView == LOW_PAGES)
    DrawPages();
  else if (g_now.nView == LOW_CONSOLE)
    DrawConsole();
  else
    DrawTrade();
  if (g_press.bOn && g_press.hit.nWhat != AT_MAP) {
    const Box &b = g_press.hit.b;
    UiRing(X(b.x), Y(b.y), b.w * g_fK, b.h * g_fK, C.lampHot, -9 * g_fK, 3 * g_fK);
  }
  Needs(w, h);
  int nPrims = 0;
  const UiPrim *pPrims = UiPrims(&nPrims);
  const bool bSame = !g_bWake && !bRunning && g_nMap == PortHudMinimapSerial() && g_nDrawnOn == nOn && !g_bBlack &&
                     static_cast<size_t>(nPrims) == g_prims.size() &&
                     (nPrims == 0 || memcmp(pPrims, g_prims.data(), nPrims * sizeof(UiPrim)) == 0);
  g_nDrawnAt = nNow;
  g_bWake = false;
  if (bSame)
    return false;
  g_prims.assign(pPrims, pPrims + nPrims);
  g_nMap = PortHudMinimapSerial();
  g_nDrawnOn = nOn;
  p->nWidth = w;
  p->nHeight = h;
  p->x = g_fX;
  p->y = g_fY;
  p->w = W * g_fK;
  p->h = 1080 * g_fK;
  p->pPlayer = &d.player;
  p->pEnv = &d.env;
  p->pState = &g_st;
  p->nKey = d.nLoads;
  p->pPrims = g_prims.data();
  p->nPrims = nPrims;
  return true;
}

void PortLowDrawn(const void *pRgba, int nWidth, int nHeight)
{
  if (!Playing() && !g_bMenus)
    return;
  PortLowScreenPost(pRgba, nWidth, nHeight);
  g_bBlack = false;
#ifndef SDL_PLATFORM_ANDROID
  // no screen there: kept for the live channel's snapshot
  const unsigned char *p = static_cast<const unsigned char *>(pRgba);
  g_picture.assign(p, p + static_cast<size_t>(nWidth) * nHeight * 4);
  g_nLastW = nWidth;
  g_nLastH = nHeight;
#endif
}
