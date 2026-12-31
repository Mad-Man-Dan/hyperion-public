// port_touch.cpp -- fingers on a game's screen (port_touch.h). The actions are the controller's
// (port_pad.h), posted and done with the window's other messages, so a game records the commands it
// always did. The events are kept as they come, since the window is also pumped while a game frame
// runs on another thread, and gone through at the next rest.
#include <windows.h>
#include <math.h>
#include <stdio.h>
#include <algorithm>
#include <mutex>
#include <string>
#include <vector>
#include <SDL3/SDL.h>
#include "port_touch.h"
#include "port_pad.h"
#include "port_touchset.h"
#include "port_touchdraw.h"
#include "port_groupattack.h"  // GroupAttackOn
#include "../front/port_front.h"  // PortFrontActive
#include "../front/port_frontdevice.h"  // FullMenus
#include "../front/port_frontkit.h"
#include "../front/port_intro.h"  // PortIntroArmed
#include "../front/port_text.h"
#include "port_ways.h"
#include "../hud/port_hudinput.h"  // PortHudOver
#include "../hud/port_hudpad.h"
#include "../hud/port_hudstate.h"
#include "../hud/port_low.h"  // PortLowInUse
#include "../platform/port_json.h"
#include "../platform/port_paths.h"
#include "../platform/port_winmsg.h"
#include "../render/port_camera.h"
#include "../render/port_overlay.h"
#include "../render/port_present.h"
#include "../render/port_view.h"
#include "../tools/port_control.h"
#include "../../h/event_Win.h"  // EventKeysFree
#include "../../h/placebox.h"   // PlaceboxNow, PlaceboxTake
#include "../../h/statbtn.h"    // target_is_on, placebox_is_on
#include "../../gen/globals117.h"
#include "../platform/port_globals117.h"

using namespace FrontKit;

