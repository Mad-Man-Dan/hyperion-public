// port_touchdraw.cpp -- the touch HUD's parts drawn (port_touchdraw.h).
#include <math.h>
#include <string.h>
#include <algorithm>
#include <SDL3/SDL.h>
#include "port_touchdraw.h"
#include "port_touchset.h"
#include "port_pad.h"
#include "../front/port_frontkit.h"
#include "../front/port_front_mutators.h"  // MENUS_ART_*
#include "../front/port_text.h"
#include "../front/port_ui.h"
#include "../hud/port_hudpad.h"
#include "../hud/port_wiresheet.h"

using namespace FrontKit;

namespace {

const UiColor kLit = {1.0f, 0.83f, 0.54f, 1}, kDim = {0.56f, 0.63f, 0.68f, 1}, kWords = {0.87f, 0.91f, 0.94f, 1};
const UiColor kGreen = {0.24f, 0.83f, 0.24f, 1}, kAmber = {1.0f, 0.76f, 0.29f, 1}, kRed = {1.0f, 0.23f, 0.16f, 1};

struct Pen {
  const PortTouchPicture &p;
  float a;  // the part's opacity

  UiColor C(UiColor c, float f = 1) const { return UiColor{c.r, c.g, c.b, c.a * a * f}; }
  PortTouchBox At(const PortTouchBox &b) const { return PortTouchBox{p.x + b.x * p.kx, p.y + b.y * p.ky, b.w * p.kx, b.h * p.ky}; }

