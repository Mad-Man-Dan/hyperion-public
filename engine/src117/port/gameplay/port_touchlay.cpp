// port_touchlay.cpp -- the touch HUD's layout: its parts and their geometry, the ready-made ones, and
// the HUD design's file made of one (port_touchlay.h). The plates are the Mech console's pieces, drawn
// in tenths of a millimetre and written in the design's units.
#include <math.h>
#include <stdio.h>
#include <string.h>
#include <algorithm>
#include "port_touchlay.h"
#include "port_touchset.h"
#include "port_pad.h"
#include "../front/port_text.h"
#include "../platform/port_json.h"

const PortTouchKind kPortTouchKinds[TOUCH_PARTS] = {
    {"map", PT_("Minimap"), 20, 13, 45, {{1, 1}}, 0, 1},
    {"card", PT_("Orders"), 10.4f, 7, 18, {{3, 3}, {5, 2}, {9, 1}, {2, 5}}, 4, 9},
    {"kinds", PT_("Chosen units"), 9, 6.5f, 16, {{4, 1}, {6, 1}, {3, 2}, {2, 3}, {1, 4}}, 5, 6},
    {"portrait", PT_("Portrait"), 14, 9, 30, {{1, 1}}, 0, 1},
    {"groups", PT_("Control groups"), 8, 6.5f, 14, {{5, 1}, {10, 1}, {5, 2}, {2, 5}, {1, 5}}, 5, 10},
    {"resources", PT_("Resources"), 4.4f, 3.2f, 8, {{3, 1}, {1, 3}}, 2, 3},
    {"clock", PT_("Game time"), 4, 3, 8, {{1, 1}}, 0, 1},
    {"prompt", PT_("What a touch does"), 2.6f, 2, 4.5f, {{1, 1}}, 0, 1},
    {"button", PT_("Button"), 13.5f, 8, 26, {{1, 1}}, 0, 1}};