namespace {

// Millimetres: how far apart two taps on one place are; and where the buttons stand beside another
// HUD, with a group's on a phone and on a larger screen.
const double NEEDS = 2.5;  // how long what a grey button needs stays, in seconds
const float APART = 6.0f, SIDE = 15.0f, GAP = 1.5f, EDGE = 3.0f, TILE = 8.8f, TILE_LARGE = 10.4f, LARGE = 100.0f;
enum { FINGER_DOWN, FINGER_MOVE, FINGER_UP, FINGER_LOST };
struct Event {
  int nKind;
  SDL_FingerID id;
  float x, y;  // in the window's pixels
  double fAt;
};
std::vector<Event> g_events;       // not gone through yet
std::vector<SDL_FingerID> g_ours;  // the fingers that came down on the map or a button
bool g_bMouse;                     // the mouse SDL makes of a finger is not the game's now

struct Finger {
  SDL_FingerID id;
  float x0, y0, x, y;
  double fAt;
  int nTile;    // the tile it came down on (port_touchdraw.h), or -1
  bool bHeld;   // the button has done its other job
};
std::vector<Finger> g_fingers;

// What the fingers on the map are doing. HELD is a finger that has been still long enough to drag by
// the hold's action; it is a tap yet if it never moves. BRINGS is one that pulled a building off its
// button, until the game has it to place; CARRIES one that pulled Rally or Patrol off its own.
enum { NOTHING, WAITS, HELD, PANS, PINCHES, BOXES, SWEEPS, ATTACKS, POINTS, WHEELS, BRINGS, PLACES, CARRIES, OVER };
int g_nDoes;
int g_nPointAct;                  // what POINTS does where it is let go
bool g_bRightBox;                 // BOXES holds the right button, for the group attack
float g_fGripX, g_fGripY;         // where a pan began
float g_fMidX, g_fMidY, g_fSpan;  // a pinch's middle and width as it began
double g_fZoom;                   // the zoom then

int g_nNext = PAD_ACT_NONE;        // what the next touch of the map does, by a button
int g_nNextPart = -1;              // that button, and how it works (TOUCH_WORKS_*)
int g_nNextWorks;
int g_nCarries;                    // CARRIES: which of them (port_ways.h)
int g_nNeeds = -1;                 // the grey order whose needs are shown, and until when
double g_fNeedsUntil;
int g_nQueue = -1;                 // the button that holds Shift, or -1
int g_nTool = TOUCH_TOOL_CHOOSE;  // the lit one, with tool buttons
float g_fPlaceX, g_fPlaceY;       // the pointer for a building that waits for a yes

bool g_bOn;
int g_nBy = -1;                // the last word was a finger's (1) or not (0); -1 before the first
double g_fNow, g_fLast = -10;  // the step's time; the last finger event's
double g_fTapAt = -10;         // the last tap that selected a unit
float g_fTapX, g_fTapY;
float g_fTestMm;               // a test's pixels a millimetre
bool g_bRestPointer;           // a finger has left the HUD
bool g_bFingerMouse;           // the mouse's button is a finger

float Mm(void)
{
  static bool s_bRead;
  if (!s_bRead) {
    s_bRead = true;
    if (const char *psz = SDL_getenv("HYPERION_TOUCH_MM"))
      g_fTestMm = static_cast<float>(atof(psz));
  }
  if (g_fTestMm > 0)
    return g_fTestMm;
  const float f = SDL_GetWindowDisplayScale(WinMsgSdlWindow());
#if defined(__ANDROID__)
  const float fInch = 160.0f;
#else
  const float fInch = 96.0f;
#endif
  return (f > 0 ? f : 1.0f) * fInch / 25.4f;
}

float Feel(int n) { return PortTouchNow().afFeel[n]; }
bool Tools(void) { return PortTouchNow().nWay == TOUCH_WAY_TOOLS; }

// What a tap, a second one or a drag does now: PAD_ACT_NONE for nothing.
int DoesOf(int nTouch)
{
  static const int kTools[TOUCH_TOOLS][3] = {{TOUCH_CHOOSE_TAP, TOUCH_CHOOSE_TWICE, TOUCH_CHOOSE_DRAG}, {TOUCH_MOVE_TAP, -1, TOUCH_MOVE_DRAG},
                                             {TOUCH_ATTACK_TAP, -1, TOUCH_ATTACK_DRAG}, {-1, -1, TOUCH_LOOK_DRAG}};
  if (Tools() && nTouch != TOUCH_HOLD && nTouch != TOUCH_TWO)
    nTouch = kTools[g_nTool][nTouch == TOUCH_TAP ? 0 : nTouch == TOUCH_TWICE ? 1 : 2];
  return nTouch < 0 ? PAD_ACT_NONE : PortTouchNow().anDoes[nTouch];
}

// A short buzz from the device, where it has one.
void Buzz(void)
{
  static SDL_Haptic *s_p;
  static bool s_bTried;
  if (!PortTouchNow().bBuzz)
    return;
  if (!s_bTried) {
    s_bTried = true;
#if defined(__ANDROID__)
    if (SDL_InitSubSystem(SDL_INIT_HAPTIC)) {
      int n = 0;
      SDL_HapticID *p = SDL_GetHaptics(&n);
      // the device's own is after the controllers'
      if (n > 0)
        s_p = SDL_OpenHaptic(p[n - 1]);
      SDL_free(p);
      if (s_p != NULL && !SDL_InitHapticRumble(s_p)) {
        SDL_CloseHaptic(s_p);
        s_p = NULL;
      }
    }
#endif
  }
  if (s_p != NULL)
    SDL_PlayHapticRumble(s_p, 0.5f, 18);
}

bool Playing(void) { return gwGameMode == 3 && !PortFrontActive() && EventKeysFree() && !PortIntroArmed(); }
bool Aiming(void) { return target_is_on() != 0 || placebox_is_on() != 0; }

// Whether a point of the window is on the map, clear of the HUD.
bool OnMap(float x, float y)
{
  int nX, nY;
  PortPointerToGame(x, y, &nX, &nY);
  return PortViewPointOnMap(nX, nY) != 0 && !PortHudOver(nX, nY) &&
         !PortOverlayOutside(x, y) && !PortOverlayConsoleAt(x, y);
}

// ---------------------------------------------------------------------------
// The tiles. On a device the game wears the player's layout as its HUD (port_touchlay.h), and the tiles
// are its parts'. Beside another HUD they are the action buttons at the lower left and five control
// groups at the upper right, with plates of their own.

struct Tile {
  int nCode;
  PortTouchBox at;  // the window's pixels
};
std::vector<Tile> g_tiles;  // as last drawn
std::mutex g_tilesLock;     // the window's events look them up
PortTouchLayout g_layout;
PortTouchScreen g_screen;
bool g_bHud;                // the layout is the HUD's
bool g_bLaid;
bool g_bLaidTools;
float g_fUp, g_fDown;  // beside another HUD: how far the buttons stand off the screen's foot, and the groups off its top
PortTouchBox g_clear, g_yes;
unsigned g_nWordsFor;  // what the two above were placed for
bool g_bLate;          // the groups 6 to 0 are shown, not 1 to 5

// Whether a box covers none of the layout's parts.
bool Free(const PortTouchBox &r)
{
  for (const PortTouchPart &p : g_layout.parts) {
    if (p.bOff || p.nKind == TOUCH_PART_PROMPT)
      continue;
    const PortTouchBox b = PortTouchPlate(g_layout, p, g_screen);
    if (r.x < b.x + b.w && b.x < r.x + r.w && r.y < b.y + b.h && b.y < r.y + r.h)
      return false;
  }
  return true;
}

bool Clear(const PortTouchBox &r)
{
  const int nAcross = r.w > r.h * 2 ? 17 : 5;
  for (int i = 0; i < nAcross * 5; ++i)
    if (!OnMap(r.x + r.w * (i % nAcross) / (nAcross - 1), r.y + r.h * (i / nAcross) / 4))
      return false;
  return true;
}

// Kept clear of the HUD: as a panel comes up they give way, and stay there for the game, so they
// are not somewhere else at the next touch.
void LayBeside(void)
{
  const float m = g_screen.m, nW = g_screen.w, nH = g_screen.h;
  if (!g_bLaid || g_bLaidTools != Tools())
    g_fUp = g_fDown = 0;
  g_bLaidTools = Tools();
  // a phone's scale may be the player's choice, so no larger than a part of the screen
  const float fMost = (std::min)(nH * 0.125f, nW * 0.1f), s = (std::min)(SIDE * m, fMost), h = (s / m - 1) * 0.94f * m + m;
  const float q = s * 0.72f, g = GAP * m, e = EDGE * m;
  float fLeft, fTop, fRight, fBottom;
  PortPointerFromGame(0, 0, &fLeft, &fTop);
  PortPointerFromGame(static_cast<float>(g_portView.nWidth), static_cast<float>(g_portView.nHeight), &fRight, &fBottom);
  g_layout = PortTouchLayout();
  g_layout.nFrame = TOUCH_FRAME_NONE;
  const int nRows = g_bLaidTools ? 3 : 2;
  PortTouchBox low = {fLeft + e, 0, 2 * s + g, nRows * (h + g) - g};
  for (; g_fUp < nH * 0.5f; g_fUp += nH / 120.0f) {
    low.y = fBottom - e - low.h - g_fUp;
    if (Clear(low))
      break;
  }
  low.y = fBottom - e - low.h - g_fUp;
  // the tools down the left and round the corner, the other two in the room beside them
  static const int kTools[] = {TOUCH_ACT_TOOL + TOUCH_TOOL_CHOOSE, PAD_ACT_SCREEN, TOUCH_ACT_TOOL + TOUCH_TOOL_MOVE,
                               PAD_ACT_ARMY, TOUCH_ACT_TOOL + TOUCH_TOOL_ATTACK, TOUCH_ACT_TOOL + TOUCH_TOOL_LOOK};
  static const int kPlain[] = {PAD_ACT_ARMY, PAD_ACT_SCREEN, PAD_ACT_ATTACK, PAD_ACT_ATTACKBOX};
  for (int i = 0; i < nRows * 2; ++i) {
    PortTouchPart p;
    p.nKind = TOUCH_PART_BUTTON;
    p.nAct = g_bLaidTools ? kTools[i] : kPlain[i];
    p.s = s / m - 1;
    PortTouchStand(&p, g_screen, low.x + (i % 2) * (s + g) + s / 2, low.y + (i / 2) * (h + g) + h / 2);
    g_layout.parts.push_back(p);
  }
  g_clear = {low.x, low.y - g - q, s, q};
  g_yes = {low.x + s + g, low.y - g - q, s, q};
  PortTouchPart groups;
  groups.nKind = TOUCH_PART_GROUPS;
  groups.s = (std::min)((nH / m > LARGE ? TILE_LARGE : TILE) * m, fMost) / m;
  const PortTouchBox b = PortTouchPlate(g_layout, groups, g_screen);
  PortTouchBox high = {fRight - e - b.w, 0, b.w, b.h};
  // under the resources, which classic's console leaves on the map
  const float fLine = (std::max)(e, 22 * (fBottom - fTop) / g_portView.nHeight);
  for (; g_fDown < nH * 0.4f; g_fDown += nH / 120.0f) {
    high.y = fTop + fLine + g_fDown;
    if (Clear(high))
      break;
  }
  high.y = fTop + fLine + g_fDown;
  PortTouchStand(&groups, g_screen, high.x + high.w / 2, high.y + high.h / 2);
  g_layout.parts.push_back(groups);
}

void Lay(void)
{
  const PortTouchScreen s = PortTouchScreenNow();
  if (s.w <= 0 || s.h <= 0)
    return;
  const bool bHud = PortTouchHudOn();
  if (s.w != g_screen.w || s.h != g_screen.h || s.m != g_screen.m || bHud != g_bHud)
    g_bLaid = false;
  g_screen = s;
  g_bHud = bHud;
  if (!bHud) {
    LayBeside();
    g_nWordsFor = 0;
  } else if (!g_bLaid || g_nWordsFor != PortTouchChanges()) {
    g_layout = PortTouchLayoutNow(s);
    g_nWordsFor = PortTouchChanges();
    // beside the buttons, in the room there is
    float fX = s.w, fY = s.h;
    for (const PortTouchPart &p : g_layout.parts)
      if (!p.bOff && p.nKind == TOUCH_PART_BUTTON && p.nAct != PAD_ACT_MENU) {
        const PortTouchBox b = PortTouchPlate(g_layout, p, s);
        fX = (std::min)(fX, b.x);
        fY = (std::min)(fY, b.y);
      }
    const float w = 13 * s.m, h = 9 * s.m, g = 0.8f * s.m;
    PortTouchBox b;
    if (!PortTouchRoom(g_layout, s, 2 * w + g, h, fX + w, fY - h / 2, &b))
      b = PortTouchBox{s.l + g, s.h * 0.4f, 2 * w + g, h};
    g_clear = {b.x, b.y, w, h};
    g_yes = {b.x + w + g, b.y, w, h};
  }
  g_bLaid = true;
}

bool Buttons(void) { return g_bOn && g_bLaid && Playing() && !gPlayback; }

// The building being placed, as a box in the window's pixels; false while it is off the map.
bool BuildingAt(PortTouchBox *p, bool *pbFits = NULL, bool *pbGas = NULL)
{
  PlaceboxAt b;
  if (!PlaceboxNow(&b) || !b.bShown)
    return false;
  float x1, y1;
  PortHudFromMap(static_cast<float>(b.nLeft), static_cast<float>(b.nTop), &p->x, &p->y);
  PortHudFromMap(static_cast<float>(b.nLeft + b.nWidth), static_cast<float>(b.nTop + b.nHeight), &x1, &y1);
  p->w = x1 - p->x;
  p->h = y1 - p->y;
  if (pbFits != NULL)
    *pbFits = b.bFits;
  if (pbGas != NULL)
    *pbGas = b.bGas;
  return true;
}

// Yes and Cancel, side by side under it, or over it where the HUD or the screen's foot is in the way.
bool AskAt(PortTouchBox *pYes, PortTouchBox *pNo)
{
  PortTouchBox b;
  if (!BuildingAt(&b))
    b = PortTouchBox{g_screen.w / 2, g_screen.h / 2, 0, 0};
  const float m = g_screen.m, S = 13 * m, e = 2 * m;
  const float x = (std::max)(g_screen.l + m, (std::min)(b.x + b.w / 2 - S - m, g_screen.w - g_screen.r - 2 * S - 3 * m));
  PortTouchBox at = {x, b.y + b.h + e, 2 * S + 2 * m, S};
  if (at.y + S > g_screen.h - e || !Free(at)) {
    const PortTouchBox above = {x, b.y - e - S, at.w, S};
    if (above.y >= e && Free(above))
      at = above;
  }
  at.y = (std::max)(e, (std::min)(at.y, g_screen.h - S - e));
  *pYes = PortTouchBox{at.x, at.y, S, S};
  *pNo = PortTouchBox{at.x + S + 2 * m, at.y, S, S};
  return true;
}

// The tiles there are now.
void Tiles(const PortHudState &s, int nKinds)
{
  std::vector<Tile> v;
  auto Add = [&](int nKind, int n, const PortTouchBox &b) { v.push_back(Tile{PortTouchTile(nKind, n), b}); };
  if (placebox_is_on()) {
    // under the building, once no finger moves it
    PortTouchBox yes, no;
    if (g_nDoes != PLACES && g_nDoes != BRINGS && AskAt(&yes, &no)) {
      if (PortTouchNow().bAsk)
        Add(TOUCH_TILE_YES, 0, yes);
      Add(TOUCH_TILE_CLEAR, 0, no);
    }
  } else if (Aiming() || g_nNext != PAD_ACT_NONE || s.nSelected > 0) {
    Add(TOUCH_TILE_CLEAR, 0, g_clear);
  }
  for (size_t i = 0; i < g_layout.parts.size(); ++i) {
    const PortTouchPart &p = g_layout.parts[i];
    if (p.bOff || (p.bChosen && s.nSelected == 0))
      continue;
    auto Cell = [&](int n) { return PortTouchCell(g_layout, p, g_screen, n); };
    if (p.nKind == TOUCH_PART_BUTTON)
      Add(TOUCH_TILE_BUTTON, static_cast<int>(i), PortTouchPlate(g_layout, p, g_screen));
    else if (p.nKind == TOUCH_PART_CARD)
      for (int n = 0; n < 9; ++n) {
        if (s.aCard[n].bShown)
          Add(TOUCH_TILE_ORDER, n, Cell(n));
      }
    else if (p.nKind == TOUCH_PART_KINDS && s.nSelected > 1)
      for (int n = 0; n < PortTouchCells(p) && n < nKinds; ++n)
        Add(TOUCH_TILE_KIND, n, Cell(n));
    else if (p.nKind == TOUCH_PART_GROUPS) {
      for (int n = 0; n < PortTouchCells(p); ++n)
        Add(TOUCH_TILE_GROUP, PortTouchGroupOf(p, n, g_bLate), Cell(n));
      if (PortTouchTurns(p))
        Add(TOUCH_TILE_TURN, 0, PortTouchTurn(g_layout, p, g_screen));
    }
  }
  std::lock_guard<std::mutex> lock(g_tilesLock);
  g_tiles.swap(v);
}

int TileAt(float x, float y)
{
  if (Buttons()) {
    std::lock_guard<std::mutex> lock(g_tilesLock);
    for (const Tile &t : g_tiles)
      if (t.at.Has(x, y))
        return t.nCode;
  }
  return -1;
}

bool Ours(float x, float y) { return Playing() && (PortPadShown().bRing || TileAt(x, y) >= 0 || OnMap(x, y)); }

void QueueHold(int nPart)
{
  if ((g_nQueue >= 0) != (nPart >= 0))
    WinMsgRemoteKey(VK_SHIFT, nPart >= 0, 0);
  g_nQueue = nPart;
}

const PortTouchPart *PartOf(int nTile)
{
  const size_t n = static_cast<size_t>(nTile & 255);
  return nTile >> 8 == TOUCH_TILE_BUTTON && n < g_layout.parts.size() ? &g_layout.parts[n] : NULL;
}

// An order for units of the player's own, which a button cannot begin with none chosen.
bool ForUnits(int nAct)
{
  return nAct == PAD_ACT_ATTACK || nAct == PAD_ACT_ATTACKBOX || nAct == PAD_ACT_MOVE || nAct == PAD_ACT_ORDER || nAct == PAD_ACT_PATROL;
}

// A button that works while a finger is on it.
bool HeldBegins(int nTile)
{
  const PortTouchPart *p = PartOf(nTile);
  if (p == NULL || p->nWorks != TOUCH_WORKS_HELD || p->nAct >= TOUCH_ACT_AUTO)
    return false;
  const int nKind = PortPadActKind(p->nAct);
  if (nKind == PAD_KIND_NOW)
    return false;
  if (nKind == PAD_KIND_HELD) {
    QueueHold(nTile & 255);
  } else if (!ForUnits(p->nAct) || PortHudOwnUnits()) {
    g_nNext = p->nAct;
    g_nNextPart = nTile & 255;
    g_nNextWorks = TOUCH_WORKS_HELD;
  }
  return true;
}

void HeldEnds(int nTile)
{
  if (g_nQueue == (nTile & 255))
    QueueHold(-1);
  if (g_nNextPart == (nTile & 255))
    g_nNext = PAD_ACT_NONE;
}

// The touch the button was for is made.
void NextUsed(void)
{
  if (g_nNextWorks == TOUCH_WORKS_TAP)
    g_nNext = PAD_ACT_NONE;
}

// A building being placed put with its middle at a point: the pointer is on its first tile.
void PlaceAt(float x, float y)
{
  PlaceboxAt b;
  if (PlaceboxNow(&b)) {
    float x0, y0, x1, y1;
    PortHudFromMap(0, 0, &x0, &y0);
    PortHudFromMap(b.nWidth / 2.0f - 16, b.nHeight / 2.0f - 16, &x1, &y1);
    x -= x1 - x0;
    y -= y1 - y0;
  }
  float fLeft, fTop;
  PortPointerFromGame(0, 0, &fLeft, &fTop);
  g_fPlaceX = (std::max)(x, fLeft + 1);
  g_fPlaceY = (std::max)(y, fTop + 1);
  PortPointerPut(g_fPlaceX, g_fPlaceY);
}

void PlaceTake(void)
{
  WinMsgPost(NULL, PORT_TOUCH_MSG, MAKELONG(static_cast<int>(g_fPlaceX), static_cast<int>(g_fPlaceY)), PORT_TOUCH_PLACE);
  Buzz();
}

// Whether an order's button is a builder's for a building, which a finger may pull onto the map.
bool Builds(int nPlace)
{
  PortHudButton aCard[9];
  PortHudCard(aCard);
  const PortHudButton &b = aCard[nPlace];
  return PortHudCardIsPage() && b.bShown && b.bEnabled && b.nCostKind == 1 && b.nUnit >= 0;
}

// The way the finger on the map is giving.
int CarriesNow(void)
{
  return g_nDoes == CARRIES ? g_nCarries : static_cast<int>(g_nDoes == POINTS && g_nPointAct == PAD_ACT_PATROL ? PORT_WAY_PATROL : PORT_WAY_NONE);
}

int WayOf(int nPlace)
{
  PortHudButton aCard[9];
  PortHudCard(aCard);
  return aCard[nPlace].bShown && aCard[nPlace].bEnabled ? aCard[nPlace].nWay : static_cast<int>(PORT_WAY_NONE);
}

bool Grey(int nPlace)
{
  PortHudButton aCard[9];
  PortHudCard(aCard);
  return aCard[nPlace].bShown && !aCard[nPlace].bEnabled;
}

void Press(int nTile)
{
  const int n = nTile & 255;
  switch (nTile >> 8) {
    case TOUCH_TILE_CLEAR:
      if (g_nNext != PAD_ACT_NONE)
        g_nNext = PAD_ACT_NONE;
      else
        PortPadPost(PAD_ACT_CANCEL, 0, 0);
      break;
    case TOUCH_TILE_YES: PlaceTake(); break;
    case TOUCH_TILE_TURN: g_bLate = !g_bLate; break;
    case TOUCH_TILE_GROUP: PortPadPost(PAD_ACT_GROUP + (n + 9) % 10, 0, 0); break;
    case TOUCH_TILE_ORDER:
      if (Grey(n))
        break;
      WinMsgPost(NULL, PORT_TOUCH_MSG, static_cast<UINT_PTR>(n), PORT_TOUCH_ORDER); break;
    case TOUCH_TILE_KIND: {
      // twice, that kind alone
      static double s_fAt;
      static int s_n;
      const bool bTwice = s_n == n && g_fNow - s_fAt < Feel(TOUCH_FEEL_TWICE) + 0.1;
      s_fAt = g_fNow;
      s_n = n;
      WinMsgPost(NULL, PORT_TOUCH_MSG, static_cast<UINT_PTR>(n), bTwice ? PORT_TOUCH_KIND_ONLY : PORT_TOUCH_KIND);
      break;
    }
    case TOUCH_TILE_BUTTON: {
      const PortTouchPart *p = PartOf(nTile);
      if (p == NULL || p->nAct == PAD_ACT_NONE)
        break;
      if (p->nAct >= TOUCH_ACT_TOOL) {
        g_nTool = p->nAct - TOUCH_ACT_TOOL;
        break;
      }
      const int nKind = p->nAct == TOUCH_ACT_PAN ? PAD_KIND_DRAG : PortPadActKind(p->nAct);
      if (nKind == PAD_KIND_NOW) {
        PortPadPost(p->nAct, 0, 0);
      } else if (nKind == PAD_KIND_HELD) {
        QueueHold(g_nQueue == n ? -1 : n);
      } else if (g_nNext != PAD_ACT_NONE && g_nNextPart == n) {
        g_nNext = PAD_ACT_NONE;
      } else if (!ForUnits(p->nAct) || PortHudOwnUnits()) {
        g_nNext = p->nAct;
        g_nNextPart = n;
        g_nNextWorks = p->nWorks;
      }
      break;
    }
    default: break;
  }
}

// ---------------------------------------------------------------------------
// The gestures.

float Above(void) { return Feel(TOUCH_FEEL_ABOVE) * Mm(); }

void SelectUnit(unsigned nId, bool bType)
{
  // by the unit itself: a click where it stands may find what is drawn over it
  WinMsgPost(NULL, PORT_TOUCH_MSG, nId, bType ? 1 : 0);
}

// An action at a place, of a unit near it where the action is for one.
void DoAt(int nAct, float x, float y)
{
  const PortHudTarget t = PortHudTouched(x, y, Feel(TOUCH_FEEL_REACH) * Mm());
  const bool bOwn = t.nWho == PORT_HUD_OWN;
  if (nAct == PAD_ACT_NONE)
    return;
  if (nAct == TOUCH_ACT_AUTO && t.bInto)
    nAct = PAD_ACT_ORDER;
  if (bOwn && (nAct == TOUCH_ACT_AUTO || nAct == PAD_ACT_CHOOSE || nAct == PAD_ACT_TYPE)) {
    SelectUnit(t.nId, nAct == PAD_ACT_TYPE);
    return;
  }
  if (nAct == TOUCH_ACT_AUTO)
    nAct = PortHudCanGo() ? PAD_ACT_ORDER : PAD_ACT_CHOOSE;
  if (nAct == PAD_ACT_ORDER && !PortHudCanGo())
    return;  // a rally point is set by its own button alone
  if (nAct == PAD_ACT_ATTACK ? t.nWho == PORT_HUD_OTHER : nAct == PAD_ACT_ADDONE ? bOwn : t.nWho != PORT_HUD_NOBODY && nAct != PAD_ACT_MOVE)
    x = t.fX, y = t.fY;
  PortPadPost(nAct, x, y);
  if (nAct == PAD_ACT_ORDER || nAct == PAD_ACT_MOVE || nAct == PAD_ACT_ATTACK || nAct == PAD_ACT_PATROL)
    Buzz();
}

// A tap: an order being aimed or a building being placed takes the place; else it does what a tap is
// set to, or on a unit of the player's a second tap does.
void Tap(float x, float y)
{
  const float fX = x, fY = y;
  y -= Above();
  if (Aiming()) {
    PortPadPost(PAD_ACT_CHOOSE, x, y);
    Buzz();
    return;
  }
  // a button's action at a place; an attack box's is an attack there, and a tap ends the others
  const int nNext = g_nNext == PAD_ACT_ATTACKBOX ? static_cast<int>(PAD_ACT_ATTACK) : g_nNext;
  if (nNext != PAD_ACT_NONE)
    NextUsed();
  if (nNext != PAD_ACT_NONE && nNext != TOUCH_ACT_PAN && PortPadActKind(nNext) == PAD_KIND_POINT) {
    DoAt(nNext, x, y);
    return;
  }
  const int nTwice = DoesOf(TOUCH_TWICE);
  if (nTwice != PAD_ACT_NONE && PortHudTouched(x, y, Feel(TOUCH_FEEL_REACH) * Mm()).nWho == PORT_HUD_OWN) {
    const bool bTwice = g_fNow - g_fTapAt < Feel(TOUCH_FEEL_TWICE) + 0.1 && hypotf(fX - g_fTapX, fY - g_fTapY) < APART * Mm();
    DoAt(bTwice ? nTwice : DoesOf(TOUCH_TAP), x, y);
    g_fTapAt = bTwice ? -10 : g_fNow;
    g_fTapX = fX;
    g_fTapY = fY;
    return;
  }
  DoAt(DoesOf(TOUCH_TAP), x, y);
}

// The fingers on the map, the oldest two.
int OnTheMap(const Finger *ap[2])
{
  int n = 0;
  for (const Finger &f : g_fingers)
    if (f.nTile < 0 && n < 2)
      ap[n++] = &f;
  return n;
}

void ToGame(float x, float y, double *pfX, double *pfY)
{
  float fLeft, fTop, kx, ky;
  PortPointerFromGame(0, 0, &fLeft, &fTop);
  PortPointerScale(&kx, &ky);
  *pfX = (x - fLeft) * kx;
  *pfY = (y - fTop) * ky;
}

void Grip(float x, float y)
{
  double gx, gy;
  ToGame(x, y, &gx, &gy);
  PortViewGrip(gx, gy);
  g_fZoom = PortCameraZoom();
  g_fGripX = x;
  g_fGripY = y;
}

void Drag(float x, float y, double fZoom)
{
  double gx, gy;
  if (g_nDoes == PANS) {
    x = g_fGripX + (x - g_fGripX) * Feel(TOUCH_FEEL_MAP);
    y = g_fGripY + (y - g_fGripY) * Feel(TOUCH_FEEL_MAP);
  }
  ToGame(x, y, &gx, &gy);
  PortViewGripMove(gx, gy, fZoom);
}

// A drag begins at x, y with what it does.
void DragBegin(int nAct, float x, float y)
{
  const float fAt = y - Above();
  switch (nAct) {
    case PAD_ACT_NONE: g_nDoes = OVER; break;
    case TOUCH_ACT_PAN:
      g_nDoes = PANS;
      Grip(x, y);
      break;
    case PAD_ACT_ATTACKBOX:
      if (!PortHudOwnUnits()) {
        g_nDoes = OVER;
        break;
      }
      if (!GroupAttackOn()) {
        g_nDoes = ATTACKS;  // a game without the group attack: they go to the box's middle and fight there
        break;
      }
      [[fallthrough]];
    case PAD_ACT_BOX:
      g_nDoes = BOXES;
      g_bRightBox = nAct == PAD_ACT_ATTACKBOX;
      if (g_bRightBox)
        GroupAttackPress();
      PortPointerPut(x, fAt);
      WinMsgRemoteMouse(g_bRightBox ? WM_RBUTTONDOWN : WM_LBUTTONDOWN, static_cast<int>(x), static_cast<int>(fAt));
      break;
    case PAD_ACT_SWEEP:
      g_nDoes = SWEEPS;
      PortPointerPut(x, fAt);
      PortPadPost(PAD_ACT_SWEEP, x, fAt, PAD_POST_BEGIN);
      break;
    case PAD_ACT_WHEEL:
      g_nDoes = WHEELS;
      PortPadRingTouch(PAD_RING_OPEN, x, fAt);
      break;
    default:
      g_nDoes = POINTS;
      g_nPointAct = nAct;
      break;
  }
}

// A second finger on the map, or one of the two gone: the map is held afresh from where they are.
void Regrip(void)
{
  const Finger *ap[2];
  const int n = OnTheMap(ap);
  if (n == 2) {
    if (g_nDoes == OVER || g_nDoes == BOXES || g_nDoes == SWEEPS || g_nDoes == ATTACKS || g_nDoes == WHEELS || g_nDoes == CARRIES)
      return;
    g_nDoes = PINCHES;
    g_fMidX = (ap[0]->x + ap[1]->x) / 2;
    g_fMidY = (ap[0]->y + ap[1]->y) / 2;
    g_fSpan = (std::max)(hypotf(ap[0]->x - ap[1]->x, ap[0]->y - ap[1]->y), Mm());
    Grip(g_fMidX, g_fMidY);
  } else if (n == 1 && g_nDoes == PINCHES) {
    PortCameraRemember();
    g_nDoes = PANS;
    Grip(ap[0]->x, ap[0]->y);
  } else if (n == 0) {
    g_nDoes = NOTHING;
  }
}

void Down(const Event &e)
{
  const int nTile = TileAt(e.x, e.y);
  g_nNeeds = nTile >= 0 && nTile >> 8 == TOUCH_TILE_ORDER && Grey(nTile & 255) ? nTile & 255 : -1;
  g_fNeedsUntil = 0;
  g_fingers.push_back(Finger{e.id, e.x, e.y, e.x, e.y, e.fAt, nTile, nTile >= 0 && HeldBegins(nTile)});
  if (nTile >= 0)
    return;
  const Finger *ap[2];
  if (OnTheMap(ap) >= 2) {
    Regrip();
    return;
  }
  if (PortPadShown().bRing) {
    g_nDoes = WHEELS;
    PortPadRingTouch(PAD_RING_OPEN, e.x, e.y);
    return;
  }
  // a building being placed goes with the finger
  g_nDoes = placebox_is_on() ? PLACES : WAITS;
  if (g_nDoes == PLACES)
    PlaceAt(e.x, e.y - Above());
}

void Move(Finger &f)
{
  // a building pulled off its button goes with the finger, and so do Rally and Patrol
  const bool bOff = f.nTile >= 0 && f.nTile >> 8 == TOUCH_TILE_ORDER && TileAt(f.x, f.y) != f.nTile && g_nDoes == NOTHING && OnMap(f.x, f.y);
  const int nWay = bOff ? WayOf(f.nTile & 255) : static_cast<int>(PORT_WAY_NONE);
  if (nWay != PORT_WAY_NONE) {
    Press(f.nTile);
    f.nTile = -1;
    f.x0 = f.x;
    f.y0 = f.y;
    g_nDoes = CARRIES;
    g_nCarries = nWay;
  } else if (bOff && Builds(f.nTile & 255)) {
    Press(f.nTile);
    f.nTile = -1;
    f.x0 = f.x;
    f.y0 = f.y;
    g_nDoes = BRINGS;
  }
  if (f.nTile >= 0)
    return;
  const Finger *ap[2];
  const int n = OnTheMap(ap);
  if ((g_nDoes == WAITS || g_nDoes == HELD) && hypotf(f.x - f.x0, f.y - f.y0) > Feel(TOUCH_FEEL_SLIP) * Mm()) {
    const int nAct = Aiming()                    ? static_cast<int>(TOUCH_ACT_PAN)
                     : g_nNext == PAD_ACT_ATTACK ? static_cast<int>(PAD_ACT_ATTACKBOX)
                     : g_nNext != PAD_ACT_NONE   ? g_nNext
                                                 : DoesOf(g_nDoes == HELD ? TOUCH_HOLD : TOUCH_DRAG);
    if (!Aiming())
      NextUsed();
    DragBegin(nAct, f.x0, f.y0);
    if (g_nDoes == BOXES || g_nDoes == SWEEPS)
      return;  // the press is to be seen where the finger went down
  }
  const float y = f.y - Above();
  if (g_nDoes == PANS) {
    Drag(f.x, f.y, PortCameraZoom());
  } else if (g_nDoes == PINCHES && n == 2) {
    const float fSpan = (std::max)(hypotf(ap[0]->x - ap[1]->x, ap[0]->y - ap[1]->y), Mm());
    Drag((ap[0]->x + ap[1]->x) / 2, (ap[0]->y + ap[1]->y) / 2, DoesOf(TOUCH_TWO) == TOUCH_ACT_PAN ? g_fZoom : g_fZoom * g_fSpan / fSpan);
  } else if (g_nDoes == PLACES) {
    PlaceAt(f.x, y);
  } else if (g_nDoes == BOXES) {
    PortPointerPut(f.x, y);
  } else if (g_nDoes == SWEEPS) {
    PortPointerPut(f.x, y);
    PortPadPost(PAD_ACT_SWEEP, f.x, y, PAD_POST_DO);
  } else if (g_nDoes == WHEELS) {
    PortPadRingTouch(PAD_RING_AIM, f.x, f.y);
  }
}

void Up(size_t i, bool bLost)
{
  const Finger f = g_fingers[i];
  g_fingers.erase(g_fingers.begin() + static_cast<ptrdiff_t>(i));
  if (f.nTile >= 0) {
    if (f.bHeld)
      HeldEnds(f.nTile);
    else if (!bLost && TileAt(f.x, f.y) == f.nTile)
      Press(f.nTile);
    return;
  }
  const float y = f.y - Above();
  switch (g_nDoes) {
    case BOXES:
      WinMsgRemoteMouse(g_bRightBox ? WM_RBUTTONUP : WM_LBUTTONUP, static_cast<int>(f.x), static_cast<int>(y));
      if (g_bRightBox)
        Buzz();
      break;
    case SWEEPS: PortPadPost(PAD_ACT_SWEEP, f.x, y, PAD_POST_END); break;
    case WHEELS: PortPadRingTouch(PAD_RING_END, f.x, f.y); break;
    case ATTACKS:
      if (!bLost)
        DoAt(PAD_ACT_ATTACK, (f.x0 + f.x) / 2, (f.y0 + f.y) / 2 - Above());
      break;
    case POINTS:
      if (!bLost)
        DoAt(g_nPointAct, f.x, y);
      break;
    case CARRIES:
      if (Aiming()) {
        const bool bThere = !bLost && OnMap(f.x, y);
        PortPadPost(bThere ? PAD_ACT_CHOOSE : PAD_ACT_CANCEL, bThere ? f.x : 0, bThere ? y : 0);
        if (bThere)
          Buzz();
      }
      break;
    case BRINGS: break;
    case PLACES:
      if (!bLost && !PortTouchNow().bAsk && placebox_is_on())
        PlaceTake();
      break;
    case WAITS:
    case HELD:
      if (!bLost)
        Tap(f.x, f.y);
      break;
    default:
      Regrip();
      return;
  }
  g_nDoes = OVER;
  Regrip();
}

// A dialog or a menu has opened, or the game has ended: nothing is under way.
void LetGo(void)
{
  if (g_nDoes == SWEEPS)
    PortPadPost(PAD_ACT_SWEEP, 0, 0, PAD_POST_END);
  if (g_nDoes == BOXES && !g_fingers.empty())
    WinMsgRemoteMouse(g_bRightBox ? WM_RBUTTONUP : WM_LBUTTONUP, static_cast<int>(g_fingers[0].x), static_cast<int>(g_fingers[0].y));
  g_fingers.clear();
  g_events.clear();
  g_nDoes = NOTHING;
  g_nNext = PAD_ACT_NONE;
  QueueHold(-1);
}

void Put(int nKind, SDL_FingerID id, float x, float y)
{
  g_fLast = SDL_GetTicksNS() / 1e9;
  if (nKind == FINGER_MOVE && !g_events.empty() && g_events.back().nKind == FINGER_MOVE && g_events.back().id == id) {
    g_events.back().x = x;
    g_events.back().y = y;
    return;
  }
  g_events.push_back(Event{nKind, id, x, y, g_fLast});
}

bool FingerEvent(int nKind, SDL_FingerID id, float x, float y)
{
  const auto at = std::find(g_ours.begin(), g_ours.end(), id);
  g_bOn = true;
  g_nBy = 1;
  if (nKind == FINGER_DOWN) {
    if (at != g_ours.end() || !Ours(x, y))
      return false;
    g_ours.push_back(id);
  } else if (at == g_ours.end()) {
    g_bRestPointer = g_bRestPointer || nKind != FINGER_MOVE;
    return false;
  } else if (nKind != FINGER_MOVE) {
    g_ours.erase(at);
  }
  Put(nKind, id, x, y);
  return true;
}

// A test's fingers on a hidden window: {"fingers": [[x, y], ...]}, as they are until the next, in
// the window's pixels, {"mm": pixels a millimetre}.
bool Command(const PortJson &j, std::string *pAnswer)
{
  static std::vector<SDL_FPoint> s_at;
  if (j["mm"].kind == PortJson::NUMBER)
    g_fTestMm = static_cast<float>(j["mm"].Num());
  std::vector<SDL_FPoint> at;
  for (const PortJson &p : j["fingers"].items)
    at.push_back(SDL_FPoint{static_cast<float>(p.At(0).Num()), static_cast<float>(p.At(1).Num())});
  for (size_t i = 0; i < (std::max)(at.size(), s_at.size()); ++i) {
    const bool bWas = i < s_at.size(), bIs = i < at.size();
    const SDL_FPoint p = bIs ? at[i] : s_at[i];
    const bool bTaken = FingerEvent(!bWas ? FINGER_DOWN : bIs ? FINGER_MOVE : FINGER_UP, 1000 + i, p.x, p.y);
    if (i == 0 && !bTaken) {
      g_bFingerMouse = true;
      WinMsgRemoteMouse(WM_MOUSEMOVE, static_cast<int>(p.x), static_cast<int>(p.y));
      if (!bWas || !bIs)
        WinMsgRemoteMouse(bIs ? WM_LBUTTONDOWN : WM_LBUTTONUP, static_cast<int>(p.x), static_cast<int>(p.y));
    }
  }
  s_at = at;
  char sz[200];
  snprintf(sz, sizeof sz, "\"on\":%s,\"does\":%d,\"next\":%d,\"zoom\":%.3f", g_bOn ? "true" : "false", g_nDoes, g_nNext,
           PortCameraZoom());
  *pAnswer = sz;
  // a setup's code read, or the one now as a code
  if (j["code"].kind == PortJson::STRING) {
    PortTouchSetup s;
    const bool bRead = PortTouchFromCode(j["code"].Str(), &s);
    *pAnswer += std::string(",\"read\":") + (bRead ? "true" : "false") + ",\"name\":" + PortJsonQuote(s.name) + ",\"text\":" + PortJsonQuote(s.text);
  }
  for (size_t i = 0; i < PortTouchSetups().size() && i < 1; ++i)
    *pAnswer += ",\"setupCode\":" + PortJsonQuote(PortTouchCode(PortTouchSetups()[i]));
  *pAnswer += ",\"hud\":" + std::string(g_bHud ? "true" : "false") + ",\"tiles\":[";
  // each its kind, its number, what a button does, and its box
  std::lock_guard<std::mutex> lock(g_tilesLock);
  for (size_t i = 0; i < g_tiles.size(); ++i) {
    const Tile &t = g_tiles[i];
    const PortTouchPart *p = PartOf(t.nCode);
    snprintf(sz, sizeof sz, "%s[%d,%d,%d,%.0f,%.0f,%.0f,%.0f]", i ? "," : "", t.nCode >> 8, t.nCode & 255, p != NULL ? p->nAct : -1, t.at.x,
             t.at.y, t.at.w, t.at.h);
    *pAnswer += sz;
  }
  *pAnswer += "]";
  return true;
}

// ---------------------------------------------------------------------------
// Drawn.

bool Shown(void) { return g_bOn && Playing() && !gPlayback && PortHudGameStarted(); }

bool Draw(int nWidth, int nHeight, float, float, float, float)
{
  if (!Shown())
    return false;
  Lay();
  if (!g_bLaid)
    return false;
  PortHudState s;
  PortHudGet(&s);
  PortTouchPicture p;
  p.bOwn = PortHudOwnUnits();
  if (ForUnits(g_nNext) && !p.bOwn)
    g_nNext = PAD_ACT_NONE;
  PortHudKindLife aKinds[16];
  p.kinds.assign(aKinds, aKinds + PortHudKindsChosen(aKinds, 16, &p.nKind));
  Tiles(s, static_cast<int>(p.kinds.size()));
  // the pointer's pixels are the window's, the list's the target's
  const float kx = nWidth / g_screen.w, ky = nHeight / g_screen.h;
  p.pLayout = &g_layout;
  p.screen = g_screen;
  p.kx = kx;
  p.ky = ky;
  p.pState = &s;
  p.bPlates = !g_bHud;
  p.bLate = g_bLate;
  p.nLit = g_nNext != PAD_ACT_NONE ? g_nNextPart : g_nQueue;
  p.nTool = Tools() ? g_nTool : -1;
  for (const Finger &f : g_fingers)
    if (f.nTile >= 0)
      p.nDown = f.nTile;
  // {0} and {1} what a tap and a drag do now
  const int nTap = Aiming() ? static_cast<int>(PAD_ACT_CHOOSE) : g_nNext != PAD_ACT_NONE ? g_nNext : DoesOf(TOUCH_TAP);
  const int nDrag = g_nNext != PAD_ACT_NONE && !Aiming() ? g_nNext : DoesOf(TOUCH_DRAG);
  p.prompt = PortTextF("Tap: {0}    Drag: {1}", {PortTouchActName(nTap != TOUCH_ACT_AUTO ? nTap : PortHudCanGo() ? PAD_ACT_ORDER : PAD_ACT_CHOOSE),
                                                 PortTouchActName(nDrag)});
  PortTouchPaint(p);
  PortTouchBox b;
  bool bFits = false, bGas = false;
  const bool bBuilding = BuildingAt(&b, &bFits, &bGas);
  {
    std::lock_guard<std::mutex> lock(g_tilesLock);
    for (const Tile &t : g_tiles)
      if (placebox_is_on() && (t.nCode >> 8 == TOUCH_TILE_CLEAR || t.nCode >> 8 == TOUCH_TILE_YES))
        PortTouchPaintAsk(p, t.at, t.nCode >> 8 == TOUCH_TILE_YES, bFits, p.nDown == t.nCode);
      else if (t.nCode >> 8 == TOUCH_TILE_CLEAR)
        PortTouchPaintWord(p, t.at, PortText(Aiming() || g_nNext != PAD_ACT_NONE ? "Cancel" : "Clear"), false, p.nDown == t.nCode);
  }
  // what a grey order needs, while a finger is on it and a while after
  if (g_nNeeds >= 0) {
    const double fNow = SDL_GetTicksNS() / 1e9;
    if (p.nDown == PortTouchTile(TOUCH_TILE_ORDER, g_nNeeds) || g_fNeedsUntil == 0)
      g_fNeedsUntil = fNow + NEEDS;
    std::string title;
    std::vector<std::string> lines;
    if (fNow > g_fNeedsUntil || !PortHudNeeds(s.aCard[g_nNeeds], &title, &lines)) {
      g_nNeeds = -1;
    } else {
      std::lock_guard<std::mutex> lock(g_tilesLock);
      for (const Tile &t : g_tiles)
        if (t.nCode == PortTouchTile(TOUCH_TILE_ORDER, g_nNeeds))
          PortTouchPaintNeeds(PortTouchBox{t.at.x * kx, t.at.y * ky, t.at.w * kx, t.at.h * ky}, static_cast<float>(nWidth),
                              static_cast<float>(nHeight), g_screen.m * ky, title, lines);
    }
  }
  // the ground under a finger that places a building, in a box beside it
  const Finger *ap[2];
  if (bBuilding && g_nDoes == PLACES && OnTheMap(ap) == 1) {
    const PortTouchLens l = PortTouchLensAt(g_screen, ap[0]->x, ap[0]->y);
    const PortTouchBox &q = l.picture;
    const float x = (std::max)(0.0f, (std::min)(b.x + (b.w - q.w) / 2, g_screen.w - q.w));
    const float y = (std::max)(0.0f, (std::min)(b.y + (b.h - q.h) / 2, g_screen.h - q.h));
    PortPresentLens(x * kx, y * ky, q.x * kx, q.y * ky, q.w * kx, q.h * ky);
    PortTouchPaintLens(p, l, ap[0]->x, ap[0]->y, PortText(bFits ? "Fits here" : bGas ? "Needs a geyser" : "Blocked here"), bFits);
  }
  // where a finger aims, when that is above it, and the box of an attack
  if (!g_fingers.empty() && g_fingers[0].nTile < 0) {
    const Finger &f = g_fingers[0];
    const float d = Above() * ky, m = Mm() * ky, x = f.x * kx, y = f.y * ky - d;
    if (d > 0 && g_nDoes != PLACES && g_nDoes != BRINGS && g_nDoes != PANS && g_nDoes != PINCHES && g_nDoes != OVER && g_nDoes != NOTHING) {
      UiRing(x - m, y - m, 2 * m, 2 * m, kGold, m, (std::max)(1.0f, m * 0.18f));
      UiFill(x - m * 0.2f, y - m * 0.2f, m * 0.4f, m * 0.4f, kGold, m * 0.2f);
    }
    if (g_nDoes == ATTACKS) {
      const float x0 = f.x0 * kx, y0 = f.y0 * ky - d;
      UiRing((std::min)(x, x0), (std::min)(y, y0), fabsf(x - x0), fabsf(y - y0), UiColor{1, 0.23f, 0.16f, 1}, 0, (std::max)(1.0f, m * 0.18f));
    }
  }
  return true;
}

const PortOverlayLayer kTouchLayer = {"touch", PORT_OVERLAY_PAD - 10, 0, Shown, NULL, Draw, NULL, NULL, NULL, NULL, NULL};
PORT_OVERLAY_LAYER(kTouchLayer);

}  // namespace