  // Words with their middle at x, y (nAlign 0 from x on, 2 up to x), made smaller past fMost.
  void Words(const std::string &s, float x, float y, float fSize, UiColor c, int nAlign = 1, float fMost = 0, bool bEdge = false) const
  {
    float w = UiTextWidth(UI_FACE_PETCH_SEMI, fSize, 0, s.c_str());
    if (fMost > 0 && w > fMost) {
      fSize *= fMost / w;
      w = fMost;
    }
    x -= w * nAlign / 2;
    y += fSize * 0.35f;
    if (bEdge)
      for (int i = 0; i < 4; ++i)
        UiText(x + (i & 1 ? 1 : -1) * fSize * 0.08f, y + (i & 2 ? 1 : -1) * fSize * 0.08f, UI_FACE_PETCH_SEMI, fSize, 0,
               C(UiColor{0, 0, 0, 0.6f}), s.c_str());
    UiText(x, y, UI_FACE_PETCH_SEMI, fSize, 0, C(c), s.c_str());
  }
  // A name in one line, or in two parted where they come out most alike.
  static bool Parts(const std::string &s, float fSize, float fMost)
  {
    return UiTextWidth(UI_FACE_PETCH_SEMI, fSize, 0, s.c_str()) > fMost * 1.12f && s.find(' ') != std::string::npos;
  }
  void Name(const std::string &s, float x, float y, float fSize, UiColor c, float fMost) const
  {
    if (!Parts(s, fSize, fMost)) {
      Words(s, x, y, fSize, c, 1, fMost);
      return;
    }
    size_t n = std::string::npos;
    for (size_t i = s.find(' '); i != std::string::npos; i = s.find(' ', i + 1))
      if (n == std::string::npos || (std::max)(i, s.size() - i) < (std::max)(n, s.size() - n))
        n = i;
    Words(s.substr(0, n), x, y - fSize * 0.44f, fSize * 0.86f, c, 1, fMost);
    Words(s.substr(n + 1), x, y + fSize * 0.44f, fSize * 0.86f, c, 1, fMost);
  }
  void Wire(int nType, float x, float y, float fSide, UiColor c) const
  {
    if (p.pfnArt != nullptr)
      p.pfnArt(MENUS_ART_WIRE, nType, x, y, fSide, c);
    else
      PortWireDraw(nType, x, y, fSide, c);
  }
  bool Icon(int nIcon, float x, float y, float fSide, UiColor c) const
  {
    return p.pfnArt != nullptr ? p.pfnArt(MENUS_ART_ICON, nIcon, x, y, fSide, c) : PortHudIcon(nIcon, x, y, fSide, c);
  }
  void Plain(const PortTouchBox &r, bool bLit) const
  {
    const float k = r.h * 0.09f, f = (std::max)(1.0f, r.h * 0.016f);
    UiFill(r.x, r.y, r.w, r.h, C(bLit ? kScMenuSel : kScFillSolid, 0.86f), -k);
    UiRing(r.x, r.y, r.w, r.h, C(bLit ? kGold : kScDdRim), -k, bLit ? f * 2 : f);
  }
  // A button of the HUD's metal: the recess round it, and its face with its top right and bottom left
  // corners cut.
  void Metal(const PortTouchBox &r, bool bDown) const
  {
    const float t = p.screen.m * p.ky / 10;
    UiFill(r.x, r.y, r.w, r.h, C(UiRgb(0x06090C)), -13 * t);
    UiRing(r.x, r.y, r.w, r.h, C(PortHudDress("edge", 0x7FA9C4), 0.4f), -13 * t, (std::max)(1.0f, 0.6f * t));
    UiGradient(r.x + 4 * t, r.y + 4 * t, r.w - 8 * t, r.h - 8 * t, C(bDown ? PortHudDress("cellLit", 0x10283A) : UiRgb(0x121A23)),
               C(bDown ? PortHudDress("cellLitDeep", 0x0B1B28) : UiRgb(0x0C1218)), false, -11 * t);
    UiRing(r.x + 4 * t, r.y + 4 * t, r.w - 8 * t, r.h - 8 * t, C(bDown ? PortHudDress("cellLitLine", 0x6CC8FF) : UiRgb(0x2B3A48)), -11 * t,
           (std::max)(1.0f, 0.8f * t));
  }
  void Glow(const PortTouchBox &r) const
  {
    UiFill(r.x, r.y, r.w, r.h, C(kLit, 0.16f), -r.h * 0.08f);
    UiRing(r.x, r.y, r.w, r.h, C(kLit), -r.h * 0.08f, (std::max)(1.5f, r.h * 0.03f));
  }
};

// A button's mark, r its half height; false for an action without one.
bool Mark(const Pen &pen, int nAct, float x, float y, float r, UiColor ink)
{
  const UiColor c = pen.C(ink);
  const float w = (std::max)(1.5f, r * 0.14f);
  auto line = [&](float a, float b, float d, float e) { UiLine(x + a * r, y + b * r, x + d * r, y + e * r, c, w); };
  auto soldier = [&](float a, float b, float k) {
    UiFill(x + (a - 0.25f * k) * r, y + (b - 0.25f * k) * r, 0.5f * k * r, 0.5f * k * r, c, 0.25f * k * r);
    UiFill(x + (a - 0.42f * k) * r, y + (b + 0.36f * k) * r, 0.84f * k * r, 0.42f * k * r, c, 0.2f * k * r);
  };
  auto corners = [&](float a, float b, float d) {
    for (int i = 0; i < 4; ++i) {
      const float sx = i & 1 ? 1.0f : -1.0f, sy = i & 2 ? 1.0f : -1.0f;
      line(sx * a, sy * b, sx * (a - d), sy * b);
      line(sx * a, sy * b, sx * a, sy * (b - d));
    }
  };
  auto icon = [&](int n) { return pen.Icon(n, x - r * 1.15f, y - r * 1.15f, r * 2.3f, pen.C(UiColor{1, 1, 1, ink.a})); };
  switch (nAct) {
    case PAD_ACT_ARMY:
      soldier(0, -0.65f, 1);
      soldier(-0.6f, 0.1f, 1);
      soldier(0.6f, 0.1f, 1);
      return true;
    case PAD_ACT_SCREEN:
      UiRing(x - r, y - 0.75f * r, 2 * r, 1.5f * r, c, 0.1f * r, w);
      for (int i = -1; i <= 1; ++i)
        soldier(i * 0.52f, -0.05f, 0.7f);
      return true;
    case PAD_ACT_ATTACK:
    case TOUCH_ACT_TOOL + TOUCH_TOOL_ATTACK:
      UiRing(x - 0.65f * r, y - 0.65f * r, 1.3f * r, 1.3f * r, c, 0.65f * r, w);
      line(-1, 0, -0.35f, 0);
      line(0.35f, 0, 1, 0);
      line(0, -1, 0, -0.35f);
      line(0, 0.35f, 0, 1);
      return true;
    case PAD_ACT_BOX:
    case PAD_ACT_ATTACKBOX:
    case PAD_ACT_SWEEP:
      for (int i = 0; i < 4; ++i) {
        const float a = -1 + i * 0.55f, b = -0.75f + i * 0.42f;
        line(a, -0.75f, a + 0.35f, -0.75f);
        line(a, 0.75f, a + 0.35f, 0.75f);
        line(-1, b, -1, b + 0.3f);
        line(1, b, 1, b + 0.3f);
      }
      return true;
    case PAD_ACT_MENU:
      for (int i = -1; i <= 1; ++i)
        line(-0.8f, i * 0.5f, 0.8f, i * 0.5f);
      return true;
    case PAD_ACT_IDLE: {
      // the worker of the player's race, by the game's unit ids
      static const int kWorkers[] = {0x29, 0x07, 0x40};
      const int nRace = pen.p.pState != NULL && pen.p.pState->nRace >= 0 && pen.p.pState->nRace < 3 ? pen.p.pState->nRace : 1;
      pen.Wire(kWorkers[nRace], x - r * 1.2f, y - r * 1.2f, r * 2.4f, pen.C(kGreen, ink.a));
      return true;
    }
    case PAD_ACT_LOOK:
      corners(0.95f, 0.75f, 0.4f);
      soldier(0, -0.15f, 0.9f);
      return true;
    case PAD_ACT_BASE:
      line(-0.9f, 0, 0, -0.85f);
      line(0, -0.85f, 0.9f, 0);
      line(-0.62f, -0.2f, -0.62f, 0.8f);
      line(0.62f, -0.2f, 0.62f, 0.8f);
      line(-0.62f, 0.8f, 0.62f, 0.8f);
      return true;
    case PAD_ACT_ALERT:
      line(0, -0.85f, -0.95f, 0.8f);
      line(0, -0.85f, 0.95f, 0.8f);
      line(-0.95f, 0.8f, 0.95f, 0.8f);
      line(0, -0.25f, 0, 0.3f);
      line(0, 0.52f, 0, 0.6f);
      return true;
    case PAD_ACT_CLOSER:
    case PAD_ACT_FURTHER:
      UiRing(x - 0.8f * r, y - 0.8f * r, 1.6f * r, 1.6f * r, c, 0.8f * r, w);
      line(-0.4f, 0, 0.4f, 0);
      if (nAct == PAD_ACT_CLOSER)
        line(0, -0.4f, 0, 0.4f);
      return true;
    case PAD_ACT_CLEAR:
    case PAD_ACT_CANCEL:
      line(-0.6f, -0.6f, 0.6f, 0.6f);
      line(0.6f, -0.6f, -0.6f, 0.6f);
      return true;
    case PAD_ACT_QUEUE:
      for (int i = 0; i < 3; ++i) {
        UiRing(x + (-0.95f + i * 0.72f) * r, y - 0.23f * r, 0.46f * r, 0.46f * r, c, 0.23f * r, w);
        if (i < 2)
          line(-0.45f + i * 0.72f, 0, -0.27f + i * 0.72f, 0);
      }
      return true;
    case PAD_ACT_MOVE:
    case PAD_ACT_ORDER: return icon(228);
    case PAD_ACT_STOP: return icon(229);
    case PAD_ACT_PATROL: return icon(254);
    case PAD_ACT_STAND: return icon(255);
    case TOUCH_ACT_TOOL + TOUCH_TOOL_CHOOSE:
      line(-0.55f, -0.8f, -0.55f, 0.55f);
      line(-0.55f, -0.8f, 0.5f, 0.2f);
      line(-0.55f, 0.55f, -0.2f, 0.25f);
      line(-0.2f, 0.25f, 0.5f, 0.2f);
      line(-0.1f, 0.25f, 0.2f, 0.85f);
      return true;
    case TOUCH_ACT_TOOL + TOUCH_TOOL_MOVE:
      line(-0.8f, 0, 0.8f, 0);
      line(0.2f, -0.6f, 0.8f, 0);
      line(0.2f, 0.6f, 0.8f, 0);
      return true;
    case TOUCH_ACT_TOOL + TOUCH_TOOL_LOOK:
      for (int i = 0; i < 4; ++i) {
        const float a = i == 0 ? 1.0f : i == 1 ? -1.0f : 0.0f, b = i == 2 ? 1.0f : i == 3 ? -1.0f : 0.0f;
        line(a * 0.35f, b * 0.35f, a * 0.9f, b * 0.9f);
        line(a * 0.9f, b * 0.9f, a * 0.6f + b * 0.28f, b * 0.6f + a * 0.28f);
        line(a * 0.9f, b * 0.9f, a * 0.6f - b * 0.28f, b * 0.6f - a * 0.28f);
      }
      return true;
    default: return false;
  }
}

void Button(const Pen &pen, const PortTouchPart &e, int nPart, const PortTouchBox &r)
{
  const PortTouchPicture &p = pen.p;
  const bool bTool = e.nAct >= TOUCH_ACT_TOOL && e.nAct < TOUCH_ACT_TOOL + TOUCH_TOOLS;
  const bool bLit = nPart == p.nLit || (bTool && e.nAct - TOUCH_ACT_TOOL == p.nTool);
  const bool bDown = p.nDown == PortTouchTile(TOUCH_TILE_BUTTON, nPart);
  const bool bNeeds = e.nAct == PAD_ACT_ATTACK || e.nAct == PAD_ACT_ATTACKBOX || e.nAct == PAD_ACT_MOVE || e.nAct == PAD_ACT_PATROL ||
                      e.nAct == PAD_ACT_STOP || e.nAct == PAD_ACT_STAND || e.nAct == PAD_ACT_ORDER;
  if (p.bPlates)
    pen.Plain(r, bLit || bDown);
  else if (bLit || bDown)
    pen.Glow(r);
  if (e.nAct == PAD_ACT_NONE) {
    if (p.bAll)
      pen.Name(PortTouchButtonName(e.nAct), r.x + r.w / 2, r.y + r.h / 2, r.h * 0.18f, kDim, r.w * 0.9f);
    return;
  }
  const bool bAttack = e.nAct == PAD_ACT_ATTACK || e.nAct == PAD_ACT_ATTACKBOX || e.nAct == TOUCH_ACT_TOOL + TOUCH_TOOL_ATTACK;
  UiColor ink = bLit ? kLit : bAttack && !p.bPlates ? kRed : kWords;
  if (bNeeds && !p.bOwn)
    ink.a = 0.38f;
  const std::string name = PortTouchButtonName(e.nAct);
  if (e.nAct >= PAD_ACT_GROUP && e.nAct < PAD_ACT_SET + 10) {
    pen.Words(std::to_string(((e.nAct - PAD_ACT_GROUP) % 10 + 1) % 10), r.x + r.w / 2, r.y + r.h * 0.4f, r.h * 0.46f, ink);
    pen.Name(name, r.x + r.w / 2, r.y + r.h * 0.82f, r.h * 0.17f, ink, r.w * 0.92f);
  } else if (Mark(pen, e.nAct, r.x + r.w / 2, r.y + r.h * 0.4f, r.h * 0.21f, ink)) {
    pen.Words(name, r.x + r.w / 2, r.y + r.h * 0.82f, r.h * 0.18f, ink, 1, r.w * 0.9f);
  } else {
    pen.Name(name, r.x + r.w / 2, r.y + r.h / 2, r.h * 0.2f, ink, r.w * 0.88f);
  }
  const int nCount = p.pState == NULL ? 0 : e.nAct == PAD_ACT_ARMY ? p.pState->nArmy : e.nAct == PAD_ACT_IDLE ? p.pState->nIdleWorkers : 0;
  if (nCount > 0)
    pen.Words(std::to_string(nCount), r.x + r.w * 0.94f, r.y + r.h * 0.14f, r.h * 0.17f, kLit, 2);
}

void Order(const Pen &pen, const PortHudButton &c, int nPlace, const PortTouchBox &r)
{
  if (!c.bShown)
    return;
  if (pen.p.nDown == PortTouchTile(TOUCH_TILE_ORDER, nPlace))
    pen.Glow(r);
  const std::string name = PortHudCardName(c);
  const bool bPriced = PortHudPriced(c), bTwo = bPriced && pen.Parts(name, r.h * 0.165f, r.w * 0.94f);
  const float a = c.bEnabled ? 1.0f : 0.38f, s = r.h * (bTwo ? 0.42f : bPriced ? 0.5f : 0.6f);
  pen.Icon(c.nIcon, r.x + (r.w - s) / 2, r.y + r.h * (bPriced ? 0.02f : 0.06f), s, pen.C(UiColor{1, 1, 1, a}));
  UiColor ink = kWords;
  ink.a = c.bEnabled ? 1 : 0.5f;
  if (!bPriced) {
    pen.Name(name, r.x + r.w / 2, r.y + r.h * 0.83f, r.h * 0.175f, ink, r.w * 0.94f);
    return;
  }
  pen.Name(name, r.x + r.w / 2, r.y + r.h * (bTwo ? 0.57f : 0.6f), r.h * 0.165f, ink, r.w * 0.94f);
  // the price in a recess at its foot
  const float x = r.x + r.w * 0.03f, y = r.y + r.h * 0.72f, w = r.w * 0.94f, h = r.h * 0.26f;
  UiGradient(x, y, w, h, pen.C(UiRgb(0x03060A)), pen.C(UiRgb(0x0D1620)), false, -h * 0.28f);
  UiRing(x, y, w, h, pen.C(PortHudDress("cellLitLine", 0x6CC8FF), 0.55f), -h * 0.28f, (std::max)(1.0f, pen.p.screen.m * pen.p.ky * 0.08f));
  PortHudPrices(c, x + w / 2, y + h * 0.53f, h * 0.74f, w * 0.92f, pen.C(PortHudDress("lcd", 0xC4F0FF), ink.a),
                pen.C(c.bEnabled ? PortHudDress("short", 0xFF7A6A) : PortHudDress("lcd", 0xC4F0FF), ink.a));
}

void Group(const Pen &pen, int g, const PortTouchBox &r)
{
  const PortHudState &s = *pen.p.pState;
  const bool bDown = (pen.p.nDown >> 8) == TOUCH_TILE_GROUP && (pen.p.nDown & 255) == g;
  if (pen.p.bPlates)
    pen.Plain(r, s.abGroupChosen[g] || bDown);
  else if (s.abGroupChosen[g] || bDown)
    pen.Glow(r);
  const float z = r.h * 0.26f, m = z * 0.34f;
  if (s.anGroups[g] == 0) {
    pen.Words(std::to_string(g), r.x + r.w / 2, r.y + r.h / 2, z * 1.15f, pen.p.bPlates ? kScInkOff : kDim);
    return;
  }
  const float fTop = z * 0.35f, h = r.h - fTop - m * 0.6f, w = (std::min)(r.w - m * 1.2f, h);
  pen.Wire(s.aGroupKinds[g][0].nType, r.x + (r.w - w) / 2, r.y + fTop + (h - w) / 2, w, pen.C(kGreen));
  pen.Words(std::to_string(g), r.x + m, r.y + z * 0.72f, z, kLit, 0, 0, true);
  pen.Words(std::to_string(s.anGroups[g]), r.x + r.w - m, r.y + r.h - z * 0.62f, z * 1.05f, kWords, 2, 0, true);
}

void Turn(const Pen &pen, const PortTouchBox &r)
{
  const PortTouchPicture &p = pen.p;
  int nUsed = 0;
  for (int g = 0; g < 10; ++g)
    nUsed += p.pState->anGroups[g] > 0 && ((g + 9) % 10 >= 5) != p.bLate;
  if (p.bPlates)
    pen.Plain(r, p.nDown == PortTouchTile(TOUCH_TILE_TURN, 0));
  else if (p.nDown == PortTouchTile(TOUCH_TILE_TURN, 0))
    pen.Glow(r);
  const float f = (std::min)(r.h * 0.24f, r.w * 0.34f);
  const bool bBoth = nUsed > 0 && r.h > r.w * 0.9f;
  pen.Words(p.bLate ? "1\xE2\x80\x93" "5" : "6\xE2\x80\x93" "0", r.x + r.w / 2, r.y + r.h * (bBoth ? 0.36f : 0.5f), f, kWords, 1, r.w * 0.88f);
  // {0} how many of the groups not in view have units
  if (bBoth)
    pen.Words(PortTextF("{0} used", {std::to_string(nUsed)}), r.x + r.w / 2, r.y + r.h * 0.7f, f * 0.78f, kDim, 1, r.w * 0.9f);
}

void Kind(const Pen &pen, const PortHudKindLife &k, bool bLit, int nCell, const PortTouchBox &r)
{
  if (pen.p.nDown == PortTouchTile(TOUCH_TILE_KIND, nCell) || (bLit && pen.p.kinds.size() > 1))
    pen.Glow(r);
  const float s = (std::min)(r.w * 0.84f, r.h * 0.84f);
  pen.Wire(k.nType, r.x + (r.w - s) / 2, r.y + r.h * 0.04f, s, pen.C(k.fLife > 0.66f ? kGreen : k.fLife > 0.33f ? kAmber : kRed));
  pen.Words(std::to_string(k.nCount), r.x + r.w * 0.94f, r.y + r.h * 0.82f, r.h * 0.27f, kWords, 2, 0, true);
}

}  // namespace

