// port_frontfocus.cpp -- a controller in the front end's menus (port_frontkit.h): the element the
// d-pad has selected and its ring, the buttons' icons, and the line of hints. Presentation only.
//
// Every element the screens ask Clicked about can be selected, so a screen has nothing of its own
// to do for the d-pad. While one is selected the frame's pointer stands on it, which gives it the
// look and the help it has under a mouse.
#include <windows.h>
#include <algorithm>
#include <math.h>
#include <string.h>
#include <SDL3/SDL.h>
#include "port_frontkit.h"
#include "port_frontdevice.h"
#include "../gameplay/port_pad.h"
#include "../render/port_present.h"  // PortPointerHide

namespace FrontKit {

namespace {

const float kFar = -100000.0f;

struct Seen {
  uint32_t nId;
  int nLayer;
  uint32_t nScroll;  // the scrolling list it is in, 0 none
  uint32_t nClip;    // what cuts it off, 0 none
  bool bRow, bGold, bTurns;
  const char *pszSay;  // what A does to it
};
std::vector<Seen> g_seen;  // the frame's, in the order they are laid out

struct Layer {
  uint32_t nBox = 0;       // the dialog's frame
  bool bList = false;      // an open pulldown's list
  float fHintX = -1.0f, fHintY = 0.0f;  // where its hints end, when it says
  unsigned nClaims = 0;    // the buttons its buttons wear
  size_t nFrom = 0;        // the first of the open elements that is its own
};
std::vector<Layer> g_layers(1);  // the frame's, the one in front last
int g_nLayer;                    // the one being laid out
Layer g_front;                   // the last frame's front one
int g_nFront;                    // and its place

struct Opened {
  uint32_t nId;
  bool bClip;
};
std::vector<Opened> g_open;

struct Scroller {
  uint32_t nId;
  int nLayer;
  bool bRows;  // by rows rather than pixels
  bool bNow;   // laid out in this frame
  float fPitch;  // from one of its rows to the next, 0 when it shows none
};
std::vector<Scroller> g_scrollers;

// What the screen's own buttons do, for the front layer's hints.
struct Say {
  int nIcon, nIcon2;
  const char *psz;
};
std::vector<Say> g_says;

bool g_bShown;   // a controller was used last, not the mouse
bool g_bParked;  // the pointer stands on the selected element
bool g_bLeave;   // PadLeave
bool g_bStartNext;
uint32_t g_nStart;            // where selecting begins on the front layer
std::vector<uint32_t> g_sel;  // each layer's selected element, so a closed dialog gives back the last
uint32_t g_nGroup;            // the selected one's list
float g_fAtX, g_fAtY;         // and its middle

// what came since the last frame, and what the last one asks of the next
unsigned g_nPressed;  // a bit a button
int g_nDir = -1;      // PAD_UP to PAD_RIGHT
uint32_t g_nHeld;     // what A went down on
uint32_t g_nClick;    // what it came up on
uint32_t g_nLanded;   // what the d-pad has just selected
uint32_t g_nAskId;    // the list to be scrolled
float g_fAskPixels;
int g_nAskRows;
int g_nAgain = -1;    // a direction tried again once its list has scrolled
bool g_bPaged;
int g_nInto;          // how many more frames a list may be scrolled to show the selected element
bool g_bNear;         // selecting begins at the element nearest the pointer
uint32_t g_nWheelTo;  // the list the right stick scrolls

float g_fStickX = kFar, g_fStickY = kFar;  // where the stick has put the pointer
Uint64 g_nStickAt;                         // and when, 0 never
float g_fRealX = kFar, g_fRealY = kFar;    // where the mouse was last

struct Area {
  float l, t, r, b;
  float X(void) const { return (l + r) / 2; }
  float Y(void) const { return (t + b) / 2; }
};

bool AreaOf(uint32_t nId, Area *p)
{
  Clay_ElementId id;
  SDL_zero(id);
  id.id = nId;
  if (nId == 0)
    return false;
  const Clay_ElementData e = Clay_GetElementData(id);
  if (!e.found || e.boundingBox.width < 3.0f || e.boundingBox.height < 3.0f)
    return false;
  p->l = e.boundingBox.x;
  p->t = e.boundingBox.y;
  p->r = p->l + e.boundingBox.width;
  p->b = p->t + e.boundingBox.height;
  return true;
}

bool Holds(const Area &a, float x, float y) { return x >= a.l && x <= a.r && y >= a.t && y <= a.b; }

uint32_t GroupOf(const Seen &s) { return s.nScroll != 0 ? s.nScroll : s.nClip; }

const Seen *Find(uint32_t nId)
{
  for (const Seen &s : g_seen)
    if (s.nId == nId && nId != 0)
      return &s;
  return NULL;
}

const Scroller *ScrollerOf(uint32_t nId)
{
  for (const Scroller &s : g_scrollers)
    if (s.nId == nId && nId != 0)
      return &s;
  return NULL;
}

// Whether the d-pad can go to it from the list nGroup: on the front layer, not a dialog's
// blackout, and not cut off by a list it would enter.
bool Reach(const Seen &s, uint32_t nGroup, Area *p)
{
  if (s.nLayer != g_nFront || !AreaOf(s.nId, p))
    return false;
  if (LowPlace(p->t))
    return true;
  if (p->r - p->l > UiWidth() * 0.98f && p->b - p->t > UiHeight() * 0.98f)
    return false;
  if (GroupOf(s) != 0 && GroupOf(s) == nGroup)
    return true;
  Area clip;
  if (AreaOf(s.nClip, &clip) && !Holds(clip, p->X(), p->Y()))
    return false;
  return p->X() >= 0.0f && p->X() <= UiWidth() && p->Y() >= 0.0f && p->Y() <= UiHeight();
}

bool Inside(const Area &a, const Area &b) { return a.l >= b.l - 1 && a.r <= b.r + 1 && a.t >= b.t - 1 && a.b <= b.b + 1; }

// The nearest element in a direction: as far along it as needed, no further to the side than
// there is reason to, and a list's own rows before what stands beside the list.
const Seen *Next(const Seen &from, const Area &at, int nDir)
{
  const bool bDown = nDir == PAD_UP || nDir == PAD_DOWN;
  const float fSign = nDir == PAD_DOWN || nDir == PAD_RIGHT ? 1.0f : -1.0f;
  const float u = Sc(1);
  const Seen *pBest = NULL;
  float fBest = 0.0f;
  for (const Seen &s : g_seen) {
    Area a;
    if (s.nId == from.nId || !Reach(s, GroupOf(from), &a))
      continue;
    const float fOn = fSign * (bDown ? a.Y() - at.Y() : a.X() - at.X());
    if (fOn <= 2.0f)
      continue;
    const float fGap = bDown ? (fSign > 0 ? a.t - at.b : at.t - a.b) : (fSign > 0 ? a.l - at.r : at.l - a.r);
    const float fLeast = bDown ? fminf(a.b - a.t, at.b - at.t) : fminf(a.r - a.l, at.r - at.l);
    if (!Inside(a, at) && !Inside(at, a) && fGap < -0.5f * fLeast)
      continue;
    const float fSide = bDown ? fmaxf(0.0f, fmaxf(a.l - at.r, at.l - a.r)) : fmaxf(0.0f, fmaxf(a.t - at.b, at.t - a.b));
    // to the side only to what stands level with it, or to another column of the same list
    const bool bSame = GroupOf(s) != 0 && GroupOf(s) == GroupOf(from);
    if (!bDown && fSide > 0.0f && !(bSame && fSide < 300.0f * u))
      continue;
    const float fOff = bDown ? fabsf(a.X() - at.X()) : fabsf(a.Y() - at.Y());
    float f = (fmaxf(0.0f, fGap) + fSide * 2.5f + fOff * 0.08f) / u;
    if (bSame)
      f -= bDown ? 600.0f : 900.0f;
    else if (bDown && fSide > 0.0f)
      f += GroupOf(from) != 0 ? 2000.0f : 500.0f;  // up and down keep to their column while it has more
    if (pBest == NULL || f < fBest) {
      pBest = &s;
      fBest = f;
    }
  }
  return pBest;
}

// The element nearest a point; of one list when nGroup is not 0, and then in its view.
const Seen *Nearest(float x, float y, uint32_t nGroup)
{
  const Seen *pBest = NULL;
  float fBest = 0.0f;
  for (const Seen &s : g_seen) {
    Area a;
    if ((nGroup != 0 && GroupOf(s) != nGroup) || !Reach(s, 0, &a))
      continue;
    const float dx = fmaxf(0.0f, fmaxf(a.l - x, x - a.r)), dy = fmaxf(0.0f, fmaxf(a.t - y, y - a.b));
    const float f = hypotf(dx, dy) + 0.05f * hypotf(a.X() - x, a.Y() - y);
    if (pBest == NULL || f < fBest) {
      pBest = &s;
      fBest = f;
    }
  }
  return pBest;
}

const Seen *First(void)
{
  const Seen *pGold = NULL, *pAny = NULL;
  for (const Seen &s : g_seen) {
    Area a;
    if (!Reach(s, 0, &a) && s.nId != g_nStart)
      continue;
    if (s.nId == g_nStart && s.nLayer == g_nFront)
      return &s;
    if (pGold == NULL && s.bGold)
      pGold = &s;
    if (pAny == NULL)
      pAny = &s;
  }
  return pGold != NULL ? pGold : pAny;
}

void Ask(uint32_t nId, float fPixels, int nRows)
{
  g_nAskId = nId;
  g_fAskPixels = fPixels;
  g_nAskRows = nRows;
}

// How far its list is to scroll for the element to show, with some of what is round it; all the
// way for the first and the last, whose list may have more above and under them.
float IntoView(const Seen &s, const Area &at)
{
  Area list;
  if (!AreaOf(s.nScroll, &list))
    return 0.0f;
  bool bFirst = true, bLast = true;
  for (const Seen &o : g_seen) {
    Area a;
    if (o.nScroll != s.nScroll || o.nLayer != s.nLayer || !AreaOf(o.nId, &a))
      continue;
    bFirst = bFirst && a.t >= at.t - 2.0f;
    bLast = bLast && a.b <= at.b + 2.0f;
  }
  const float fRound = fminf(Sc(40), fmaxf(0.0f, (list.b - list.t - (at.b - at.t)) / 2));
  if (at.t < list.t + fRound)
    return bFirst ? -100000.0f : at.t - list.t - fRound;
  if (at.b > list.b - fRound)
    return bLast ? 100000.0f : at.b - list.b + fRound;
  return 0.0f;
}

void Step(void)
{
  const int nDir = g_nAgain >= 0 ? g_nAgain : g_nDir;
  const bool bAgain = g_nAgain >= 0;
  const bool bPaged = g_bPaged;
  g_nAgain = -1;
  g_bPaged = false;
  uint32_t &nSel = g_sel[static_cast<size_t>(g_nFront)];
  const Seen *p = g_nTabStep != 0 ? NULL : Find(nSel);
  Area at;
  if (p != NULL && (p->nLayer != g_nFront || !AreaOf(p->nId, &at)))
    p = NULL;
  const uint32_t nWas = nSel;
  bool bLand = false;
  if (g_bNear) {
    p = Nearest(g_fAtX, g_fAtY, 0);
  } else if (p == NULL) {
    // gone from its list, which has scrolled: the one now where it was
    if (g_nGroup != 0 && g_nTabStep == 0 && (p = Nearest(g_fAtX, g_fAtY, g_nGroup)) != NULL)
      bLand = true;
    else
      p = First();
  } else if (bPaged) {
    const Seen *q = Nearest(g_fAtX, g_fAtY, GroupOf(*p));
    bLand = q != NULL && q != p;
    p = q != NULL ? q : p;
  } else if (nDir >= 0) {
    const Seen *q = Next(*p, at, nDir);
    const Scroller *pList = ScrollerOf(p->nScroll);
    Area list;
    // a list lays out only the rows it shows: the next one is there once it has scrolled
    if (!bAgain && pList != NULL && pList->bRows && AreaOf(p->nScroll, &list) &&
        (list.b - list.t < 2.2f * (at.b - at.t)) == (nDir == PAD_LEFT || nDir == PAD_RIGHT) &&
        (q == NULL || GroupOf(*q) != GroupOf(*p))) {
      Ask(p->nScroll, 0.0f, nDir == PAD_DOWN || nDir == PAD_RIGHT ? 1 : -1);
      g_nAgain = nDir;
    } else if (q != NULL) {
      p = q;
      bLand = true;
    }
  } else if (g_nWheel != 0 && g_nInto == 0 && GroupOf(*p) != 0) {
    Area clip;
    if (AreaOf(GroupOf(*p), &clip) && !Holds(clip, at.X(), at.Y()))
      if (const Seen *q = Nearest(fminf(fmaxf(at.X(), clip.l), clip.r), fminf(fmaxf(at.Y(), clip.t), clip.b), GroupOf(*p))) {
        p = q;
        bLand = true;
      }
  }
  g_bNear = false;
  if (p == NULL || !AreaOf(p->nId, &at)) {
    nSel = 0;
    g_nGroup = 0;
    g_mouseX = g_mouseY = kFar;
    return;
  }
  nSel = p->nId;
  if (nSel != nWas) {
    g_nInto = 3;
    g_nHeld = 0;
    if (bLand)
      g_nLanded = nSel;
  }
  g_nGroup = GroupOf(*p);
  const Scroller *pList = ScrollerOf(p->nScroll);
  // the triggers a page, where no button wears them
  const int nPage = ((g_front.nClaims >> PAD_LT | g_front.nClaims >> PAD_RT) & 1) != 0
                        ? 0
                        : static_cast<int>(g_nPressed >> PAD_RT & 1) - static_cast<int>(g_nPressed >> PAD_LT & 1);
  if (nPage != 0 && g_nAgain < 0) {
    const Scroller *pTo = pList != NULL ? pList : ScrollerOf(g_nWheelTo);
    Area list;
    if (pTo != NULL && AreaOf(pTo->nId, &list)) {
      int nRows = 0;
      for (const Seen &s : g_seen)
        nRows += s.nScroll == pTo->nId ? 1 : 0;
      Ask(pTo->nId, pTo->bRows ? 0.0f : nPage * 0.85f * (list.b - list.t), pTo->bRows ? nPage * (std::max)(1, nRows - 1) : 0);
      g_bPaged = pTo == pList;
      g_nInto = 0;
    }
  }
  if (g_nInto > 0 && g_nAskId == 0) {
    const float f = pList != NULL && !pList->bRows ? IntoView(*p, at) : 0.0f;
    if (fabsf(f) > 0.5f) {
      Ask(p->nScroll, f, 0);
      --g_nInto;
    } else {
      g_nInto = 0;
    }
  }
  g_fAtX = at.X();
  g_fAtY = at.Y();
  Area clip;
  g_mouseX = g_fAtX;
  g_mouseY = g_fAtY;
  if (AreaOf(p->nClip, &clip)) {
    g_mouseX = fminf(fmaxf(g_mouseX, clip.l + 1), clip.r - 1);
    g_mouseY = fminf(fmaxf(g_mouseY, clip.t + 1), clip.b - 1);
  }
  g_mouseY -= g_fMenuLift;
}

void WheelToFind(void)
{
  g_nWheelTo = 0;
  if (g_bParked)
    if (const Seen *p = Find(g_sel[static_cast<size_t>(g_nFront)]))
      g_nWheelTo = p->nScroll;
  float fBest = 0.0f;
  for (const Scroller &s : g_scrollers) {
    Area a;
    if (g_nWheelTo != 0 && ScrollerOf(g_nWheelTo) != NULL)
      break;
    if (s.nLayer == g_nFront && s.bNow && AreaOf(s.nId, &a) && (a.r - a.l) * (a.b - a.t) > fBest) {
      fBest = (a.r - a.l) * (a.b - a.t);
      g_nWheelTo = s.nId;
    }
  }
}

}  // namespace

float g_fMenuLift;

Decl PadOn(Decl b, int nButton)
{
  b.nPad = nButton;
  return b;
}

bool PadShown(void) { return g_bShown; }
bool PadParked(void) { return g_bParked; }
bool PadBit(int nButton) { return (g_nPressed >> nButton & 1) != 0; }

bool PadTake(int nButton)
{
  g_layers[static_cast<size_t>(g_nLayer)].nClaims |= 1u << nButton;
  return g_nLayer == g_nFront && PadBit(nButton);
}

void PadSay(int nIcon, int nIcon2, const char *psz) { g_says.push_back(Say{nIcon, nIcon2, psz}); }
int PadFront(void) { return g_nFront; }

void PadLayer(const char *pszBox)
{
  Layer l;
  // a part of a dialog that has the buttons to itself is still in the dialog's frame
  l.nBox = g_layers.back().nBox;
  l.fHintX = g_layers.back().fHintX;
  l.fHintY = g_layers.back().fHintY;
  g_layers.push_back(l);
  g_nLayer = static_cast<int>(g_layers.size()) - 1;
  g_layers.back().nFrom = g_open.size();
  g_nStart = 0;
  g_bStartNext = false;
  PadBox(pszBox);
}

void PadBox(const char *pszBox)
{
  if (pszBox == NULL)
    return;
  g_layers[static_cast<size_t>(g_nLayer)].nBox = Id(pszBox).id;
  g_layers[static_cast<size_t>(g_nLayer)].fHintX = -1.0f;
}

void PadHintsAt(float fRight, float fMiddle)
{
  g_layers[static_cast<size_t>(g_nLayer)].fHintX = fRight;
  g_layers[static_cast<size_t>(g_nLayer)].fHintY = fMiddle;
}

PadList::PadList() : nWas(g_nLayer)
{
  Layer l = g_layers[static_cast<size_t>(g_nLayer)];
  l.bList = true;
  l.nClaims = 0;
  l.nFrom = g_open.empty() ? 0 : g_open.size() - 1;  // the list itself
  PadLayer(NULL);
  g_layers.back() = l;
}

PadList::~PadList() { g_nLayer = nWas; }

PadLeave::PadLeave() : bWas(g_bLeave) { g_bLeave = true; }
PadLeave::~PadLeave() { g_bLeave = bWas; }

void PadStart(Clay_ElementId id)
{
  if (g_nStart == 0 && g_nLayer == static_cast<int>(g_layers.size()) - 1)
    g_nStart = id.id;
}

void PadStartNext(void) { g_bStartNext = g_nStart == 0; }

void PadOpen(uint32_t nId, bool bClip) { g_open.push_back(Opened{nId, bClip}); }

void PadClose(void)
{
  if (!g_open.empty())
    g_open.pop_back();
}

void PadSee(Clay_ElementId id, const char *pszSay)
{
  if (g_bLeave || id.id == 0)
    return;
  for (Seen &s : g_seen)
    if (s.nId == id.id) {
      if (pszSay != NULL)
        s.pszSay = pszSay;
      return;
    }
  Seen s = {id.id, g_nLayer, 0, 0, false, false, false, pszSay};
  const size_t nFrom = g_layers[static_cast<size_t>(g_nLayer)].nFrom;
  for (size_t i = g_open.size(); i-- > nFrom;) {
    if (g_open[i].nId == 0)
      continue;
    if (s.nClip == 0 && g_open[i].bClip)
      s.nClip = g_open[i].nId;
    if (s.nScroll == 0 && ScrollerOf(g_open[i].nId) != NULL)
      s.nScroll = g_open[i].nId;
  }
  g_seen.push_back(s);
  if (g_bStartNext) {
    g_bStartNext = false;
    if (g_nStart == 0)
      g_nStart = id.id;
  }
}

static Seen *Last(Clay_ElementId id)
{
  for (size_t i = g_seen.size(); i-- != 0;)
    if (g_seen[i].nId == id.id)
      return &g_seen[i];
  return NULL;
}

bool PadClicked(Clay_ElementId id) { return !g_bLeave && id.id != 0 && g_nClick == id.id; }

bool PadSelected(Clay_ElementId id)
{
  return g_bParked && !g_bLeave && id.id != 0 && static_cast<size_t>(g_nFront) < g_sel.size() &&
         g_sel[static_cast<size_t>(g_nFront)] == id.id;
}

bool PadLanded(Clay_ElementId id) { return id.id != 0 && g_nLanded == id.id; }

bool RowPicked(Clay_ElementId id)
{
  const bool b = Clicked(id);
  if (Seen *p = Last(id))
    p->bRow = true;
  return b || PadLanded(id);
}

int PadTurn(Clay_ElementId id)
{
  PadSee(id, PortText("Change"));
  if (Seen *p = Last(id))
    p->bTurns = true;
  if (!PadSelected(id) || (g_nDir != PAD_LEFT && g_nDir != PAD_RIGHT))
    return 0;
  const int n = g_nDir == PAD_LEFT ? -1 : 1;
  g_nDir = -1;
  return n;
}

bool PadScroll(Clay_ElementId id, bool bRows, float *pfPixels, int *pnRows)
{
  Scroller *p = const_cast<Scroller *>(ScrollerOf(id.id));
  if (p == NULL) {
    g_scrollers.push_back(Scroller{id.id, 0, bRows, false, 0.0f});
    p = &g_scrollers.back();
  }
  p->nLayer = g_nLayer;
  p->bRows = bRows;
  p->bNow = true;
  *pfPixels = 0.0f;
  *pnRows = 0;
  if (g_nAskId == id.id) {
    *pfPixels = g_fAskPixels;
    *pnRows = g_nAskRows;
    g_nAskId = 0;
  }
  if (TouchScrolls())
    return TouchList() == id.id;
  return g_bParked ? g_nWheelTo == id.id : Over(id);
}

uint32_t PadListAt(float x, float y)
{
  Area a;
  uint32_t nAt = 0, nBeside = 0;
  for (size_t i = g_scrollers.size(); i-- != 0;) {
    const Scroller &s = g_scrollers[i];
    if (s.nLayer != g_nFront || !AreaOf(s.nId, &a) || y < a.t || y > a.b)
      continue;
    Clay_ElementId id;
    SDL_zero(id);
    id.id = s.nId;
    const Clay_ScrollContainerData d = s.bRows ? Clay_ScrollContainerData() : Clay_GetScrollContainerData(id);
    const bool bMoves = !d.found || d.contentDimensions.height > d.scrollContainerDimensions.height + 1;
    if (Holds(a, x, y)) {
      if (bMoves)
        return s.nId;
      nAt = nAt != 0 ? nAt : s.nId;
    } else if (bMoves && !s.bRows) {
      nBeside = s.nId;
    }
  }
  return nBeside != 0 ? nBeside : nAt;
}

float PadRowPitch(uint32_t nList)
{
  const Scroller *p = ScrollerOf(nList);
  return p != NULL && p->fPitch > 0 ? p->fPitch : Sc(44);
}

int PadWears(const Decl &b, bool bGold, bool bEnabled, bool *pbPressed)
{
  if (Seen *p = Last(b.d.id))
    p->bGold = bGold;
  const int n = b.nPad == PAD_ITSELF ? (bGold ? static_cast<int>(PAD_WEST) : static_cast<int>(PAD_NOTHING)) : b.nPad;
  if (n < 0)
    return -1;
  Layer &l = g_layers[static_cast<size_t>(g_nLayer)];
  if ((l.nClaims >> n & 1) != 0)
    return -1;  // another button there has it
  l.nClaims |= 1u << n;
  if (g_nLayer != g_nFront)
    return -1;
  *pbPressed = bEnabled && PadBit(n);
  return g_bShown ? n : -1;
}

// ---------------------------------------------------------------------------
// What a controller and the mouse do, between frames.

bool PadPress(int nButton, bool bDown)
{
  if (!bDown) {
    if (nButton == PAD_SOUTH && g_nHeld != 0) {
      if (static_cast<size_t>(g_nFront) < g_sel.size() && g_sel[static_cast<size_t>(g_nFront)] == g_nHeld)
        g_nClick = g_nHeld;
      g_nHeld = 0;
    }
    return true;
  }
  const bool bWas = g_bShown, bClaimed = (g_front.nClaims >> nButton & 1) != 0;
  g_bShown = true;
  if (nButton >= PAD_UP && nButton <= PAD_RIGHT) {
    if (g_bParked) {
      g_nDir = nButton;
    } else {
      // from where the stick left the pointer
      g_bNear = bWas;
      g_fAtX = g_mouseX;
      g_fAtY = g_mouseY + g_fMenuLift;
      g_bParked = true;
      g_fStickX = g_fStickY = kFar;
      for (uint32_t &n : g_sel)
        n = bWas ? 0 : n;
    }
    return true;
  }
  if (nButton == PAD_SOUTH && !bClaimed) {
    if (!g_bParked)
      return false;  // it clicks where the pointer is
    g_nHeld = static_cast<size_t>(g_nFront) < g_sel.size() ? g_sel[static_cast<size_t>(g_nFront)] : 0;
    return true;
  }
  if ((nButton == PAD_EAST && !bClaimed) || nButton == PAD_START)
    return false;  // Escape, and F10
  if (!bWas)
    g_bParked = true;
  g_nPressed |= 1u << nButton;
  return true;
}

void PadStickFrom(float *pfX, float *pfY)
{
  g_bShown = PortPadMenusNow().bOn;
  if (!g_bParked)
    return;
  g_bParked = false;
  g_nHeld = 0;
  if (g_mouseX > kFar / 2) {
    *pfX = g_mouseX;
    *pfY = g_mouseY;
  }
}

void PadStickTo(float fX, float fY)
{
  g_fStickX = fX;
  g_fStickY = fY;
  g_nStickAt = SDL_GetTicks();
}

bool PadMouse(float fX, float fY, bool bMove)
{
  if (fabsf(fX - g_fStickX) <= 2.0f && fabsf(fY - g_fStickY) <= 2.0f)
    return g_bParked;
  // the window tells of the stick's moves late, when the stick is already further on
  if (bMove && g_nStickAt != 0 && SDL_GetTicks() - g_nStickAt < 300)
    return g_bParked;
  // the system tells of a pointer that has not moved, too
  const bool bFirst = g_fRealX == kFar;
  if (bMove && (bFirst || fabsf(fX - g_fRealX) + fabsf(fY - g_fRealY) <= 3.0f)) {
    if (bFirst) {
      g_fRealX = fX;
      g_fRealY = fY;
    }
    return g_bParked;
  }
  g_fRealX = fX;
  g_fRealY = fY;
  g_bShown = g_bParked = false;
  g_nHeld = 0;
  return false;
}

bool PadAny(void) { return g_nPressed != 0 || g_nDir >= 0 || g_nClick != 0; }

void PadDrop(void)
{
  g_nPressed = 0;
  g_nDir = -1;
  g_nClick = 0;
}

void PadReset(void)
{
  PadDrop();
  TouchReset();
  PortPointerHide(false);
  g_sel.clear();
  g_nHeld = g_nLanded = g_nAskId = g_nGroup = 0;
  g_nAgain = -1;
  g_bPaged = g_bNear = false;
  g_front = Layer();
  g_nFront = 0;
}

void PadFrameEnd(void)
{
#if defined(__ANDROID__)
  // a handheld's own controller is there from the start
  static bool s_bBegun;
  if (!s_bBegun && PortPadConnected() && PortPadMenusNow().bOn) {
    s_bBegun = true;
    g_bShown = g_bParked = true;
  }
#endif
  g_nFront = static_cast<int>(g_layers.size()) - 1;
  g_front = g_layers.back();
  g_sel.resize(g_layers.size(), 0);
  g_nLanded = g_nAskId = 0;
  if (g_bParked)
    Step();
  WheelToFind();
  PadDrop();
  for (Scroller &s : g_scrollers) {
    std::vector<float> tops;
    Area a;
    for (const Seen &e : g_seen)
      if (s.bRows && e.nScroll == s.nId && AreaOf(e.nId, &a))
        tops.push_back(a.t);
    std::sort(tops.begin(), tops.end());
    float f = 0;
    for (size_t i = 1; i < tops.size(); ++i)
      if (tops[i] - tops[i - 1] > Sc(20) && (f == 0 || tops[i] - tops[i - 1] < f))
        f = tops[i] - tops[i - 1];
    s.fPitch = f;
  }
  g_seen.clear();
  g_says.clear();
  g_open.clear();
  g_layers.assign(1, Layer());
  g_nLayer = 0;
  g_nStart = 0;
  g_bStartNext = g_bLeave = false;
  for (size_t i = g_scrollers.size(); i-- != 0;)
    if (!g_scrollers[i].bNow)
      g_scrollers.erase(g_scrollers.begin() + static_cast<long>(i));
    else
      g_scrollers[i].bNow = false;
  PortPointerHide(g_bParked);
}

// ---------------------------------------------------------------------------
// The icons, on a box 32 high.

namespace {

struct Point {
  float x, y;
};

// A convex shape, a line of pixels at a time.
void FillShape(const std::vector<Point> &v, UiColor c)
{
  float fTop = v[0].y, fFoot = v[0].y;
  for (const Point &p : v) {
    fTop = fminf(fTop, p.y);
    fFoot = fmaxf(fFoot, p.y);
  }
  for (float y = floorf(fTop); y < fFoot; y += 1.0f) {
    const float a = fmaxf(y, fTop), b = fminf(y + 1.0f, fFoot), m = (a + b) / 2;
    float l = 1e9f, r = -1e9f;
    for (size_t i = 0; i < v.size(); ++i) {
      const Point &p = v[i], &q = v[(i + 1) % v.size()];
      if ((p.y <= m) == (q.y <= m))
        continue;
      const float x = p.x + (q.x - p.x) * (m - p.y) / (q.y - p.y);
      l = fminf(l, x);
      r = fmaxf(r, x);
    }
    if (r > l)
      UiFill(l, a, r - l, b - a, c);
  }
}

void LineShape(const std::vector<Point> &v, UiColor c, float fWidth)
{
  for (size_t i = 0; i < v.size(); ++i)
    UiLine(v[i].x, v[i].y, v[(i + 1) % v.size()].x, v[(i + 1) % v.size()].y, c, fWidth);
}

// A shoulder button: a box with a rounder corner at the top, outward; fOut wider all round.
std::vector<Point> Shoulder(float x, float y, float u, bool bRight, bool bTrigger, float fOut)
{
  const float fW = bTrigger ? 38.0f : 46.0f;
  const float l = (bTrigger ? 5.0f : 4.0f) - fOut, r = (bTrigger ? 33.0f : 42.0f) + fOut;
  const float t = (bTrigger ? 3.0f : 6.5f) - fOut, b = (bTrigger ? 29.0f : 26.5f) + fOut;
  const float fBigX = (bTrigger ? 14.0f : 11.0f) + fOut, fBigY = (bTrigger ? 12.0f : 8.5f) + fOut, s = 3.0f + fOut;
  std::vector<Point> v;
  const auto Corner = [&](Point a, Point c, Point e) {
    for (int i = 0; i <= 6; ++i) {
      const float k = i / 6.0f, n = 1.0f - k;
      Point p = {n * n * a.x + 2 * n * k * c.x + k * k * e.x, n * n * a.y + 2 * n * k * c.y + k * k * e.y};
      if (bRight)
        p.x = fW - p.x;
      v.push_back(Point{x + p.x * u, y + p.y * u});
    }
  };
  Corner({l, t + fBigY}, {l, t}, {l + fBigX, t});
  Corner({r - s, t}, {r, t}, {r, t + s});
  Corner({r, b - s}, {r, b}, {r - s, b});
  Corner({l + s, b}, {l, b}, {l, b - s});
  return v;
}

void Words(float cx, float fBase, float fSize, const char *psz, UiColor c, float u)
{
  const float fPx = roundf(fSize * u);
  const float w = UiTextWidth(UI_FACE_BOLD, fPx, 0.0f, psz);
  // the design sets them heavier than the face is
  UiText(cx - w / 2 - 0.25f * u, fBase, UI_FACE_BOLD, fPx, 0.0f, c, psz);
  UiText(cx - w / 2 + 0.25f * u, fBase, UI_FACE_BOLD, fPx, 0.0f, c, psz);
}

struct IconInk {
  UiColor face, rim, lip, ink, edge;
};

void Face(float x, float y, float u, const IconInk &k)
{
  UiFill(x + 0.6f * u, y + 0.6f * u, 30.8f * u, 30.8f * u, k.edge, 15.4f * u);
  UiFill(x + 2.8f * u, y + 2.8f * u, 26.4f * u, 26.4f * u, k.face, 13.2f * u);
  for (int i = 0; i < 8; ++i) {
    const float a = 0.52f + i * 0.262f, b = a + 0.262f;
    UiLine(x + (16 + 11 * cosf(a)) * u, y + (16 + 11 * sinf(a)) * u, x + (16 + 11 * cosf(b)) * u,
           y + (16 + 11 * sinf(b)) * u, k.lip, 1.8f * u);
  }
  UiRing(x + 1.8f * u, y + 1.8f * u, 28.4f * u, 28.4f * u, k.rim, 14.2f * u, 2.0f * u);
}

}  // namespace

float PadIconWidth(int nIcon)
{
  return nIcon == PAD_LB || nIcon == PAD_RB ? 46.0f / 32 : nIcon == PAD_LT || nIcon == PAD_RT ? 38.0f / 32 : 1.0f;
}

void PadIconDraw(int nIcon, float x, float y, float h, bool bGold, float fAlpha)
{
  const float u = h / 32;
  IconInk k = {kPadFace, kScButtonHi.rim, kScButton.lip, kScInkHi, {0.0f, 0.0f, 0.0f, 0.72f}};
  if (bGold)
    k = {kPadFaceGold, kScAcceptHi.rim, kScAccept.lip, kPadInkGold, {0.0f, 0.0f, 0.0f, 0.72f}};
  for (UiColor *p : {&k.face, &k.rim, &k.lip, &k.ink, &k.edge})
    p->a *= fAlpha;
  const int nMake = PortPadMake();
  const auto Line = [&](float x0, float y0, float x1, float y1, float w) {
    UiLine(x + x0 * u, y + y0 * u, x + x1 * u, y + y1 * u, k.ink, w * u);
  };
  if (nIcon == PAD_LB || nIcon == PAD_RB || nIcon == PAD_LT || nIcon == PAD_RT) {
    const bool bRight = nIcon == PAD_RB || nIcon == PAD_RT, bTrigger = nIcon == PAD_LT || nIcon == PAD_RT;
    FillShape(Shoulder(x, y, u, bRight, bTrigger, 2.5f), k.edge);
    const std::vector<Point> v = Shoulder(x, y, u, bRight, bTrigger, 0.0f);
    FillShape(v, k.face);
    LineShape(v, k.rim, 2.0f * u);
    const std::string name = PortPadButtonName(PortPadNow(), nIcon);
    Words(x + (bTrigger ? (bRight ? 18.6f : 19.4f) : 23.0f) * u, y + (bTrigger ? 22.0f : 21.8f) * u, 14.5f, name.c_str(), k.ink, u);
    return;
  }
  if (nIcon == PAD_ICON_TURN) {
    UiFill(x + 9.0f * u, y + 0.5f * u, 14 * u, 31 * u, k.edge, 2 * u);
    UiFill(x + 0.5f * u, y + 9.0f * u, 31 * u, 14 * u, k.edge, 2 * u);
    UiFill(x + 11.5f * u, y + 3 * u, 9 * u, 26 * u, k.face);
    UiFill(x + 3 * u, y + 11.5f * u, 26 * u, 9 * u, k.face);
    static const Point kCross[] = {{11.5f, 3}, {20.5f, 3}, {20.5f, 11.5f}, {29, 11.5f}, {29, 20.5f}, {20.5f, 20.5f},
                                   {20.5f, 29}, {11.5f, 29}, {11.5f, 20.5f}, {3, 20.5f}, {3, 11.5f}, {11.5f, 11.5f}};
    std::vector<Point> v;
    for (const Point &p : kCross)
      v.push_back(Point{x + p.x * u, y + p.y * u});
    LineShape(v, k.rim, 2 * u);
    FillShape({{x + 6.2f * u, y + 16 * u}, {x + 10 * u, y + 13 * u}, {x + 10 * u, y + 19 * u}}, k.ink);
    FillShape({{x + 25.8f * u, y + 16 * u}, {x + 22 * u, y + 13 * u}, {x + 22 * u, y + 19 * u}}, k.ink);
    return;
  }
  if (nIcon == PAD_ICON_SCROLL) {
    UiFill(x + 0.6f * u, y + 0.6f * u, 30.8f * u, 30.8f * u, k.edge, 15.4f * u);
    FillShape({{x + 16 * u, y}, {x + 20 * u, y + 4.6f * u}, {x + 12 * u, y + 4.6f * u}}, k.rim);
    FillShape({{x + 16 * u, y + 32 * u}, {x + 12 * u, y + 27.4f * u}, {x + 20 * u, y + 27.4f * u}}, k.rim);
    UiFill(x + 6.4f * u, y + 6.4f * u, 19.2f * u, 19.2f * u, k.rim, 9.6f * u);
    UiColor dark = kPadDark;
    dark.a *= fAlpha;
    Words(x + 16 * u, y + 20.6f * u, 13, "R", dark, u);
    return;
  }
  Face(x, y, u, k);
  if (nIcon == PAD_START) {
    if (nMake == PAD_NAMES_NINTENDO) {
      Line(16, 9.5f, 16, 22.5f, 2.7f);
      Line(9.5f, 16, 22.5f, 16, 2.7f);
    } else {
      for (int i = -1; i <= 1; ++i)
        Line(10, 16 + 4.4f * i, 22, 16 + 4.4f * i, 2.1f);
    }
    return;
  }
  if (nIcon == PAD_SELECT) {
    if (nMake == PAD_NAMES_NINTENDO) {
      Line(9.5f, 16, 22.5f, 16, 2.7f);
      return;
    }
    static const Point kBack[] = {{9.6f, 9.8f}, {18, 9.8f}, {18, 17}, {9.6f, 17}};
    for (int i = 0; i < 4; ++i)
      Line(kBack[i].x, kBack[i].y, kBack[(i + 1) % 4].x, kBack[(i + 1) % 4].y, 2.1f);
    Line(14, 17, 14, 22.2f, 2.1f);
    Line(14, 22.2f, 22.4f, 22.2f, 2.1f);
    Line(22.4f, 22.2f, 22.4f, 15, 2.1f);
    Line(22.4f, 15, 18, 15, 2.1f);
    return;
  }
  if (nMake == PAD_NAMES_PLAYSTATION) {
    if (nIcon == PAD_SOUTH) {
      Line(10.6f, 10.6f, 21.4f, 21.4f, 2.7f);
      Line(21.4f, 10.6f, 10.6f, 21.4f, 2.7f);
    } else if (nIcon == PAD_EAST) {
      UiRing(x + 8.45f * u, y + 8.45f * u, 15.1f * u, 15.1f * u, k.ink, 7.55f * u, 2.7f * u);
    } else if (nIcon == PAD_WEST) {
      UiRing(x + 9.05f * u, y + 9.05f * u, 13.9f * u, 13.9f * u, k.ink, 1.0f * u, 2.7f * u);
    } else {
      Line(16, 8.9f, 22.6f, 20.6f, 2.7f);
      Line(22.6f, 20.6f, 9.4f, 20.6f, 2.7f);
      Line(9.4f, 20.6f, 16, 8.9f, 2.7f);
    }
    return;
  }
  static const char *const kLetters[] = {"A", "B", "X", "Y"};
  if (nIcon == PAD_L3 || nIcon == PAD_R3)
    Words(x + 16 * u, y + 20.8f * u, 13.0f, nIcon == PAD_L3 ? "L3" : "R3", k.ink, u);
  if (nIcon >= PAD_SOUTH && nIcon <= PAD_NORTH)
    Words(x + 16 * u, y + 21.7f * u, 16.5f, kLetters[nIcon], k.ink, u);
}

namespace {

void DrawIcon(float x, float y, float, float h, void *pCtx)
{
  const ScDraw &d = *static_cast<const ScDraw *>(pCtx);
  PadIconDraw(d.n, x, y, h, false, d.f);
}

// The ring round the selected element: n 1 gold, 2 a row, whose ring is inside it, 4 pressed.
void DrawRing(float x, float y, float w, float h, void *pCtx)
{
  const int n = static_cast<const ScDraw *>(pCtx)->n;
  const float u = Sc(1);
  const UiColor c = (n & 1) != 0 ? kPadInkGold : kPadRing;
  UiColor glow = (n & 1) != 0 ? kScAcceptHi.rim : kScGlow;
  if ((n & 2) != 0) {
    UiRing(x + 3 * u, y + 3 * u, w - 6 * u, h - 6 * u, c, 3 * u, 2.5f * u);
    UiFill(x + 3 * u, y + 3 * u, 7 * u, h - 6 * u, c, 2 * u);
    return;
  }
  for (int i = 0; i < 5; ++i) {
    glow.a = ((n & 4) != 0 ? 0.42f : 0.30f) * (1.0f - i / 5.0f);
    const float o = (6.5f + 3 * i) * u;
    UiRing(x - o, y - o, w + 2 * o, h + 2 * o, glow, 6 * u + o, 3 * u);
  }
  const float o = 6.5f * u;
  UiRing(x - o, y - o, w + 2 * o, h + 2 * o, c, 5 * u + o, 2.5f * u);
}

void Hint(int nIcon, const char *psz, int nIcon2 = PAD_NOTHING)
{
  Decl h;
  h.d.layout.childGap = Gap(Fs(9));
  h.d.layout.childAlignment.y = CLAY_ALIGN_Y_CENTER;
  Open(h);
  PadIcon(nIcon, 28);
  if (nIcon2 != PAD_NOTHING)
    PadIcon(nIcon2, 28);
  Text(psz, UI_FACE_BOLD, Fs(18), 0.0f, kPadHint);
  Close();
}

}  // namespace

void PadIcon(int nIcon, float fHigh, bool bSeen)
{
  nIcon = PortPadMenuButton(nIcon);
  Decl i;
  i.d.layout.sizing.width = Fixed(Sc(fHigh * PadIconWidth(nIcon)));
  i.d.layout.sizing.height = Fixed(Sc(fHigh));
  if (bSeen)
    i.d.custom.customData = Custom(DrawIcon, kScTab, 1.0f, nIcon);
  Open(i);
  Close();
}

void PadShoulders(void)
{
  Decl p;
  p.d.layout.childGap = Gap(Fs(4));
  p.d.layout.childAlignment.y = CLAY_ALIGN_Y_CENTER;
  Open(p);
  PadIcon(PAD_LB, 26);
  PadIcon(PAD_RB, 26);
  Close();
}

void PadDraw(bool bMenu)
{
  if (!g_bShown)
    return;
  const size_t nTop = g_layers.size() - 1;
  const Layer l = g_layers.back();
  const Seen *p = g_bParked && static_cast<int>(nTop) == g_nFront && nTop < g_sel.size() ? Find(g_sel[nTop]) : NULL;
  Area at;
  if (p != NULL && !AreaOf(p->nId, &at))
    p = NULL;
  // on a second screen in its own units
  struct Units {
    float fWas;
    ~Units() { UiZoom(fWas); }
  } units = {UiZoomNow()};
  if (LowPlace(l.fHintX >= 0.0f ? l.fHintY : 0.0f))
    UiZoom(LowZoom() * 1.1f);
  if (p != NULL) {
    Decl r = Floating(NULL, 0, at.l, at.t, 120, CLAY_ATTACH_POINT_LEFT_TOP, CLAY_ATTACH_POINT_LEFT_TOP);
    r.d.floating.attachTo = CLAY_ATTACH_TO_ROOT;
    r.d.floating.pointerCaptureMode = CLAY_POINTER_CAPTURE_MODE_PASSTHROUGH;
    r.d.layout.sizing.width = Fixed(at.r - at.l);
    r.d.layout.sizing.height = Fixed(at.b - at.t);
    r.d.custom.customData =
        Custom(DrawRing, kScTab, 0.0f, (p->bGold ? 1 : 0) | (p->bRow || l.bList ? 2 : 0) | (g_nHeld == p->nId ? 4 : 0));
    Open(r);
    Close();
  }
  const Scroller *pWheel = ScrollerOf(g_nWheelTo);
  bool bScroll = pWheel != NULL;
  if (bScroll && !pWheel->bRows) {
    // a column of pixels says itself whether it has more than it shows
    Clay_ElementId id;
    SDL_zero(id);
    id.id = g_nWheelTo;
    const Clay_ScrollContainerData d = Clay_GetScrollContainerData(id);
    bScroll = d.found && d.contentDimensions.height > d.scrollContainerDimensions.height + 1.0f;
  }
  const bool bBase = nTop == 0 && bMenu;
  if ((p == NULL || p->pszSay == NULL) && !bScroll && !bBase && !l.bList && g_says.empty())
    return;
  Decl line = Floating("padhints", 0, -Sc(180), -Sc(14), 121, CLAY_ATTACH_POINT_RIGHT_BOTTOM, CLAY_ATTACH_POINT_RIGHT_BOTTOM);
  line.d.floating.attachTo = CLAY_ATTACH_TO_ROOT;
  line.d.floating.pointerCaptureMode = CLAY_POINTER_CAPTURE_MODE_PASSTHROUGH;
  line.d.layout.childGap = Gap(Fs(26));
  line.d.layout.childAlignment.y = CLAY_ALIGN_Y_CENTER;
  Area box;
  if (l.fHintX >= 0.0f) {
    line.d.floating.attachPoints.element = CLAY_ATTACH_POINT_RIGHT_CENTER;
    line.d.floating.attachPoints.parent = CLAY_ATTACH_POINT_LEFT_TOP;
    line.d.floating.offset.x = l.fHintX;
    line.d.floating.offset.y = l.fHintY;
  } else if (AreaOf(l.nBox, &box) && box.b + Sc(46) > UiHeight()) {
    // no room under it: at the end of its last line
    line.d.floating.attachPoints.element = CLAY_ATTACH_POINT_RIGHT_CENTER;
    line.d.floating.attachPoints.parent = CLAY_ATTACH_POINT_LEFT_TOP;
    line.d.floating.offset.x = box.r - Sc(39);
    line.d.floating.offset.y = box.b - Sc(80);
  } else if (AreaOf(l.nBox, &box)) {
    line.d.floating.attachPoints.element = CLAY_ATTACH_POINT_CENTER_TOP;
    line.d.floating.attachPoints.parent = CLAY_ATTACH_POINT_LEFT_TOP;
    line.d.floating.offset.x = box.X();
    line.d.floating.offset.y = box.b + Sc(14);
  }
  Open(line);
  if (p != NULL && p->pszSay != NULL)
    Hint(p->bTurns ? static_cast<int>(PAD_ICON_TURN) : static_cast<int>(PAD_SOUTH), p->pszSay);
  if (l.bList)
    Hint(PAD_EAST, PortText("Close"));
  for (const Say &s : g_says)
    if (!l.bList)
      Hint(s.nIcon, s.psz, s.nIcon2);
  if (bScroll)
    Hint(PAD_ICON_SCROLL, PortText("Scroll"));
  if (bBase)
    Hint(PAD_START, PortText("Menu"));
  Close();
}

}  // namespace FrontKit