bool PortTouchMouse(void) { return g_bFingerMouse; }
float PortTouchSlop(void) { return Feel(TOUCH_FEEL_SLIP) * Mm(); }
bool PortTouchOn(void) { return g_bOn && gwGameMode == 3; }
void PortTouchOff(void)
{
  g_bOn = false;
  g_nBy = 0;
}

PortTouchScreen PortTouchScreenNow(void)
{
  PortTouchScreen s;
  int nW = 0, nH = 0;
  PortPresentClientSize(&nW, &nH);
  s.w = static_cast<float>(nW);
  s.h = static_cast<float>(nH);
  s.m = Mm();
  SDL_Rect safe;
  int nWinW = 0, nWinH = 0;
  SDL_Window *p = WinMsgSdlWindow();
  if (p != NULL && SDL_GetWindowSafeArea(p, &safe) && SDL_GetWindowSize(p, &nWinW, &nWinH) && nWinW > 0) {
    s.l = static_cast<float>(safe.x) * nW / nWinW;
    s.r = static_cast<float>(nWinW - safe.x - safe.w) * nW / nWinW;
  }
  return s;
}

int PortTouchCarries(float *pfX, float *pfY)
{
  const Finger *ap[2];
  if (!g_bOn || CarriesNow() == PORT_WAY_NONE || OnTheMap(ap) != 1)
    return PORT_WAY_NONE;
  *pfX = ap[0]->x;
  *pfY = ap[0]->y - Above();
  if (!OnMap(*pfX, *pfY))
    return PORT_WAY_NONE;
  return CarriesNow();
}