int PortTouchGroupOf(const PortTouchPart &p, int nCell, bool bLate) { return (nCell + (PortTouchTurns(p) && bLate ? 5 : 0) + 1) % 10; }

void PortTouchPaint(const PortTouchPicture &p)
{
  const PortTouchLayout &l = *p.pLayout;
  const PortHudState &s = *p.pState;
  for (size_t i = 0; i < l.parts.size(); ++i) {
    const PortTouchPart &e = l.parts[i];
    if (e.bOff || (e.bChosen && s.nSelected == 0 && !p.bAll))
      continue;
    const Pen pen = {p, e.fOpacity};
    const PortTouchBox plate = pen.At(PortTouchPlate(l, e, p.screen));
    auto Cell = [&](int n) { return pen.At(PortTouchCell(l, e, p.screen, n)); };
    const float m = p.screen.m * p.ky;
    if (p.bPlates && p.bAll && e.nKind != TOUCH_PART_BUTTON && e.nKind != TOUCH_PART_PROMPT && !e.bBare)
      pen.Plain(plate, false);
    switch (e.nKind) {
      case TOUCH_PART_BUTTON: Button(pen, e, static_cast<int>(i), Cell(0)); break;
      case TOUCH_PART_CARD: {
        bool bAny = false;
        for (int n = 0; n < 9; ++n) {
          Order(pen, s.aCard[n], n, Cell(n));
          bAny = bAny || s.aCard[n].bShown;
        }
        if (!bAny && p.bAll)
          pen.Words(PortTouchPartName(e), plate.x + plate.w / 2, plate.y + plate.h / 2, m * 2.1f, kDim);
        break;
      }
      case TOUCH_PART_KINDS:
        if (s.nSelected == 0)
          pen.Words(PortText("Nothing selected"), plate.x + plate.w / 2, plate.y + plate.h / 2, m * 2, kDim, 1, plate.w * 0.9f);
        else if (s.nSelected > 1)
          for (int n = 0; n < PortTouchCells(e) && n < static_cast<int>(p.kinds.size()); ++n)
            Kind(pen, p.kinds[n], n == p.nKind, n, Cell(n));
        break;
      case TOUCH_PART_GROUPS:
        for (int n = 0; n < PortTouchCells(e); ++n)
          Group(pen, PortTouchGroupOf(e, n, p.bLate), Cell(n));
        if (PortTouchTurns(e))
          Turn(pen, pen.At(PortTouchTurn(l, e, p.screen)));
        break;
      case TOUCH_PART_PROMPT:
        UiFill(plate.x, plate.y, plate.w, plate.h, pen.C(UiColor{0.016f, 0.03f, 0.055f, 0.72f}), plate.h * 0.2f);
        pen.Words(p.prompt, plate.x + plate.w / 2, plate.y + plate.h / 2, plate.h * 0.6f, kWords, 1, plate.w * 0.95f);
        break;
      case TOUCH_PART_CLOCK: {
        char sz[16];
        SDL_snprintf(sz, sizeof sz, "%d:%02d", s.nSeconds / 60, s.nSeconds % 60);
        pen.Words(sz, plate.x + plate.w / 2, plate.y + plate.h / 2, e.s * m * 0.66f, kWords, 1, 0, e.bBare);
        break;
      }
      case TOUCH_PART_RESOURCES:
        // the HUD's own draws them in a game
        for (int n = 0; n < 3 && p.pfnArt != nullptr; ++n) {
          const PortTouchBox r = Cell(n);
          if (p.bPlates) {
            const std::string s1 = n == 0 ? std::to_string(s.nMinerals) : n == 1 ? std::to_string(s.nGas)
                                                                               : std::to_string(s.nSupplyUsed) + "/" + std::to_string(s.nSupplyMax);
            pen.Words(s1, r.x + r.h * 1.05f, r.y + r.h / 2, r.h * 0.56f, kWords, 0);
          }
          p.pfnArt(MENUS_ART_RESOURCE, n, r.x + r.h * 0.2f, r.y + r.h * 0.2f, r.h * 0.6f, pen.C(UiColor{1, 1, 1, 1}));
        }
        break;
      case TOUCH_PART_PORTRAIT:
      case TOUCH_PART_MAP:
        if (p.bAll)
          pen.Words(PortTouchPartName(e), plate.x + plate.w / 2, plate.y + plate.h / 2, m * 2.1f, kDim, 1, plate.w * 0.9f);
        break;
      default: break;
    }
  }
}

