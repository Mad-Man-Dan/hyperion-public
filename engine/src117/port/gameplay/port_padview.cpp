// port_padview.cpp -- what a controller shows over a game (port_pad.h): the wheel of orders, the
// light on the command card, the ring a sweep paints with, the list of what every button does and
// a line said for a moment. Drawn in the window's own resolution, in the menus' colours.
#include <windows.h>
#include <math.h>
#include <algorithm>
#include <string>
#include <vector>
#include <SDL3/SDL.h>
#include "port_pad.h"
#include "port_touch.h"
#include "../front/port_frontkit.h"
#include "../hud/port_hudpad.h"
#include "../render/port_overlay.h"
#include "../render/port_present.h"
#include "../render/port_view.h"
#include "../../gen/globals117.h"
#include "../platform/port_globals117.h"

using namespace FrontKit;

namespace {

UiColor Faint(UiColor c, float a) { return UiColor{c.r, c.g, c.b, a}; }

// A disc, as a box with round corners; and its rim.
void Disc(float x, float y, float r, UiColor c) { UiFill(x - r, y - r, 2 * r, 2 * r, c, r); }
void Rim(float x, float y, float r, UiColor c, float w) { UiRing(x - r, y - r, 2 * r, 2 * r, c, r, w); }

void Centred(float x, float fBase, UiFace face, float fSize, UiColor c, const std::string &s)
{
  UiText(x - UiTextWidth(face, fSize, 0, s.c_str()) / 2, fBase, face, fSize, 0, c, s.c_str());
}

// Words over the game, on their own dark strip.
void Strip(float x, float y, float fSize, UiColor c, const std::string &s)
{
  const float w = UiTextWidth(UI_FACE_BOLD, fSize, 0, s.c_str()) + fSize * 1.4f, h = fSize * 1.8f;
  UiFill(x - w / 2, y - h / 2, w, h, Faint(kScFillSolid, 0.92f), h * 0.22f);
  UiRing(x - w / 2, y - h / 2, w, h, kScDdRim, h * 0.22f, fSize * 0.07f);
  Centred(x, y + fSize * 0.36f, UI_FACE_BOLD, fSize, c, s);
}

// A button's picture, or its name where it has none.
void Button(int nButton, float x, float y, float h)
{
  if ((nButton > PAD_NORTH && nButton < PAD_LB) || nButton == PAD_L3 || nButton == PAD_R3) {
    Strip(x, y, h * 0.5f, kScInkHi, PortPadButtonName(PortPadNow(), nButton));
    return;
  }
  const int n = PortPadLetter(nButton);
  PadIconDraw(n, x - h * PadIconWidth(n) / 2, y - h / 2, h, false, 1.0f);
}

void DrawRing(const PortPadView &v, float fW, float fH)
{
  int anPlace[9];
  PortHudButton aCard[9];
  const int nRound = PortPadRing(anPlace, aCard);
  const float R = fH * PORT_PAD_RING, r = fH * 0.046f, e = fH * PORT_PAD_RING_ROOM;
  const float cx = SDL_clamp(v.fRingX, e, (std::max)(e, fW - e)), cy = SDL_clamp(v.fRingY, e, (std::max)(e, fH - e));
  const float fLine = (std::max)(1.0f, fH / 720);
  // where the order goes
  Rim(v.fRingX, v.fRingY, fH * 0.012f, kGold, fLine * 1.5f);
  Disc(cx, cy, R + r * 1.35f, Faint(kScBlack, 0.42f));
  for (int i = 0; i < nRound; ++i) {
    const float a = i * 2 * 3.14159265f / nRound, x = cx + sinf(a) * R, y = cy - cosf(a) * R;
    const int n = anPlace[i];
    if (n < 0) {
      Rim(x, y, r * 0.42f, Faint(kScWellRim, 0.5f), fLine);
      continue;
    }
    const PortHudButton &b = aCard[n];
    const bool bPick = n == v.nPick;
    const float q = bPick ? r * 1.18f : r;
    Disc(x, y, q, Faint(bPick ? kScMenuSel : kScFillSolid, 0.96f));
    Rim(x, y, q, bPick ? kGold : b.bEnabled ? kScDdRim : kScWellRim, fLine * (bPick ? 2.5f : 1.5f));
    const float fSide = q * 1.25f, fLit = b.bEnabled ? 1.0f : 0.38f;
    if (!PortHudIcon(b.nIcon, x - fSide / 2, y - fSide / 2, fSide, UiColor{1, 1, 1, fLit}))
      Centred(x, y + q * 0.25f, UI_FACE_BOLD, q * 0.7f, b.bEnabled ? kScInkHi : kScInkOff, PortHudPlain(b.szText).substr(0, 2));
  }
  // the button that gives the order picked, on its outer edge
  for (int i = 0; i < nRound; ++i)
    if (v.nGive >= 0 && v.nPick >= 0 && anPlace[i] == v.nPick && aCard[v.nPick].bEnabled) {
      const float a = i * 2 * 3.14159265f / nRound, d = R + r * 1.12f;
      Button(v.nGive, cx + sinf(a) * d, cy - cosf(a) * d, fH * 0.036f);
    }
  const float fSay = cy + R + r * 1.35f + fH * 0.024f;
  if (v.nPick >= 0 && aCard[v.nPick].bShown) {
    const PortHudButton &b = aCard[v.nPick];
    Strip(cx, fSay, fH * 0.021f, b.bEnabled ? kScInkHi : kScInkOff,
          b.cHotkey == 0x1B ? std::string(PortText("Cancel")) : PortHudPlain(b.szText));
  } else {
    Strip(cx, fSay, fH * 0.017f, kScInkMenu, PortText(v.bTouch ? "Slide to an order" : "Push a stick to an order"));
  }
}

void DrawLight(int nPlace, float fX, float fY, float fKx, float fKy)
{
  float q[4];
  if (!PortHudCardRect(nPlace, q))
    return;
  const float x = fX + q[0] * fKx, y = fY + q[1] * fKy, w = (q[2] - q[0]) * fKx, h = (q[3] - q[1]) * fKy;
  const float fLine = (std::max)(2.0f, h * 0.06f);
  UiRing(x - fLine, y - fLine, w + 2 * fLine, h + 2 * fLine, kGold, h * 0.1f, fLine);
}

// Every button and what it does, the ones held for others last, in two columns.
void DrawHelp(float fW, float fH)
{
  const PortPadScheme &s = PortPadWorn();
  std::vector<std::pair<std::string, std::string>> rows;
  static const char *const kUses[] = {NULL, PT_("Move the pointer"), PT_("Move the map under a fixed aim"), PT_("Move the map")};
  for (int i = 0; i < PAD_STICKS; ++i)
    if (s.anStick[i] != PAD_STICK_NONE)
      rows.push_back({i == PAD_LS ? PortText("Left stick") : PortText("Right stick"), PortText(kUses[s.anStick[i]])});
  for (int nWith = -1; nWith < PAD_BUTTONS; ++nWith)
    for (int i = 0; i < PAD_BUTTONS; ++i)
      for (int nHow = 0; nHow < PAD_HOWS; ++nHow) {
        const int n = PortPadRuleOf(s, i, nHow, nWith);
        if (n < 0)
          continue;
        std::string name = PortPadButtonName(s, i);
        if (nHow == PAD_HOLD)
          name = PortTextF("{0}, held", {name});  // {0} a controller's button
        else if (nHow == PAD_TWICE)
          name = PortTextF("{0}, twice", {name});  // {0} a controller's button
        if (nWith >= 0)
          name = PortPadButtonName(s, nWith) + " + " + name;
        rows.push_back({name, PortPadActName(s.rules[n].nAct)});
      }
  const float f = (std::min)(fH / 1080, fW / 1500), fSize = 19 * f, fRow = 33 * f;
  const int nEach = static_cast<int>((rows.size() + 1) / 2);
  const float w = 1160 * f, h = nEach * fRow + 150 * f, x = (fW - w) / 2, y = (fH - h) / 2;
  UiFill(0, 0, fW, fH, Faint(kScBlack, 0.45f));
  UiFill(x, y, w, h, Faint(kScFillSolid, 0.97f), 8 * f);
  UiRing(x, y, w, h, kScRim, 8 * f, 2 * f);
  Centred(fW / 2, y + 48 * f, UI_FACE_WIDE, 26 * f, kScInkHead, PortText("What the buttons do"));
  const float fCol = w / 2;
  for (size_t i = 0; i < rows.size(); ++i) {
    const float cx = x + (static_cast<int>(i) < nEach ? 0 : fCol), by = y + 100 * f + (i % nEach) * fRow;
    const float bw = 205 * f;
    float fName = fSize;
    const float fHas = UiTextWidth(UI_FACE_BOLD, fName, 0, rows[i].first.c_str());
    if (fHas > bw)
      fName *= bw / fHas;
    UiText(cx + 34 * f + bw - (std::min)(fHas, bw), by, UI_FACE_BOLD, fName, 0, kGold, rows[i].first.c_str());
    float fDoes = fSize;
    const float fLong = UiTextWidth(UI_FACE_TEXT, fDoes, 0, rows[i].second.c_str()), fRoom = fCol - bw - 72 * f;
    if (fLong > fRoom)
      fDoes *= fRoom / fLong;
    UiText(cx + 34 * f + bw + 18 * f, by, UI_FACE_TEXT, fDoes, 0, kScInkHi, rows[i].second.c_str());
  }
  Centred(fW / 2, y + h - 24 * f, UI_FACE_TEXT, 16 * f, kScInkMenu, PortText("Any button closes this. Change them under Settings, Controls."));
}

bool Shown(void) { return (PortPadConnected() || PortTouchOn()) && gwGameMode == 3; }

bool Draw(int nWidth, int nHeight, float fX, float fY, float fW, float fH)
{
  if (!Shown())
    return false;
  PortPadLightKeep();
  PortPadView v = PortPadShown();
  const bool bSay = SDL_GetTicks() < v.nSayUntil;
  if (!v.bRing && !v.bHelp && !v.bSweep && v.nLight < 0 && !bSay)
    return false;
  // the pointer's pixels are the window's, the list's the target's
  int nClientW = 0, nClientH = 0;
  PortPresentClientSize(&nClientW, &nClientH);
  const float kx = nClientW > 0 ? static_cast<float>(nWidth) / nClientW : 1, ky = nClientH > 0 ? static_cast<float>(nHeight) / nClientH : 1;
  v.fRingX *= kx, v.fX *= kx;
  v.fRingY *= ky, v.fY *= ky;
  const float w = static_cast<float>(nWidth), h = static_cast<float>(nHeight);
  if (v.nLight >= 0)
    DrawLight(v.nLight, fX, fY, fW / g_portView.nWidth, fH / g_portView.nHeight);
  if (v.bSweep) {
    Disc(v.fX, v.fY, h * PORT_PAD_SWEEP, Faint(kOk, 0.12f));
    Rim(v.fX, v.fY, h * PORT_PAD_SWEEP, kOk, (std::max)(1.0f, h / 540));
  }
  if (v.bRing)
    DrawRing(v, w, h);
  if (bSay)
    Strip(w / 2, h * 0.66f, h * 0.021f, kScInkHi, v.say);
  if (v.bHelp)
    DrawHelp(w, h);
  return true;
}

const PortOverlayLayer kPadLayer = {"pad", PORT_OVERLAY_PAD, 0, Shown, NULL, Draw, NULL, NULL, NULL, NULL, NULL};
PORT_OVERLAY_LAYER(kPadLayer);

}  // namespace