bool PortTouchHudOn(void)
{
  return FullMenus() && gwGameMode == 3 && !gPlayback && !PortLowInUse() && (g_nBy == 1 || (g_nBy < 0 && !PortPadConnected()));
}

std::string PortTouchHudWrite(const char *pszName, const std::string &text)
{
  const std::string folder = std::string(PortDataFolder()) + "cache", path = folder + "\\" + pszName;
  CreateDirectoryA(folder.c_str(), NULL);
  FILE *f = NULL;
  if (fopen_s(&f, path.c_str(), "wb") != 0 || f == NULL)
    return std::string();
  const bool bOk = fwrite(text.data(), 1, text.size(), f) == text.size();
  fclose(f);
  return bOk ? path : std::string();
}

std::string PortTouchHudFile(void)
{
  static std::string s_path;
  static PortTouchScreen s_for;
  static unsigned s_nFor, s_n;
  const PortTouchScreen s = PortTouchScreenNow();
  if (s.w <= 0 || s.h <= 0)
    return s_path;
  if (s_path.empty() || s_nFor != PortTouchChanges() || s.w != s_for.w || s.h != s_for.h || s.m != s_for.m || s.l != s_for.l || s.r != s_for.r) {
    PortTouchScreenSeen(s);
    // two names in turn, so that a changed one is another file to who reads it
    const std::string path = PortTouchHudWrite(++s_n & 1 ? "touch-hud-1.json" : "touch-hud-0.json", PortTouchHudText(PortTouchLayoutNow(s), s));
    if (!path.empty())
      s_path = path;
    s_for = s;
    s_nFor = PortTouchChanges();
  }
  return s_path;
}