void PortTouchPaintWord(const PortTouchPicture &p, const PortTouchBox &b, const char *psz, bool bLit, bool bDown)
{
  const Pen pen = {p, 1};
  const PortTouchBox r = pen.At(b);
  if (p.bPlates)
    pen.Plain(r, bLit || bDown);
  else
    pen.Metal(r, bLit || bDown);
  pen.Words(psz, r.x + r.w / 2, r.y + r.h / 2, r.h * 0.26f, bLit ? kLit : kWords, 1, r.w * 0.9f);
}

void PortTouchPaintAsk(const PortTouchPicture &p, const PortTouchBox &b, bool bYes, bool bFits, bool bDown)
{
  const Pen pen = {p, 1};
  const PortTouchBox r = pen.At(b);
  if (p.bPlates)
    pen.Plain(r, bDown);
  else
    pen.Metal(r, bDown);
  const float x = r.x + r.w / 2, y = r.y + r.h * 0.4f, k = r.h * 0.2f;
  if (bYes) {
    const UiColor c = bFits ? PortHudDress("ok", 0x3FD07A) : kDim;
    const float w = (std::max)(1.5f, k * 0.24f);
    UiLine(x - 0.9f * k, y + 0.05f * k, x - 0.25f * k, y + 0.7f * k, c, w);
    UiLine(x - 0.25f * k, y + 0.7f * k, x + 0.9f * k, y - 0.7f * k, c, w);
  } else {
    Mark(pen, PAD_ACT_CANCEL, x, y, k * 1.2f, PortHudDress("alert", 0xFF3A2A));
  }
  pen.Words(PortText(bYes ? "Yes" : "Cancel"), x, r.y + r.h * 0.8f, 2.3f * p.screen.m * p.ky, bYes && !bFits ? kDim : kWords, 1, r.w * 0.9f);
}