namespace {

const float GAP = 0.6f;       // between a part's cells
const float KEY = 0.74f;      // the key beside five groups, of a cell
const float WIDE = 2.75f;     // a resource's cell, of its height
const float BETWEEN = 0.8f, EDGE = 1.2f;  // between parts, and from the screen's edge

void ShapeOf(const PortTouchPart &p, int *pnCols, int *pnRows)
{
  const PortTouchKind &k = kPortTouchKinds[p.nKind];
  const int n = p.nShape >= 0 && p.nShape < k.nShapes ? p.nShape : 0;
  *pnCols = k.aShapes[n][0];
  *pnRows = k.aShapes[n][1];
}

float PadOf(const PortTouchLayout &l, const PortTouchPart &p)
{
  return p.nKind == TOUCH_PART_PROMPT   ? 0.4f
         : p.nKind == TOUCH_PART_BUTTON ? 0.5f
         : l.nFrame == TOUCH_FRAME_FULL ? 2.1f
         : l.nFrame == TOUCH_FRAME_THIN ? 0.9f
                                        : 0.3f;
}

void OuterOf(const PortTouchLayout &l, const PortTouchPart &p, const PortTouchScreen &s, float *pfW, float *pfH)
{
  PortTouchInner(p, pfW, pfH);
  const float d = PadOf(l, p) * 2;
  *pfW = (*pfW + d) * s.m;
  *pfH = (*pfH + d) * s.m;
}

PortTouchBox InsideOf(const PortTouchLayout &l, const PortTouchPart &p, const PortTouchScreen &s)
{
  const PortTouchBox b = PortTouchPlate(l, p, s);
  const float d = PadOf(l, p) * s.m;
  return PortTouchBox{b.x + d, b.y + d, b.w - 2 * d, b.h - 2 * d};
}

bool Hits(const PortTouchBox &a, const PortTouchBox &b)
{
  return (std::min)(a.x + a.w, b.x + b.w) - (std::max)(a.x, b.x) > 2 && (std::min)(a.y + a.h, b.y + b.h) - (std::max)(a.y, b.y) > 2;
}

float SizeFor(const PortTouchScreen &s) { return s.Square() ? 1.08f : s.w < s.h * 1.9f ? 0.92f : 1.0f; }

// ---------------------------------------------------------------------------
// The ready-made layouts, by eight places round the screen. The parts of one stand in rows from its
// edge, and none covers another: where there is no room they get smaller together.

enum { TL, TR, BL, BR, L, R, T, B, PLACES };
struct Placed {
  PortTouchPart p;
  int nPlace;
};

PortTouchLayout Laid(const std::vector<Placed> &v, int nFrame)
{
  PortTouchLayout l;
  l.nFrame = nFrame;
  for (const Placed &e : v)
    l.parts.push_back(e.p);
  return l;
}

void Pack(std::vector<Placed> *pv, int nPlace, const PortTouchScreen &s, int nFrame)
{
  std::vector<Placed> &v = *pv;
  const PortTouchLayout l = Laid(v, nFrame);
  const float g = BETWEEN * s.m, e0 = EDGE * s.m;
  const bool bTop = nPlace == TL || nPlace == TR || nPlace == T, bBottom = nPlace == BL || nPlace == BR || nPlace == B;
  const bool bLeft = nPlace == TL || nPlace == BL || nPlace == L, bRight = nPlace == TR || nPlace == BR || nPlace == R;
  struct Item {
    int n;
    float w, h;
  };
  std::vector<Item> items;
  float fArea = 0, fWide = 0;
  for (size_t i = 0; i < v.size(); ++i)
    if (v[i].nPlace == nPlace && !v[i].p.bOff) {
      Item t = {static_cast<int>(i), 0, 0};
      OuterOf(l, v[i].p, s, &t.w, &t.h);
      fArea += t.w * t.h;
      fWide = (std::max)(fWide, t.w);
      items.push_back(t);
    }
  if (items.empty())
    return;
  float x0 = s.l + e0, x1 = s.w - s.r - e0;
  if (nPlace == T || nPlace == B)
    for (size_t i = 0; i < v.size(); ++i) {
      if (v[i].p.bOff)
        continue;
      const PortTouchBox b = PortTouchPlate(l, v[i].p, s);
      if (v[i].nPlace == (bTop ? TL : BL))
        x0 = (std::max)(x0, b.x + b.w + g);
      else if (v[i].nPlace == (bTop ? TR : BR))
        x1 = (std::min)(x1, b.x - g);
    }
  float fMost = x1 - x0;
  if (nPlace == L || nPlace == R)
    fMost = fWide;
  else if (bTop && (bLeft || bRight))
    fMost = s.w * 0.47f;
  else if (bLeft || bRight)
    fMost = sqrtf(fArea) * 1.2f;
  fMost = (std::max)(fMost, fWide) + 1;
  struct Row {
    float w = 0, h = 0;
    std::vector<Item> items;
  };
  std::vector<Row> rows;
  for (const Item &t : items) {
    if (rows.empty() || rows.back().w + g + t.w > fMost)
      rows.push_back(Row());
    Row &r = rows.back();
    r.w += (r.items.empty() ? 0 : g) + t.w;
    r.h = (std::max)(r.h, t.h);
    r.items.push_back(t);
  }
  float fAll = g * (rows.size() - 1);
  for (const Row &r : rows)
    fAll += r.h;
  float y = bTop ? e0 : bBottom ? s.h - e0 : s.h / 2 - fAll / 2;
  for (const Row &r : rows) {
    float x = bLeft ? x0 : bRight ? x1 : (x0 + x1) / 2 - r.w / 2;
    for (const Item &t : r.items) {
      PortTouchStand(&v[t.n].p, s, bRight ? x - t.w / 2 : x + t.w / 2, bTop ? y + t.h / 2 : bBottom ? y - t.h / 2 : y + r.h / 2);
      x += bRight ? -(t.w + g) : t.w + g;
    }
    y += bBottom ? -(r.h + g) : r.h + g;
  }
}

// ---------------------------------------------------------------------------
// The design's file.

struct Point {
  float x, y;
};
typedef std::vector<Point> Loop;

// A box with cut corners: top left, top right, bottom right, bottom left.
Loop Cut(float x0, float y0, float x1, float y1, float a, float b, float d, float e)
{
  Loop l;
  for (const Point &p : {Point{x0 + a, y0}, Point{x1 - b, y0}, Point{x1, y0 + b}, Point{x1, y1 - d}, Point{x1 - d, y1}, Point{x0 + e, y1},
                         Point{x0, y1 - e}, Point{x0, y0 + a}})
    if (l.empty() || p.x != l.back().x || p.y != l.back().y)
      l.push_back(p);
  if (l.size() > 1 && l.front().x == l.back().x && l.front().y == l.back().y)
    l.pop_back();
  return l;
}

struct Plates {
  float u;  // the design's units in a tenth of a millimetre
  std::string t;