bool PortTouchBusy(void) { return !g_fingers.empty() || SDL_GetTicksNS() / 1e9 - g_fLast < 0.3; }

bool PortTouchEvent(const SDL_Event &e)
{
  switch (e.type) {
    case SDL_EVENT_FINGER_DOWN:
    case SDL_EVENT_FINGER_MOTION:
    case SDL_EVENT_FINGER_UP:
    case SDL_EVENT_FINGER_CANCELED: {
      int nW = 0, nH = 0;
      SDL_GetWindowSizeInPixels(WinMsgSdlWindow(), &nW, &nH);
      FingerEvent(e.type == SDL_EVENT_FINGER_DOWN     ? FINGER_DOWN
                  : e.type == SDL_EVENT_FINGER_MOTION ? FINGER_MOVE
                  : e.type == SDL_EVENT_FINGER_UP     ? FINGER_UP
                                                      : FINGER_LOST,
                  e.tfinger.fingerID, e.tfinger.x * nW, e.tfinger.y * nH);
      return true;
    }
    // SDL's mouse for a finger comes before the finger's own event, so it is judged by its place
    case SDL_EVENT_MOUSE_MOTION: {
      if (e.motion.which != SDL_TOUCH_MOUSEID)
        return false;
      const float k = SDL_GetWindowPixelDensity(WinMsgSdlWindow());
      return g_bMouse || ((e.motion.state & SDL_BUTTON_LMASK) == 0 && Ours(e.motion.x * k, e.motion.y * k));
    }
    case SDL_EVENT_MOUSE_BUTTON_DOWN: {
      if (e.button.which != SDL_TOUCH_MOUSEID) {
        g_bOn = g_bFingerMouse = false;
        g_nBy = 0;
        return false;
      }
      g_bFingerMouse = true;
      const float k = SDL_GetWindowPixelDensity(WinMsgSdlWindow());
      g_bMouse = Ours(e.button.x * k, e.button.y * k);
      return g_bMouse;
    }
    case SDL_EVENT_MOUSE_BUTTON_UP: {
      const bool bWas = g_bMouse && e.button.which == SDL_TOUCH_MOUSEID;
      g_bMouse = g_bMouse && !bWas;
      return bWas;
    }
    default: return false;
  }
}