void PortTouchPaintNeeds(const PortTouchBox &b, float fWidth, float fHeight, float m, const std::string &title, const std::vector<std::string> &lines)
{
  const float fTitle = 2.9f * m, fLine = 2.4f * m;
  float w = UiTextWidth(UI_FACE_PETCH_SEMI, fTitle, 0, title.c_str());
  for (const std::string &s : lines)
    w = (std::max)(w, UiTextWidth(UI_FACE_PETCH_SEMI, fLine, 0, s.c_str()));
  w += 5 * m;
  const float h = (6 + 3.4f * lines.size()) * m, e = 0.45f * m;
  float x = b.x + b.w / 2 - w / 2, y = b.y - h - 1.6f * m;
  if (y < m) {
    y = (std::max)(m, (std::min)(b.y + b.h / 2 - h / 2, fHeight - h - m));
    x = b.x > fWidth / 2 ? b.x - w - 1.6f * m : b.x + b.w + 1.6f * m;
  }
  x = (std::max)(m, (std::min)(x, fWidth - w - m));
  UiFill(x - e, y - e, w + 2 * e, h + 2 * e, UiRgb(0x03060A, 0.95f), -1.6f * m);
  UiFill(x, y, w, h, UiRgb(0x080E17, 0.97f), -1.4f * m);
  UiRing(x, y, w, h, PortHudDress("lamp", 0x8FE3FF), -1.4f * m, (std::max)(1.0f, 0.25f * m));
  UiText(x + 2.5f * m, y + 3.4f * m + fTitle * 0.35f, UI_FACE_PETCH_SEMI, fTitle, 0, kWords, title.c_str());
  for (size_t i = 0; i < lines.size(); ++i)
    UiText(x + 2.5f * m, y + (7 + 3.4f * i) * m + fLine * 0.35f, UI_FACE_PETCH_SEMI, fLine, 0, i == 0 && lines.size() > 1 ? kDim : kWords, lines[i].c_str());
}