  static std::string Num(float f)
  {
    char sz[32];
    snprintf(sz, sizeof sz, "%.2f", f);
    return sz;
  }
  void Begin(const std::string &id, float x, float y, float w, float h)
  {
    t += std::string(t.empty() ? "" : ",") + "{\"id\":\"" + id + "\",\"x\":" + Num(x * u) + ",\"y\":" + Num(y * u) + ",\"w\":" + Num(w * u) +
         ",\"h\":" + Num(h * u);
  }
  void Plate(const std::string &id, const char *pszLook, float x, float y, float w, float h, float a, float b, float c, float d,
             const char *pszVisible = NULL)
  {
    Begin(id, x, y, w, h);
    t += std::string(",\"shape\":true,\"look\":\"") + pszLook + "\",\"corners\":[" + Num(a * u) + "," + Num(b * u) + "," + Num(c * u) + "," +
         Num(d * u) + "],\"cornerStyle\":\"chamfer\"" + (pszVisible != NULL ? std::string(",\"visible\":\"") + pszVisible + "\"" : "") + "}";
  }
  void Poly(const std::string &id, const char *pszLook, const std::vector<Loop> &loops)
  {
    float x0 = 1e9f, y0 = 1e9f, x1 = -1e9f, y1 = -1e9f;
    for (const Loop &l : loops)
      for (const Point &p : l) {
        x0 = (std::min)(x0, p.x), x1 = (std::max)(x1, p.x);
        y0 = (std::min)(y0, p.y), y1 = (std::max)(y1, p.y);
      }
    Begin(id, x0, y0, x1 - x0, y1 - y0);
    std::string path;
    for (const Loop &l : loops) {
      for (size_t i = 0; i < l.size(); ++i)
        path += std::string(i == 0 ? (path.empty() ? "M " : " M ") : " L ") + Num((l[i].x - x0) * u) + " " + Num((l[i].y - y0) * u);
      path += " Z";
    }
    t += std::string(",\"shape\":true,\"look\":\"") + pszLook + "\",\"path\":\"" + path + "\",\"pathSize\":[" + Num((x1 - x0) * u) + "," +
         Num((y1 - y0) * u) + "],\"pathFit\":\"stretch\"}";
  }
  void Slot(const char *pszSlot, float x, float y, float w, float h, const char *pszMore = "")
  {
    Begin(pszSlot, x, y, w, h);
    t += std::string(",\"slot\":\"") + pszSlot + "\"" + pszMore + "}";
  }
  // A screen: a bezel round dark glass, brackets at its corners, and the edge an alarm lights.
  void Screen(float x, float y, float w, float h, float bw, float arm)
  {
    Poly("bezel", "bezel", {Cut(x - bw, y - bw, x + w + bw, y + h + bw, bw + 3, 3, bw + 3, 3), Cut(x, y, x + w, y + h, 2, 2, 2, 2)});
    Plate("glass", "screen", x, y, w, h, 2, 2, 2, 2);
    const float a0 = x - 4, b0 = y - 4, a1 = x + w + 4, b1 = y + h + 4, k = 1.6f;
    Poly("brackets", "bracket",
         {{{a0, b0}, {a0 + arm, b0}, {a0 + arm, b0 + k}, {a0 + k, b0 + k}, {a0 + k, b0 + arm}, {a0, b0 + arm}},
          {{a0, b1}, {a0, b1 - arm}, {a0 + k, b1 - arm}, {a0 + k, b1 - k}, {a0 + arm, b1 - k}, {a0 + arm, b1}},
          {{a1, b0}, {a1, b0 + arm}, {a1 - k, b0 + arm}, {a1 - k, b0 + k}, {a1 - arm, b0 + k}, {a1 - arm, b0}},
          {{a1, b1}, {a1 - arm, b1}, {a1 - arm, b1 - k}, {a1 - k, b1 - k}, {a1 - k, b1 - arm}, {a1, b1 - arm}}});
    Plate("edge", "edge", x - 1, y - 1, w + 2, h + 2, 3, 3, 3, 3);
  }
};

const char *const kSeveral = "{selection.count != 1}";

std::string PanelText(const PortTouchLayout &l, const PortTouchPart &p, int nPart, const PortTouchScreen &s, float fUnits)
{
  const PortTouchBox b = PortTouchPlate(l, p, s);
  const float k = s.m / 10, w = b.w / k, h = b.h / k, d = PadOf(l, p) * 10, iw = w - 2 * d, ih = h - 2 * d;
  const bool bFull = l.nFrame == TOUCH_FRAME_FULL, bBand = p.nKind == TOUCH_PART_RESOURCES || p.nKind == TOUCH_PART_CLOCK;
  Plates a = {fUnits * k, std::string()};
  if (p.nKind == TOUCH_PART_BUTTON) {
    a.Plate("rec", "recess", 0, 0, w, h, 4, 13, 4, 13);
    a.Plate("btn", "btn", 4, 4, w - 8, h - 8, 3, 11, 3, 11);
  } else if (!p.bBare && l.nFrame != TOUCH_FRAME_NONE) {
    if (bFull) {
      const float q = (std::min)(14.0f, h * 0.2f);
      a.Plate("shell", "hull.back", 0, 0, w, h, q, 4, q, 4);
      a.Plate("face", "hull", 5, 5, w - 10, h - 10, q - 3, 2, q - 3, 2);
      a.Poly("trim", "trim", {{{5, 2 + q}, {2 + q, 5}, {w - 5, 5}, {w - 5, 7}, {2.83f + q, 7}, {7, 2.83f + q}}});
    } else if (bBand) {
      a.Plate("back", "hull", 0, 0, w, h, 7, 2, 7, 2);
    }
    if (!bBand)
      a.Screen(d, d, iw, ih, bFull ? 8.0f : 6.0f, (std::min)(22.0f, ih * 0.3f));
  } else if (!p.bBare) {
    a.Plate("glass", "screen", 0, 0, w, h, 3, 3, 3, 3);
  }
  auto In = [&](const PortTouchBox &c) { return PortTouchBox{(c.x - b.x) / k, (c.y - b.y) / k, c.w / k, c.h / k}; };
  if (kPortTouchKinds[p.nKind].nShapes > 0 && !p.bBare)
    for (int i = 0; i < PortTouchCells(p); ++i) {
      const PortTouchBox c = In(PortTouchCell(l, p, s, i));
      a.Plate("w" + std::to_string(i), p.nKind != TOUCH_PART_RESOURCES ? "well" : i == 2 ? "cell.lit" : "cell", c.x, c.y, c.w, c.h, 1.5f, 5,
              1.5f, 5, p.nKind == TOUCH_PART_KINDS ? kSeveral : NULL);
    }
  if (PortTouchTurns(p)) {
    const PortTouchBox c = In(PortTouchTurn(l, p, s));
    a.Plate("wt", "cell.lit", c.x, c.y, c.w, c.h, 1.5f, 5, 1.5f, 5);
  }
  if (p.nKind == TOUCH_PART_CLOCK && !p.bBare)
    a.Plate("w0", "cell", d, d, iw, ih, 1.5f, 5, 1.5f, 5);
  switch (p.nKind) {
    case TOUCH_PART_MAP: a.Slot("minimap", d + 1, d + 1, iw - 2, ih - 2); break;
    case TOUCH_PART_PORTRAIT: a.Slot("portrait", d + 1, d + 1, iw - 2, ih - 2); break;
    case TOUCH_PART_KINDS: a.Slot("selection", d, d, iw, ih, ",\"visible\":\"{selection.count == 1}\""); break;
    case TOUCH_PART_RESOURCES: {
      std::string places;
      for (int i = 0; i < 3; ++i) {
        const PortTouchBox c = In(PortTouchCell(l, p, s, i));
        places += std::string(i > 0 ? "," : "") + "[" + Plates::Num((c.x - d) * a.u) + "," + Plates::Num((c.y - d) * a.u) + "," +
                  Plates::Num(c.w * a.u) + "," + Plates::Num(c.h * a.u) + "]";
      }
      a.Slot("resources", d, d, iw, ih, (",\"places\":[" + places + "]").c_str());
      break;
    }
    default: break;
  }
  char sz[256];
  snprintf(sz, sizeof sz, "{\"id\":\"p%d\",\"ax\":\"left\",\"ay\":\"top\",\"x\":%.2f,\"y\":%.2f,\"w\":%.2f,\"h\":%.2f", nPart, b.x * fUnits,
           b.y * fUnits, b.w * fUnits, b.h * fUnits);
  std::string t = sz;
  if (p.fOpacity < 0.995f)
    t += ",\"opacity\":" + Plates::Num(p.fOpacity);
  if (p.bChosen)
    t += ",\"visible\":\"{selection.count > 0}\"";
  return t + ",\"layers\":[" + a.t + "]}";
}

}  // namespace

