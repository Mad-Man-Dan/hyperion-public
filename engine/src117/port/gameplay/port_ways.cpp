// port_ways.cpp -- rally points and patrols on the ground (port_ways.h): a see-through strip with small
// arrows along it from a chosen building to where its units go, and between the places chosen units
// patrol, with the game's own order marker at its end. The strip is the kit's (UiWay); it is drawn over
// the map's picture and thinned out where a unit stands on it, so that it lies under them.
#include <windows.h>
#include <math.h>
#include <string.h>
#include <algorithm>
#include <vector>
#include <SDL3/SDL.h>
#include "CUnit.h"
#include "CSprite.h"
#include "CImage.h"
#include "COrder.h"
#include "CThingy.h"
#include "grp.h"
#include "port_ways.h"
#include "port_touch.h"
#include "../front/port_ui.h"
#include "../hud/port_hudpad.h"        // PortHudFromMap
#include "../render/port_console.h"    // PortConsoleHudOn
#include "../render/port_hwcursor.h"   // PortGrpFrameDecode
#include "../render/port_mapmark.h"    // PortMapRoom, PortMarkMinimap
#include "../render/port_present.h"    // PortPresentPaletteRGB
#include "../render/port_view.h"
#include "../../h/selectlimits.h"
#include "../../gen/globals117.h"
#include "../platform/port_globals117.h"

extern CThingy *gBlackX;  // the marker of an order (CThingy.cpp), whose picture the ends are