// ---------------------------------------------------------------------------
// The box over a finger, in millimetres: its picture, the metal round it and its foot.

namespace {
const float LENS_W = 30, LENS_H = 21, LENS_EDGE = 0.9f, LENS_FOOT = 4.6f, LENS_OFF = 9;
}

PortTouchLens PortTouchLensAt(const PortTouchScreen &s, float fFingerX, float fFingerY)
{
  const float m = s.m, w = (LENS_W + 2 * LENS_EDGE) * m, h = (LENS_H + 2 * LENS_EDGE + LENS_FOOT) * m;
  PortTouchLens l;
  float x = fFingerX - w / 2, y = (std::max)(m, fFingerY - LENS_OFF * m - h);
  if (y + h > fFingerY - 6 * m) {
    l.nSide = fFingerX > s.w / 2 ? -1 : 1;
    x = l.nSide < 0 ? fFingerX - LENS_OFF * m - w : fFingerX + LENS_OFF * m;
    y = fFingerY - h / 2;
  }
  x = (std::max)(s.l + m, (std::min)(x, s.w - w - s.r - m));
  y = (std::max)(m, (std::min)(y, s.h - h - m));
  l.at = PortTouchBox{x, y, w, h};
  l.picture = PortTouchBox{x + LENS_EDGE * m, y + LENS_EDGE * m, LENS_W * m, LENS_H * m};
  return l;
}