bool PortTouchPart::operator==(const PortTouchPart &o) const
{
  return nKind == o.nKind && fabsf(s - o.s) < 0.05f && nShape == o.nShape && nAx == o.nAx && nAy == o.nAy && fabsf(dx - o.dx) < 0.05f &&
         fabsf(dy - o.dy) < 0.05f && fabsf(fOpacity - o.fOpacity) < 0.005f && bOff == o.bOff && bChosen == o.bChosen && bBare == o.bBare &&
         nAct == o.nAct && nWorks == o.nWorks && bTool == o.bTool && bAway == o.bAway;
}

void PortTouchInner(const PortTouchPart &p, float *pfW, float *pfH)
{
  const float s = p.s;
  *pfW = *pfH = s;
  switch (p.nKind) {
    case TOUCH_PART_PORTRAIT:
    case TOUCH_PART_BUTTON: *pfH = s * 0.94f; return;
    case TOUCH_PART_CLOCK: *pfW = s * 3.1f; return;
    case TOUCH_PART_PROMPT: *pfW = s * 22; return;
    case TOUCH_PART_MAP: return;
    default: break;
  }
  int c, r;
  ShapeOf(p, &c, &r);
  if (PortTouchTurns(p)) {
    const float f = 5 * s + 5 * GAP + s * KEY;
    *(c > r ? pfW : pfH) = f;
    return;
  }
  *pfW = c * (p.nKind == TOUCH_PART_RESOURCES ? s * WIDE : s) + (c - 1) * GAP;
  *pfH = r * s + (r - 1) * GAP;
}