namespace {

// In tiles: how wide the strip is, how far apart its pairs of arrows are, how far it moves in a second.
const double TILE = 32, WIDE = 0.1, STEP = 0.4, RUN = 0.5;
const float DEVICE = 1.7f;                // as much larger on a screen held in the hand
const double RING_X = 13.5, RING_Y = 8.5;  // the marker's half size on the map, which a strip ends at
const double TOGETHER = 220;               // units whose places are this near patrol together
const int FRAMES = 5, FRAME_MS = 42;
const int kSlot = 21;                      // the marker's frames in the picture atlas
const unsigned kInk = 0xECF0F2;
const order_id_t kPatrol = 0x98;

struct Way {
  double ax, ay, bx, by;      // from, to
  double fHalfW = 0, fHalfH = 0;  // the building it begins at
  bool bPatrol = false, bBack = false;  // bBack: the units walk it both ways
  int nThere = 1, nBack = 0;  // how many walk to b, and to a
};

// A unit's picture on the map, which the strip lies under.
struct Cover {
  double x, y, rx, ry;
};

float Size(void)
{
#if defined(__ANDROID__)
  return DEVICE;
#else
  return PortTouchHudOn() ? DEVICE : 1.0f;
#endif
}

bool Has(void) { return gwGameMode == 3 && !gPlayback && gpStatUnit != NULL && gpStatUnit->bPlayer == g_LocalNationID; }

bool OnField(const CUnit *p) { return p->pSprite != NULL && (p->pSprite->flags.b & 0x20) == 0; }

void Rally(CUnit *p, std::vector<Way> *pOut)
{
  CUnit *pTo = p->pRallyUnit;
  if (pTo == p || (p->wRallyX == 0 && p->wRallyY == 0))
    return;
  Way w;
  w.ax = p->pSprite->wPosX;
  w.ay = p->pSprite->wPosY;
  // its units follow one of the player's own wherever it goes
  const bool bFollow = pTo != NULL && pTo->bPlayer == p->bPlayer && OnField(pTo);
  w.bx = p->wRallyX;
  w.by = p->wRallyY;
  if (bFollow) {
    w.bx = pTo->pSprite->wPosX;
    w.by = pTo->pSprite->wPosY;
  }
  if (w.ax == w.bx && w.ay == w.by)
    return;
  if (p->wType < 228) {
    w.fHalfW = gUnitPlaceboxSize[p->wType].x / 2.0;
    w.fHalfH = gUnitPlaceboxSize[p->wType].y / 2.0;
  }
  pOut->push_back(w);
}

void PatrolAdd(double ax, double ay, double bx, double by, bool bBack, std::vector<Way> *pOut)
{
  auto Near = [](double x0, double y0, double x1, double y1) { return hypot(x0 - x1, y0 - y1) < TOGETHER; };
  for (Way &w : *pOut) {
    if (!w.bPatrol || w.bBack != bBack)
      continue;
    const double n = w.nThere + w.nBack;
    bool bTurned = false;
    if (!Near(ax, ay, w.ax / n, w.ay / n) || !Near(bx, by, w.bx / n, w.by / n)) {
      if (!bBack || !Near(bx, by, w.ax / n, w.ay / n) || !Near(ax, ay, w.bx / n, w.by / n))
        continue;
      bTurned = true;
    }
    w.ax += bTurned ? bx : ax;
    w.ay += bTurned ? by : ay;
    w.bx += bTurned ? ax : bx;
    w.by += bTurned ? ay : by;
    ++(bTurned ? w.nBack : w.nThere);
    return;
  }
  Way w;
  w.ax = ax;
  w.ay = ay;
  w.bx = bx;
  w.by = by;
  w.bPatrol = true;
  w.bBack = bBack;
  pOut->push_back(w);
}

// A patrol's places are its order's and those of the patrols after it, the last being where it began. A
// unit that stops to fight has them all still to come.
void Patrol(CUnit *p, std::vector<Way> *pOut)
{
  double anX[16], anY[16];
  int n = 0;
  if (p->bOrderId == kPatrol) {
    anX[n] = p->wOrderTargetX;
    anY[n++] = p->wOrderTargetY;
  }
  for (const COrder *o = p->pOrderQueueHead; o != NULL && n < 16; o = o->pNext)
    if (o->bOrderId == kPatrol) {
      anX[n] = o->target.pt.x;
      anY[n++] = o->target.pt.y;
    }
  if (n == 2)
    PatrolAdd(anX[1], anY[1], anX[0], anY[0], true, pOut);
  else if (n > 2)
    for (int i = 0; i < n; ++i)
      PatrolAdd(anX[(i + n - 1) % n], anY[(i + n - 1) % n], anX[i], anY[i], false, pOut);
}

std::vector<Way> Ways(void)
{
  std::vector<Way> ways;
  if (!Has())
    return ways;
  for (int i = 0; i < SelectionMax(); ++i) {
    CUnit *p = StatUnits()[i];
    if (p == NULL || p->bPlayer != g_LocalNationID || !OnField(p))
      continue;
    if (p->IsRallyer())
      Rally(p, &ways);
    else
      Patrol(p, &ways);
  }
  for (Way &w : ways)
    if (w.bPatrol) {
      const double n = w.nThere + w.nBack;
      w.ax /= n;
      w.ay /= n;
      w.bx /= n;
      w.by /= n;
      if (w.nBack > w.nThere) {
        std::swap(w.ax, w.bx);
        std::swap(w.ay, w.by);
      }
    }
  return ways;
}

// The ways as the finger that carries the order would have them.
bool Carried(std::vector<Way> *pOut)
{
  float x, y, x0, y0, x1, y1;
  const int nWay = PortTouchCarries(&x, &y);
  if (nWay == PORT_WAY_NONE || !Has())
    return false;
  PortHudFromMap(0, 0, &x0, &y0);
  PortHudFromMap(1000, 1000, &x1, &y1);
  const double bx = (x - x0) * 1000.0 / (x1 - x0), by = (y - y0) * 1000.0 / (y1 - y0);
  Way all;
  all.ax = all.ay = 0;
  int n = 0;
  for (int i = 0; i < SelectionMax(); ++i) {
    CUnit *p = StatUnits()[i];
    if (p == NULL || p->bPlayer != g_LocalNationID || !OnField(p) || (p->IsRallyer() != 0) != (nWay == PORT_WAY_RALLY))
      continue;
    Way w;
    w.ax = p->pSprite->wPosX;
    w.ay = p->pSprite->wPosY;
    w.bx = bx;
    w.by = by;
    if (nWay == PORT_WAY_RALLY) {
      if (p->wType < 228) {
        w.fHalfW = gUnitPlaceboxSize[p->wType].x / 2.0;
        w.fHalfH = gUnitPlaceboxSize[p->wType].y / 2.0;
      }
      pOut->push_back(w);
    }
    all.ax += w.ax;
    all.ay += w.ay;
    ++n;
  }
  if (nWay == PORT_WAY_PATROL && n > 0) {
    all.ax /= n;
    all.ay /= n;
    all.bx = bx;
    all.by = by;
    all.bPatrol = true;
    pOut->push_back(all);
  }
  return n > 0;
}

// ---------------------------------------------------------------------------
// The marker: its frames side by side in the picture atlas, in the game's colours, each pixel of them
// several of the picture's so that it stays sharp when it is drawn larger.

struct Marker {
  const GROUP *pGroup = NULL;
  unsigned char abUsed[256];     // the colours it has, and what they were
  unsigned char abRgb[768];
  int nTimes = 0, nLeft = 0, nTop = 0, nWide = 0, nHigh = 0;  // the frames' common box in the group's
} g_marker;

bool MarkerLoad(void)
{
  const CImage *pImage = gBlackX != NULL && gBlackX->pSprite != NULL ? gBlackX->pSprite->pMainImage : NULL;
  const GROUP *g = pImage != NULL ? pImage->pGroup : NULL;
  if (g == NULL)
    return false;
  unsigned char rgb[768];
  PortPresentPaletteRGB(rgb);
  Marker &m = g_marker;
  bool bSame = m.pGroup == g;
  for (int i = 0; i < 256 && bSame; ++i)
    bSame = !m.abUsed[i] || memcmp(rgb + i * 3, m.abRgb + i * 3, 3) == 0;
  if (bSame)
    return m.nTimes > 0;
  m = Marker();
  m.pGroup = g;
  memset(m.abUsed, 0, sizeof m.abUsed);
  memcpy(m.abRgb, rgb, sizeof rgb);
  int x0 = 9999, y0 = 9999, x1 = 0, y1 = 0;
  for (unsigned i = 0; i < FRAMES; ++i) {
    if (!GroupHasFrame(g, i))
      return false;
    const FRAME &f = g->frames[i];
    if (f.bWidth == 0 || f.bHeight == 0)
      continue;
    x0 = (std::min)(x0, static_cast<int>(f.bOffsetX));
    y0 = (std::min)(y0, static_cast<int>(f._unmapped_01));
    x1 = (std::max)(x1, f.bOffsetX + f.bWidth);
    y1 = (std::max)(y1, f._unmapped_01 + f.bHeight);
  }
  if (x1 <= x0 || y1 <= y0)
    return false;
  // a clear pixel all round
  m.nLeft = x0 - 1;
  m.nTop = y0 - 1;
  m.nWide = x1 - x0 + 2;
  m.nHigh = y1 - y0 + 2;
  const int nTimes = (std::min)(4, (std::min)(static_cast<int>(UI_PICTURE_SIDE) / (m.nWide * FRAMES), static_cast<int>(UI_PICTURE_SIDE) / m.nHigh));
  if (nTimes < 1)
    return false;
  const int W = m.nWide * FRAMES * nTimes, H = m.nHigh * nTimes;
  std::vector<unsigned char> sheet(static_cast<size_t>(W) * H * 4);
  for (int i = 0; i < FRAMES; ++i) {
    const FRAME &f = g->frames[i];
    std::vector<int> px;
    PortGrpFrameDecode(f, &px);
    if (px.size() < static_cast<size_t>(f.bWidth) * f.bHeight)
      continue;
    for (int y = 0; y < f.bHeight * nTimes; ++y)
      for (int x = 0; x < f.bWidth * nTimes; ++x) {
        const int v = px[static_cast<size_t>(y / nTimes) * f.bWidth + x / nTimes];
        if (v < 0)
          continue;
        m.abUsed[v & 255] = 1;
        const size_t at = static_cast<size_t>((f._unmapped_01 - m.nTop) * nTimes + y) * W + (i * m.nWide + f.bOffsetX - m.nLeft) * nTimes + x;
        memcpy(&sheet[at * 4], rgb + (v & 255) * 3, 3);
        sheet[at * 4 + 3] = 255;
      }
  }
  UiPictureSet(kSlot, sheet.data(), W, H);
  m.nTimes = nTimes;
  return true;
}

// The ends shown, and since when: the marker plays once where a place is new, and stays.
struct End {
  double x, y;
  Uint64 nAt;
  bool bSeen;
};
std::vector<End> g_ends;

void DrawEnd(const PortMapRoom &room, double x, double y, float fAlpha, bool bStill, Uint64 nNow)
{
  int nFrame = FRAMES - 1;
  if (!bStill) {
    End *pEnd = NULL;
    for (End &e : g_ends)
      if (hypot(e.x - x, e.y - y) < 24)
        pEnd = &e;
    if (pEnd == NULL) {
      g_ends.push_back(End{x, y, nNow, true});
      pEnd = &g_ends.back();
    }
    pEnd->x = x;
    pEnd->y = y;
    pEnd->bSeen = true;
    nFrame = static_cast<int>((std::min)(static_cast<Uint64>(FRAMES - 1), (nNow - pEnd->nAt) / FRAME_MS));
  }
  const Marker &m = g_marker;
  const double fPer = room.fPer;
  // the game's own stands a pixel off the place (AllocBlackX)
  const float fX = room.X(x + 1 - m.pGroup->wMaxWidth / 2 + m.nLeft), fY = room.Y(y + 1 - m.pGroup->wMaxHeight / 2 + m.nTop);
  const float w = static_cast<float>(m.nWide * m.nTimes), h = static_cast<float>(m.nHigh * m.nTimes);
  UiPicturePart(fX, fY, static_cast<float>(m.nWide * fPer), static_cast<float>(m.nHigh * fPer), kSlot, nFrame * w, 0, (nFrame + 1) * w, h,
                UiColor{1, 1, 1, fAlpha});
}

// ---------------------------------------------------------------------------
// The strip.

// How much of the strip is seen at a place: none in the middle of what stands there.
double Seen(const std::vector<Cover> &covers, double x, double y)
{
  double f = 1;
  for (const Cover &u : covers) {
    const double d = hypot((x - u.x) / u.rx, (y - u.y) / u.ry);
    if (d < 1)
      f *= d < 0.7 ? 0.05 : 0.05 + 0.95 * (d - 0.7) / 0.3;
  }
  return f;
}

// How far from a box's or a ring's middle its edge is, the way c, s.
double EdgeAt(double c, double s, double rx, double ry) { return rx <= 0 || ry <= 0 ? 0 : 1 / hypot(c / rx, s / ry); }

void DrawStrip(const PortMapRoom &room, const Way &w, const std::vector<Cover> &all, float fAlpha, Uint64 nNow)
{
  const double dx = w.bx - w.ax, dy = w.by - w.ay, n = hypot(dx, dy);
  if (n < 1)
    return;
  const double c = dx / n, s = dy / n, k = Size() * TILE, fRing = EdgeAt(c, s, RING_X, RING_Y);
  const double d0 = w.fHalfW > 0 ? EdgeAt(c, s, w.fHalfW, w.fHalfH) : fRing, d1 = n - fRing;
  // the part of it in the room
  double t0 = d0, t1 = d1;
  const double fMore = WIDE * k, L = room.fCamX, T = room.fCamY;
  const double aP[4] = {-c, c, -s, s};
  const double aQ[4] = {w.ax - (L + (room.afClip[0] - room.fX) / room.fPer - fMore), L + (room.afClip[2] - room.fX) / room.fPer + fMore - w.ax,
                        w.ay - (T + (room.afClip[1] - room.fY) / room.fPer - fMore), T + (room.afClip[3] - room.fY) / room.fPer + fMore - w.ay};
  for (int i = 0; i < 4; ++i) {
    if (fabs(aP[i]) < 1e-9) {
      if (aQ[i] < 0)
        return;
    } else if (aP[i] < 0) {
      t0 = (std::max)(t0, aQ[i] / aP[i]);
    } else {
      t1 = (std::min)(t1, aQ[i] / aP[i]);
    }
  }
  if (t1 <= t0)
    return;
  std::vector<Cover> covers;
  for (const Cover &u : all) {
    const double x = u.x - w.ax, y = u.y - w.ay, r = (std::max)(u.rx, u.ry), t = x * c + y * s;
    if (fabs(x * s - y * c) < r && t > t0 - r && t < t1 + r)
      covers.push_back(u);
  }
  const float fPer = static_cast<float>(room.fPer);
  const double fRun = fmod(nNow / 1000.0 * RUN * TILE, STEP * k);
  auto Part = [&](double a, double b, double fA, double fB) {
    UiWay(room.X(w.ax + c * a), room.Y(w.ay + s * a), room.X(w.ax + c * b), room.Y(w.ay + s * b), static_cast<float>(WIDE * k) * fPer,
          static_cast<float>(STEP * k) * fPer, static_cast<float>(a - d0 - fRun) * fPer, static_cast<float>(fA) * fAlpha,
          static_cast<float>(fB) * fAlpha, UiRgb(kInk));
  };
  if (covers.empty()) {
    Part(t0, t1, 1, 1);
    return;
  }
  // in short parts by what stands on it, those wholly clear or wholly hidden in one
  const int nParts = static_cast<int>(ceil((t1 - t0) / 4));
  double fFrom = t0, fWas = Seen(covers, w.ax + c * t0, w.ay + s * t0), fStart = fWas;
  for (int i = 1; i <= nParts; ++i) {
    const double t = t0 + (t1 - t0) * i / nParts, f = Seen(covers, w.ax + c * t, w.ay + s * t);
    if (f != fWas) {
      const double fBefore = t0 + (t1 - t0) * (i - 1) / nParts;
      if (fBefore > fFrom)
        Part(fFrom, fBefore, fStart, fWas);
      Part(fBefore, t, fWas, f);
      fFrom = t;
      fStart = f;
    }
    fWas = f;
  }
  if (t1 > fFrom)
    Part(fFrom, t1, fStart, fWas);
}

std::vector<Cover> Covers(const PortMapRoom &room)
{
  std::vector<Cover> covers;
  const double L = room.fCamX, T = room.fCamY, R = L + (room.afClip[2] - room.fX) / room.fPer, B = T + (room.afClip[3] - room.fY) / room.fPer;
  for (const CUnit *p = CUnit::GetUsedList(); p != NULL; p = p->pNext) {
    if (!OnField(p) || p->pSprite->pMainImage == NULL)
      continue;
    const double x = p->pSprite->wPosX, y = p->pSprite->wPosY;
    if (x < L - 128 || x > R + 128 || y < T - 128 || y > B + 128)
      continue;
    const CImage *i = p->pSprite->pMainImage;
    if (i->pGroup == NULL || !GroupHasFrame(i->pGroup, i->wFrameIndex))
      continue;
    const FRAME &f = i->pGroup->frames[i->wFrameIndex];
    Cover u;
    u.x = x;
    u.y = y - i->pGroup->wMaxHeight / 2 + f._unmapped_01 + f.bHeight / 2.0;
    u.rx = f.bWidth * 0.55;
    u.ry = f.bHeight * 0.55;
    if (u.rx > 0 && u.ry > 0)
      covers.push_back(u);
  }
  return covers;
}

}  // namespace