void PortTouchPaintLens(const PortTouchPicture &p, const PortTouchLens &l, float fFingerX, float fFingerY, const char *psz, bool bFits)
{
  const Pen pen = {p, 1};
  const PortTouchBox r = pen.At(l.at), q = pen.At(l.picture);
  const float m = p.screen.m * p.ky, e = LENS_EDGE * m, x = p.x + fFingerX * p.kx, y = p.y + fFingerY * p.ky;
  const UiColor c = bFits ? PortHudDress("ok", 0x3FD07A) : PortHudDress("short", 0xFF7A6A), lamp = PortHudDress("lamp", 0x8FE3FF);
  // to the finger, from the side of the box it is on
  if (l.nSide != 0) {
    const float x0 = l.nSide < 0 ? r.x + r.w : r.x;
    UiLine(x0, (std::max)(r.y + m, (std::min)(y, r.y + r.h - m)), x + l.nSide * 4.6f * m, y, lamp, 0.3f * m);
  } else {
    UiLine((std::max)(r.x + 2 * m, (std::min)(x, r.x + r.w - 2 * m)), r.y + r.h, x, y - 5.4f * m, lamp, 0.3f * m);
  }
  // the metal, in four pieces round the picture, which is under them
  const UiColor face = UiRgb(0x30363E), deep = UiRgb(0x15181C);
  const float fFoot = q.y + q.h;
  UiGradient(r.x, r.y, r.w, e, face, deep, false);
  UiGradient(r.x, q.y, e, q.h, face, deep, true);
  UiGradient(q.x + q.w, q.y, r.x + r.w - q.x - q.w, q.h, deep, face, true);
  UiGradient(r.x, fFoot, r.w, r.y + r.h - fFoot, face, deep, false);
  UiRing(r.x - 1, r.y - 1, r.w + 2, r.h + 2, UiRgb(0x030405), 0, (std::max)(1.0f, 0.1f * m));
  UiRing(r.x, r.y, r.w, r.h, pen.C(PortHudDress("rim", 0xC4D6E6), 0.45f), 0, (std::max)(1.0f, 0.1f * m));
  // brackets at the picture's corners, as on the HUD's screens
  const UiColor bracket = PortHudDress("bracket", 0x9FE6FF);
  const float a = 2.6f * m, w = (std::max)(1.0f, 0.2f * m), o = 0.35f * m;
  for (int i = 0; i < 4; ++i) {
    const float cx = i & 1 ? q.x + q.w + o : q.x - o, cy = i & 2 ? q.y + q.h + o : q.y - o, dx = i & 1 ? -a : a, dy = i & 2 ? -a : a;
    UiLine(cx, cy, cx + dx, cy, bracket, w);
    UiLine(cx, cy, cx, cy + dy, bracket, w);
  }
  UiRing(q.x, q.y, q.w, q.h, c, 0, (std::max)(1.5f, 0.35f * m));
  // the foot, and what it says
  const PortTouchBox f = {q.x, fFoot + 0.9f * m, q.w, r.y + r.h - fFoot - 1.5f * m};
  UiGradient(f.x, f.y, f.w, f.h, UiRgb(0x0F151C), UiRgb(0x0A0F14), false, -0.7f * m);
  UiRing(f.x, f.y, f.w, f.h, UiRgb(0x2B3A48), -0.7f * m, (std::max)(1.0f, 0.08f * m));
  pen.Words(psz, f.x + f.w / 2, f.y + f.h / 2, 2.4f * m, c, 1, f.w * 0.94f);
}