PortTouchBox PortTouchPlate(const PortTouchLayout &l, const PortTouchPart &p, const PortTouchScreen &s)
{
  PortTouchBox b;
  OuterOf(l, p, s, &b.w, &b.h);
  const float x = p.nAx * 0.5f * s.w + p.dx * s.m + (p.nAx == 0 ? s.l : p.nAx == 2 ? -s.r : 0), y = p.nAy * 0.5f * s.h + p.dy * s.m;
  b.x = (std::max)(0.0f, (std::min)(x - b.w / 2, s.w - b.w));
  b.y = (std::max)(0.0f, (std::min)(y - b.h / 2, s.h - b.h));
  return b;
}

int PortTouchCells(const PortTouchPart &p)
{
  int c, r;
  ShapeOf(p, &c, &r);
  return (std::min)(c * r, kPortTouchKinds[p.nKind].nCells);
}

PortTouchBox PortTouchCell(const PortTouchLayout &l, const PortTouchPart &p, const PortTouchScreen &s, int nCell)
{
  const PortTouchBox in = InsideOf(l, p, s);
  if (kPortTouchKinds[p.nKind].nShapes == 0)
    return in;
  int c, r;
  ShapeOf(p, &c, &r);
  const float g = GAP * s.m, h = p.s * s.m, w = p.nKind == TOUCH_PART_RESOURCES ? h * WIDE : h;
  return PortTouchBox{in.x + (nCell % c) * (w + g), in.y + (nCell / c) * (h + g), w, h};
}

bool PortTouchTurns(const PortTouchPart &p) { return p.nKind == TOUCH_PART_GROUPS && PortTouchCells(p) == 5; }

PortTouchBox PortTouchTurn(const PortTouchLayout &l, const PortTouchPart &p, const PortTouchScreen &s)
{
  const PortTouchBox e = PortTouchCell(l, p, s, 4);
  const float g = GAP * s.m, k = p.s * s.m * KEY;
  int c, r;
  ShapeOf(p, &c, &r);
  return c > 1 ? PortTouchBox{e.x + e.w + g, e.y, k, e.h} : PortTouchBox{e.x, e.y + e.h + g, e.w, k};
}

void PortTouchStand(PortTouchPart *p, const PortTouchScreen &s, float fX, float fY)
{
  p->nAx = fX < s.w * 0.36f ? 0 : fX > s.w * 0.64f ? 2 : 1;
  p->nAy = fY < s.h * 0.36f ? 0 : fY > s.h * 0.64f ? 2 : 1;
  p->dx = (fX - p->nAx * 0.5f * s.w - (p->nAx == 0 ? s.l : p->nAx == 2 ? -s.r : 0)) / s.m;
  p->dy = (fY - p->nAy * 0.5f * s.h) / s.m;
}

std::vector<int> PortTouchCovers(const PortTouchLayout &l, int nPart, const PortTouchScreen &s)
{
  std::vector<int> v;
  const PortTouchPart &p = l.parts[nPart];
  if (p.bOff || p.nKind == TOUCH_PART_PROMPT)
    return v;
  const PortTouchBox b = PortTouchPlate(l, p, s);
  for (size_t i = 0; i < l.parts.size(); ++i)
    if (static_cast<int>(i) != nPart && !l.parts[i].bOff && l.parts[i].nKind != TOUCH_PART_PROMPT && Hits(b, PortTouchPlate(l, l.parts[i], s)))
      v.push_back(static_cast<int>(i));
  return v;
}

bool PortTouchRoom(const PortTouchLayout &l, const PortTouchScreen &s, float w, float h, float fX, float fY, PortTouchBox *pOut)
{
  std::vector<PortTouchBox> taken;
  const float g = BETWEEN * s.m, e = EDGE * s.m;
  for (const PortTouchPart &p : l.parts)
    if (!p.bOff && p.nKind != TOUCH_PART_PROMPT) {
      const PortTouchBox b = PortTouchPlate(l, p, s);
      taken.push_back(PortTouchBox{b.x - g, b.y - g, b.w + 2 * g, b.h + 2 * g});
    }
  float fBest = 1e18f;
  for (float y = e; y + h <= s.h - e; y += s.m * 0.5f)
    for (float x = s.l + e; x + w <= s.w - s.r - e; x += s.m * 0.5f) {
      const float d = (x + w / 2 - fX) * (x + w / 2 - fX) + (y + h / 2 - fY) * (y + h / 2 - fY);
      if (d >= fBest)
        continue;
      const PortTouchBox b = {x, y, w, h};
      bool bFree = true;
      for (const PortTouchBox &t : taken)
        bFree = bFree && !(b.x < t.x + t.w && t.x < b.x + b.w && b.y < t.y + t.h && t.y < b.y + b.h);
      if (bFree) {
        fBest = d;
        *pOut = b;
      }
    }
  return fBest < 1e18f;
}