bool PortWaysDraw(int nWidth, int nHeight, float fX, float fY, float fW, float fH)
{
  const std::vector<Way> ways = Ways();
  std::vector<Way> carried;
  const bool bCarried = Carried(&carried);
  if (ways.empty())
    g_ends.clear();
  PortMapRoom room;
  if ((ways.empty() && !bCarried) || !PortMapRoomOf(fX, fY, fW, fH, &room))
    return false;
  // a HUD is drawn over the map, and so over these
  if (PortConsoleHudOn())
    room.afClip[3] = fY + g_portView.nMapRows * fW / g_portView.nWidth;
  UiBegin(nWidth, nHeight);
  UiPushClip(room.afClip[0], room.afClip[1], room.afClip[2], room.afClip[3]);
  const Uint64 nNow = SDL_GetTicks();
  const std::vector<Cover> covers = Covers(room);
  const bool bMarker = MarkerLoad();
  for (End &e : g_ends)
    e.bSeen = false;
  for (int nPass = 0; nPass < 2; ++nPass) {
    const std::vector<Way> &list = nPass == 0 ? ways : carried;
    const float fAlpha = nPass == 0 && bCarried ? 0.35f : 1.0f;
    for (const Way &w : list)
      DrawStrip(room, w, covers, fAlpha, nNow);
    // an end several have is drawn once
    std::vector<std::pair<double, double>> done;
    auto End = [&](double x, double y, float f) {
      for (const auto &p : done)
        if (hypot(p.first - x, p.second - y) < 10)
          return;
      done.push_back(std::make_pair(x, y));
      DrawEnd(room, x, y, f * fAlpha, nPass == 1, nNow);
    };
    if (bMarker)
      for (const Way &w : list) {
        End(w.bx, w.by, 1);
        if (w.bPatrol)
          End(w.ax, w.ay, 0.5f);
      }
  }
  g_ends.erase(std::remove_if(g_ends.begin(), g_ends.end(), [](const End &e) { return !e.bSeen; }), g_ends.end());
  UiPopClip();
  return true;
}

void PortWaysOnMinimap(std::vector<PortMarkMinimap> *pOut, int nScale)
{
  for (const Way &w : Ways()) {
    PortMarkMinimap one = {};
    one.nShape = MAP_MARK_LINE;
    one.x = w.ax;
    one.y = w.ay;
    one.x2 = w.bx;
    one.y2 = w.by;
    one.nPlayer = -1;
    one.nRgb = kInk;
    one.fWidth = 1;
    one.fEdge = 1;
    pOut->push_back(one);
    one.nShape = MAP_MARK_CIRCLE;
    one.fFill = 1;
    one.fEdge = 0;
    one.r = 1.5 * nScale;
    for (int i = w.bPatrol ? 0 : 1; i < 2; ++i) {
      one.x = i == 0 ? w.ax : w.bx;
      one.y = i == 0 ? w.ay : w.by;
      pOut->push_back(one);
    }
  }
}