void PortTouchMsg(unsigned long long wParam, long long lParam)
{
  if (!Playing())
    return;
  const int n = static_cast<int>(wParam);
  if (lParam == PORT_TOUCH_ORDER) {
    const char *pszWhy = NULL;
    PortHudPress(n, &pszWhy);
  } else if (lParam == PORT_TOUCH_KIND || lParam == PORT_TOUCH_KIND_ONLY) {
    PortHudKindLife aKinds[16];
    int nShown;
    if (n < PortHudKindsChosen(aKinds, 16, &nShown))
      PortHudKindUse(aKinds[n].nType, lParam == PORT_TOUCH_KIND_ONLY);
  } else if (lParam == PORT_TOUCH_PLACE) {
    int nX, nY;
    PortPointerToGame(LOWORD(wParam), HIWORD(wParam), &nX, &nY);
    PlaceboxTake(nX, nY);
  } else {
    PortHudSelectId(static_cast<unsigned>(wParam), lParam != 0);
  }
}

void PortTouchStep(bool bRest)
{
  static bool s_bTried;
  if (!s_bTried) {
    if (WinMsgWindowHandle() == NULL)
      return;
    s_bTried = true;
    PortControlCommand("touch", Command);
  }
  if (gwGameMode != 3) {
    if (g_bLaid)
      PortTouchLoad();  // the next game may be another player's
    g_bLaid = false;
    g_nTool = TOUCH_TOOL_CHOOSE;
  }
  // a device without a controller begins by touch
  if (!g_bOn && g_nBy < 0 && PortTouchHudOn())
    g_bOn = true;
  if (!bRest)
    return;
  const bool bRestPointer = g_bRestPointer;
  g_bRestPointer = false;
  if (!Playing()) {
    LetGo();
    return;
  }
  // no pointer is left on the HUD, or its tooltip would stay: it waits at the map's middle, where a
  // building that comes up to be placed stands too, unless a finger brings it
  static bool s_bPlacing;
  const bool bComes = g_bOn && placebox_is_on() && !s_bPlacing;
  s_bPlacing = placebox_is_on() != 0;
  const Finger *ap[2];
  if (g_nDoes == BRINGS && s_bPlacing && OnTheMap(ap) == 1) {
    g_nDoes = PLACES;
    PlaceAt(ap[0]->x, ap[0]->y - Above());
  } else if (bRestPointer || bComes) {
    float x, y;
    PortPointerFromGame(g_portView.nWidth / 2.0f, g_portView.nViewRows / 2.0f, &x, &y);
    PlaceAt(x, y);
  }
  if (g_events.empty() && g_fingers.empty())
    return;
  const std::vector<Event> events = std::move(g_events);
  g_events.clear();
  for (const Event &e : events) {
    g_fNow = e.fAt;
    size_t i = 0;
    while (i < g_fingers.size() && g_fingers[i].id != e.id)
      ++i;
    if (e.nKind == FINGER_DOWN) {
      Down(e);
    } else if (i < g_fingers.size()) {
      g_fingers[i].x = e.x;
      g_fingers[i].y = e.y;
      if (e.nKind == FINGER_MOVE)
        Move(g_fingers[i]);
      else
        Up(i, e.nKind == FINGER_LOST);
    }
  }
  g_fNow = SDL_GetTicksNS() / 1e9;
  // a finger still on the map does what a hold is set to, or may now drag by it
  if (g_nDoes == WAITS && OnTheMap(ap) == 1 && !Aiming() && g_nNext == PAD_ACT_NONE && g_fNow - ap[0]->fAt > Feel(TOUCH_FEEL_HOLD)) {
    const float x = ap[0]->x0, y = ap[0]->y0;
    const int nAct = DoesOf(TOUCH_HOLD);
    if (nAct == TOUCH_ACT_PAN || nAct == PAD_ACT_BOX || nAct == PAD_ACT_SWEEP || nAct == PAD_ACT_ATTACKBOX) {
      g_nDoes = HELD;
      Buzz();
    } else if (nAct == PAD_ACT_WHEEL) {
      DragBegin(nAct, x, y);
      Buzz();
    } else if (nAct != PAD_ACT_NONE) {
      DoAt(nAct, x, y - Above());
      g_nDoes = OVER;
    }
  }
  // a group's button held makes the group of what is selected
  for (Finger &f : g_fingers)
    if (f.nTile >> 8 == TOUCH_TILE_GROUP && !f.bHeld && g_fNow - f.fAt > Feel(TOUCH_FEEL_HOLD)) {
      f.bHeld = true;
      PortPadPost(PAD_ACT_SET + ((f.nTile & 255) + 9) % 10, 0, 0);
    }
}