PortTouchLayout PortTouchReady(int nReady, const PortTouchScreen &s, int nFrame)
{
  const float k = SizeFor(s);
  const bool bPhone = !s.Square();
  std::vector<Placed> v;
  auto Part = [&](int nKind, int nPlace, float fSize = 0, bool bOff = false, int nShape = 0) {
    Placed e;
    e.p.nKind = nKind;
    e.p.s = (fSize > 0 ? fSize : kPortTouchKinds[nKind].s) * k;
    e.p.bOff = bOff;
    e.p.nShape = nShape;
    e.nPlace = nPlace;
    v.push_back(e);
  };
  auto Button = [&](int nAct, int nPlace, float fSize = 0) {
    Part(TOUCH_PART_BUTTON, nPlace, fSize);
    v.back().p.nAct = nAct;
  };
  auto Acts = [&](int nPlace, float fSize = 0) {
    for (int nAct : {static_cast<int>(PAD_ACT_ATTACK), static_cast<int>(PAD_ACT_ATTACKBOX), static_cast<int>(PAD_ACT_ARMY), static_cast<int>(PAD_ACT_SCREEN)})
      Button(nAct, nPlace, fSize);
  };
  if (nReady == TOUCH_READY_PODS) {
    Part(TOUCH_PART_MAP, BL, 25);
    Part(TOUCH_PART_PORTRAIT, B, 17.6f);
    Part(TOUCH_PART_KINDS, B, 8, false, 2);
    Part(TOUCH_PART_CARD, BR);
    Button(PAD_ACT_MENU, TL, 9.5f);
    Part(TOUCH_PART_GROUPS, TL);
    Part(TOUCH_PART_RESOURCES, TR);
    Part(TOUCH_PART_CLOCK, TR);
    Acts(bPhone ? TR : R, bPhone ? 10 : 10.5f);
    Part(TOUCH_PART_PROMPT, T, 0, true);
  } else if (nReady == TOUCH_READY_FEW) {
    Part(TOUCH_PART_MAP, TL, 17);
    Part(TOUCH_PART_RESOURCES, T, 3.8f);
    Button(PAD_ACT_MENU, TR, 8.5f);
    Part(TOUCH_PART_CARD, BR, 9);
    Button(PAD_ACT_ARMY, BL);
    Button(PAD_ACT_ATTACK, BL);
    Part(TOUCH_PART_KINDS, B, 0, true);
    Part(TOUCH_PART_PORTRAIT, B, 0, true);
    Part(TOUCH_PART_GROUPS, TR, 0, true);
    Part(TOUCH_PART_CLOCK, T, 0, true);
    Part(TOUCH_PART_PROMPT, T, 0, true);
  } else {
    Part(TOUCH_PART_MAP, TL);
    Part(TOUCH_PART_RESOURCES, T);
    Part(TOUCH_PART_CLOCK, T);
    Button(PAD_ACT_MENU, TR, 9);
    Part(TOUCH_PART_GROUPS, TR);
    Acts(BL);
    Part(TOUCH_PART_KINDS, B);
    Part(TOUCH_PART_CARD, BR);
    Part(TOUCH_PART_PORTRAIT, B, 0, true);
    Part(TOUCH_PART_PROMPT, T, 0, true);
  }
  for (int nTry = 0; nTry < 14; ++nTry) {
    for (int nPlace = 0; nPlace < PLACES; ++nPlace)
      Pack(&v, nPlace, s, nFrame);
    const PortTouchLayout l = Laid(v, nFrame);
    bool bCovers = false;
    for (size_t i = 0; i < l.parts.size(); ++i)
      bCovers = bCovers || !PortTouchCovers(l, static_cast<int>(i), s).empty();
    if (!bCovers)
      break;
    for (Placed &e : v)
      e.p.s = (std::max)(kPortTouchKinds[e.p.nKind].fLeast, e.p.s * 0.95f);
  }
  PortTouchLayout l = Laid(v, nFrame);
  l.nReady = nReady;
  return l;
}

void PortTouchTools(PortTouchLayout *p, const PortTouchScreen &s, bool bOn)
{
  std::vector<PortTouchPart> &v = p->parts;
  if (!bOn) {
    v.erase(std::remove_if(v.begin(), v.end(), [](const PortTouchPart &e) { return e.bTool; }), v.end());
    for (PortTouchPart &e : v)
      if (e.bAway)
        e.bAway = e.bOff = false;
    return;
  }
  for (const PortTouchPart &e : v)
    if (e.bTool)
      return;
  for (PortTouchPart &e : v)
    if (e.nKind == TOUCH_PART_BUTTON && !e.bOff && (e.nAct == PAD_ACT_ATTACK || e.nAct == PAD_ACT_ATTACKBOX || e.nAct == PAD_ACT_BOX))
      e.bOff = e.bAway = true;
  for (int i = 0; i < TOUCH_TOOLS; ++i) {
    PortTouchPart e;
    e.nKind = TOUCH_PART_BUTTON;
    e.nAct = TOUCH_ACT_TOOL + i;
    e.bTool = true;
    e.s = 12 * SizeFor(s);
    PortTouchBox b;
    float w, h;
    OuterOf(*p, e, s, &w, &h);
    // down the left side from the foot
    if (!PortTouchRoom(*p, s, w, h, s.l + w / 2, s.h, &b))
      b = PortTouchBox{s.l, s.h / 2, w, h};
    PortTouchStand(&e, s, b.x + b.w / 2, b.y + b.h / 2);
    v.push_back(e);
  }
}

void PortTouchMirror(PortTouchLayout *p)
{
  for (PortTouchPart &e : p->parts) {
    e.nAx = 2 - e.nAx;
    e.dx = -e.dx;
  }
}

std::string PortTouchButtonName(int nAct)
{
  switch (nAct) {
    case PAD_ACT_NONE: return PortText("Empty button");
    case PAD_ACT_ARMY: return PortText("Army");
    case PAD_ACT_SCREEN: return PortText("On screen");
    case PAD_ACT_ATTACK: return PortText("Attack");
    case PAD_ACT_BOX: return PortText("Box");
    case PAD_ACT_IDLE: return PortText("Idle");
    case PAD_ACT_LOOK: return PortText("Look there");
    case PAD_ACT_BASE: return PortText("Base");
    case PAD_ACT_ALERT: return PortText("Alert");
    case PAD_ACT_STAND: return PortText("Hold");
    case PAD_ACT_QUEUE: return PortText("Queue");
    case PAD_ACT_CLEAR: return PortText("Clear");
    case TOUCH_ACT_TOOL + TOUCH_TOOL_CHOOSE: return PortText("Choose");
    case TOUCH_ACT_TOOL + TOUCH_TOOL_MOVE: return PortText("Move");
    case TOUCH_ACT_TOOL + TOUCH_TOOL_ATTACK: return PortText("Attack");
    case TOUCH_ACT_TOOL + TOUCH_TOOL_LOOK: return PortText("Look");
    default: return PortPadActName(nAct);
  }
}

std::string PortTouchPartName(const PortTouchPart &p)
{
  return p.nKind == TOUCH_PART_BUTTON ? PortTouchButtonName(p.nAct) : std::string(PortText(kPortTouchKinds[p.nKind].pszName));
}

std::string PortTouchHudText(const PortTouchLayout &l, const PortTouchScreen &s)
{
  // a screen 1080 units high, or on one near square 1440 across (HudPlayer::Layout)
  const float fUnits = s.w * 1080 < s.h * 1440 ? 1440 / s.w : 1080 / s.h;
  const float fHigh = s.h * fUnits;
  std::string t = "{\"version\":3,\"screen\":1080,\"name\":\"Touch\",\"race\":\"terran\",\"assets\":{},\"panels\":[";
  // the messages and the chat, beside what stands at the left of the screen's lower half
  float x = s.l;
  for (const PortTouchPart &p : l.parts) {
    const PortTouchBox b = PortTouchPlate(l, p, s);
    if (!p.bOff && b.x < s.w * 0.25f && b.y < s.h * 0.72f && b.y + b.h > s.h * 0.48f)
      x = (std::max)(x, b.x + b.w);
  }
  char sz[512];
  snprintf(sz, sizeof sz,
           "{\"id\":\"chat\",\"ax\":\"left\",\"ay\":\"top\",\"x\":%.1f,\"y\":%.1f,\"w\":620,\"h\":140,\"layers\":[{\"id\":\"chat\",\"slot\":"
           "\"chat\",\"x\":0,\"y\":0,\"w\":620,\"h\":140}]},"
           "{\"id\":\"alerts\",\"ax\":\"left\",\"ay\":\"top\",\"x\":%.1f,\"y\":%.1f,\"w\":620,\"h\":110,\"layers\":[{\"id\":\"alerts\",\"slot\":"
           "\"alerts\",\"x\":0,\"y\":0,\"w\":620,\"h\":110}]}",
           x * fUnits + 16, fHigh * 0.72f - 260, x * fUnits + 16, fHigh * 0.72f - 114);
  t += sz;
  int nEdge = -1;
  for (size_t i = 0; i < l.parts.size(); ++i) {
    const PortTouchPart &p = l.parts[i];
    if (p.bOff || p.nKind == TOUCH_PART_PROMPT)
      continue;
    t += "," + PanelText(l, p, static_cast<int>(i), s, fUnits);
    if (p.nKind == TOUCH_PART_MAP && l.nFrame != TOUCH_FRAME_NONE)
      nEdge = static_cast<int>(i);
  }
  t += "],\"timelines\":[";
  if (nEdge >= 0) {
    const std::string edge = "p" + std::to_string(nEdge) + ".edge";
    t += "{\"id\":\"attack\",\"on\":\"alert.attack\",\"tracks\":[{\"target\":\"" + edge +
         "\",\"prop\":\"energyColor\",\"keys\":[[0,\"$alert\"]]},{\"target\":\"" + edge +
         "\",\"prop\":\"energy\",\"keys\":[[0,0],[90,1,\"out\"],[1300,0,\"in\"]]}]}";
  }
  return t + "]}";
}

// ---------------------------------------------------------------------------
// The file.

namespace {
const char *const kReadyIds[TOUCH_READYS] = {"standard", "pods", "few"};
const char *const kFrameIds[TOUCH_FRAMES] = {"full", "thin", "none"};
const char *const kWorksIds[TOUCH_WORKS] = {"tap", "held", "stays"};

template <int N>
int IndexOf(const char *const (&a)[N], const std::string &s, int nElse)
{
  for (int i = 0; i < N; ++i)
    if (s == a[i])
      return i;
  return nElse;
}
}  // namespace

std::string PortTouchLayoutJson(const PortTouchLayout &l)
{
  std::string t = std::string("{\"ready\": \"") + kReadyIds[l.nReady] + "\", \"frame\": \"" + kFrameIds[l.nFrame] + "\", \"own\": " +
                  (l.bOwn ? "true" : "false") + ", \"parts\": [";
  for (size_t i = 0; i < l.parts.size(); ++i) {
    const PortTouchPart &p = l.parts[i];
    char sz[160];
    snprintf(sz, sizeof sz, "%s\r\n      {\"part\": \"%s\", \"size\": %.1f, \"at\": [%d, %d, %.2f, %.2f]", i > 0 ? "," : "",
             kPortTouchKinds[p.nKind].pszId, p.s, p.nAx, p.nAy, p.dx, p.dy);
    t += sz;
    if (p.nShape != 0)
      t += ", \"shape\": " + std::to_string(p.nShape);
    if (p.fOpacity < 0.995f) {
      snprintf(sz, sizeof sz, ", \"opacity\": %.2f", p.fOpacity);
      t += sz;
    }
    if (p.nKind == TOUCH_PART_BUTTON)
      t += ", \"does\": \"" + PortTouchActId(p.nAct) + "\"";
    if (p.nWorks != TOUCH_WORKS_TAP)
      t += std::string(", \"works\": \"") + kWorksIds[p.nWorks] + "\"";
    for (const auto &f : {std::make_pair(p.bOff, "off"), std::make_pair(p.bChosen, "chosen"), std::make_pair(p.bBare, "bare"),
                          std::make_pair(p.bTool, "tool"), std::make_pair(p.bAway, "away")})
      if (f.first)
        t += std::string(", \"") + f.second + "\": true";
    t += "}";
  }
  return t + "]}";
}

bool PortTouchLayoutRead(const PortJson &j, PortTouchLayout *pOut)
{
  if (j.kind != PortJson::OBJECT || j["parts"].kind != PortJson::ARRAY)
    return false;
  PortTouchLayout l;
  l.nReady = IndexOf(kReadyIds, j["ready"].Str(), TOUCH_READY_STANDARD);
  l.nFrame = IndexOf(kFrameIds, j["frame"].Str(), TOUCH_FRAME_THIN);
  l.bOwn = j["own"].b;
  auto Within = [](double f, double a, double b) { return static_cast<float>(f >= a ? (f <= b ? f : b) : a); };
  bool abHas[TOUCH_PARTS] = {};
  for (const PortJson &e : j["parts"].items) {
    PortTouchPart p;
    p.nKind = -1;
    for (int k = 0; k < TOUCH_PARTS; ++k)
      if (e["part"].Str() == kPortTouchKinds[k].pszId)
        p.nKind = k;
    // one of each, but any number of buttons
    if (p.nKind < 0 || (p.nKind != TOUCH_PART_BUTTON && abHas[p.nKind]) || l.parts.size() >= 48)
      continue;
    const PortTouchKind &k = kPortTouchKinds[p.nKind];
    p.s = Within(e["size"].Num(k.s), k.fLeast, k.fMost);
    p.nAx = static_cast<int>(Within(e["at"].At(0).Num(), 0, 2));
    p.nAy = static_cast<int>(Within(e["at"].At(1).Num(), 0, 2));
    p.dx = Within(e["at"].At(2).Num(), -400, 400);
    p.dy = Within(e["at"].At(3).Num(), -400, 400);
    p.nShape = static_cast<int>(Within(e["shape"].Num(), 0, (std::max)(0, k.nShapes - 1)));
    p.fOpacity = Within(e["opacity"].Num(1), 0.3, 1);
    p.nWorks = IndexOf(kWorksIds, e["works"].Str(), TOUCH_WORKS_TAP);
    p.bOff = e["off"].b;
    p.bChosen = e["chosen"].b;
    p.bBare = e["bare"].b;
    p.bTool = e["tool"].b;
    p.bAway = e["away"].b;
    if (p.nKind == TOUCH_PART_BUTTON) {
      p.nAct = PortTouchActBy(e["does"].Str());
      if (p.nAct < 0)
        continue;
    }
    abHas[p.nKind] = true;
    l.parts.push_back(p);
  }
  if (l.parts.empty())
    return false;
  *pOut = l;
  return true;
}
