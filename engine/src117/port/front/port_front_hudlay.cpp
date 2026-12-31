// port_front_hudlay.cpp -- Settings' HUD layout for play by touch (gameplay/port_touchlay.h): a picture
// of the screen with the parts on it, moved and sized with a finger, and the rows for the one chosen
// or for all of them. Edit full screen gives the picture the whole screen. A folding device has two
// layouts, one for each of its screens. As on every tab, nothing applies until Accept.
#include <windows.h>
#include <math.h>
#include <stdio.h>
#include <algorithm>
#include <functional>
#include <memory>
#include <string>
#include <vector>
#include <SDL3/SDL.h>
#include "port_frontkit.h"
#include "port_front_internal.h"
#include "port_frontdevice.h"
#include "port_front_mutators.h"  // MenusArt
#include "port_ui.h"
#include "../gameplay/port_pad.h"
#include "../gameplay/port_touch.h"
#include "../gameplay/port_touchdraw.h"
#include "../gameplay/port_touchset.h"
#include "../hud/port_hud.h"
#include "../hud/port_hudbind.h"
#include "../hud/port_hudfile.h"
#include "../hud/port_hudplay.h"
#include "../hud/port_hudstate.h"
#include "../platform/port_json.h"
#include "../render/port_present.h"  // PortPresentGpu

using namespace FrontKit;

namespace Front {

namespace {

struct Both {
  PortTouchLayout a[2];  // for a wide screen and one near square
  bool operator==(const Both &o) const { return a[0] == o.a[0] && a[1] == o.a[1]; }
};
Both g_lay, g_was;
std::vector<Both> g_back, g_fwd;
std::string g_step;  // the edit a slider or a drag goes on with
int g_nShape;        // the layout edited
int g_nSel = -1;     // the part chosen
int g_nSide;         // where both do not fit: the list of parts, or the rows for all
bool g_bTools, g_bWide;
float g_fRowScroll, g_fRowMax, g_fPartScroll, g_fPartMax;

// the part a finger has, or its corner, and where it took it
int g_nGrab = -1, g_nCorner = -1;
bool g_bMoved;
float g_fGrabX, g_fGrabY, g_fPressX, g_fPressY, g_fGrabS;
PortTouchBox g_grabBox;
std::string g_sliding;

PortTouchScreen Screen(int nShape)
{
  const PortTouchScreen now = PortTouchScreenNow();
  return now.w > 0 && now.Square() == (nShape == 1) ? now : PortTouchScreenOf(nShape == 1);
}
PortTouchLayout &Lay(void) { return g_lay.a[g_nShape]; }

void Edit(const char *pszStep = "", bool bOwn = true)
{
  if (pszStep[0] == 0 || g_step != pszStep) {
    g_back.push_back(g_lay);
    if (g_back.size() > 100)
      g_back.erase(g_back.begin());
    g_fwd.clear();
    g_step = pszStep;
  }
  Lay().bOwn = bOwn;
}

void Undo(std::vector<Both> *pFrom, std::vector<Both> *pTo)
{
  if (pFrom->empty())
    return;
  pTo->push_back(g_lay);
  g_lay = pFrom->back();
  pFrom->pop_back();
  if (g_nSel >= static_cast<int>(Lay().parts.size()))
    g_nSel = -1;
}

const char *ReadyName(int n)
{
  static const char *const kNames[TOUCH_READYS] = {PT_("Standard"), PT_("Pods"), PT_("Few parts")};
  return PortText(kNames[n]);
}

// A part put where there is room, when it is on others.
void IntoRoom(int nPart)
{
  const PortTouchScreen s = Screen(g_nShape);
  if (PortTouchCovers(Lay(), nPart, s).empty())
    return;
  PortTouchPart &e = Lay().parts[nPart];
  const PortTouchBox b = PortTouchPlate(Lay(), e, s);
  PortTouchBox to;
  e.bOff = true;
  if (PortTouchRoom(Lay(), s, b.w, b.h, b.x + b.w / 2, b.y + b.h / 2, &to))
    PortTouchStand(&e, s, to.x + to.w / 2, to.y + to.h / 2);
  e.bOff = false;
}

void OnOff(int nPart)
{
  Edit();
  PortTouchPart &e = Lay().parts[nPart];
  e.bOff = !e.bOff;
  if (e.bOff) {
    // a button of the player's own is gone with it
    if (e.nKind == TOUCH_PART_BUTTON && e.nAct == PAD_ACT_NONE)
      Lay().parts.erase(Lay().parts.begin() + nPart);
    g_nSel = -1;
  } else {
    IntoRoom(nPart);
    g_nSel = nPart;
  }
}

void AddButton(void)
{
  Edit();
  PortTouchPart e;
  e.nKind = TOUCH_PART_BUTTON;
  e.nAct = PAD_ACT_NONE;
  for (const PortTouchPart &o : Lay().parts)
    if (o.nKind == TOUCH_PART_BUTTON && o.nAct != PAD_ACT_MENU)
      e.s = o.s;
  e.s = (std::max)(e.s, kPortTouchKinds[TOUCH_PART_BUTTON].fLeast);
  const PortTouchScreen s = Screen(g_nShape);
  PortTouchStand(&e, s, s.w * 0.2f, s.h * 0.6f);
  Lay().parts.push_back(e);
  g_nSel = static_cast<int>(Lay().parts.size()) - 1;
  IntoRoom(g_nSel);
  g_fRowScroll = 0.0f;
}

// ---------------------------------------------------------------------------
// The picture.

struct Shown {
  std::string key;
  std::unique_ptr<HudDesign> pDesign;
  std::unique_ptr<HudPlayer> pPlayer;
  unsigned nRead = 0;
  int w = 0, h = 0;
};
Shown g_shown;
PortHudState g_state;
HudEnv g_env;
std::vector<bool> g_hidden;

void Example(void)
{
  PortHudState &s = g_state;
  s = PortHudState();
  s.bInGame = true;
  s.nSeconds = 420;
  s.nRace = 1;
  s.nColour = 0xF40404;
  s.nMinerals = 1572;
  s.nGas = 400;
  s.nSupplyUsed = s.anSupplyUsed[1] = 38;
  s.nSupplyMax = s.anSupplyMax[1] = 74;
  s.nIdleWorkers = 2;
  s.nArmy = 27;
  s.nSelected = 27;
  s.nGroupLast = -1;
  // siege tanks, marines, wraiths, goliaths and a command center, by the game's unit ids
  static const int kGroups[5][2] = {{5, 27}, {0, 12}, {8, 6}, {3, 8}, {106, 1}};
  for (int i = 0; i < 5; ++i) {
    s.anGroups[i + 1] = kGroups[i][1];
    s.aGroupKinds[i + 1][0].nType = kGroups[i][0];
    s.aGroupKinds[i + 1][0].nCount = kGroups[i][1];
  }
  s.abGroupChosen[1] = true;
  static const struct {
    int nAt, nIcon;
    const char *psz;
  } kOrders[] = {{0, 228, PT_("Move")}, {1, 229, PT_("Stop")}, {2, 230, PT_("Attack")}, {3, 254, PT_("Patrol")}, {4, 255, PT_("Hold")}};
  for (const auto &o : kOrders) {
    PortHudButton &b = s.aCard[o.nAt];
    b.bShown = b.bEnabled = true;
    b.nIcon = o.nIcon;
    SDL_strlcpy(b.szText, PortText(o.psz), sizeof b.szText);
  }
  g_env.Fill(s);
}

bool Read(void)
{
  Shown &v = g_shown;
  const PortTouchScreen s = Screen(g_nShape);
  const std::string material = HudTabValue("material", "gunmetal"), light = HudTabValue("mech.light", "");
  const std::string text = PortTouchHudText(Lay(), s), key = material + "|" + light + "|" + text;
  if (key == v.key)
    return v.pPlayer != NULL;
  v.key = key;
  v.pPlayer.reset();
  v.pDesign.reset(new HudDesign);
  ++v.nRead;
  v.w = v.h = 0;
  const std::string path = PortTouchHudWrite("touch-edit.json", text);
  std::string layout, style;
  std::vector<std::string> errors, warnings;
  if (path.empty() || !PortHudDesignFiles("mech", "", "", material, &layout, &style) ||
      !PortHudRead(path, style, light, nullptr, v.pDesign.get(), &errors, &warnings))
    return false;
  v.pPlayer.reset(new HudPlayer);
  v.pPlayer->Load(v.pDesign.get());
  return true;
}

void DrawPicture(float x, float y, float w, float h, void *)
{
  const PortTouchScreen s = Screen(g_nShape);
  const PortTouchLayout &l = Lay();
  UiFill(x, y, w, h, UiColor{0.03f, 0.04f, 0.06f, 1.0f});
  // over a game the console's drawing is the game's, so the plates are plain here
  const bool bPlates = SettingsInGame() || !PortPresentGpu() || !Read();
  if (!bPlates) {
    Shown &v = g_shown;
    const int nW = SDL_max(1, static_cast<int>(lroundf(w))), nH = SDL_max(1, static_cast<int>(lroundf(h)));
    if (nW != v.w || nH != v.h) {
      v.pPlayer->Layout(nW, nH);
      v.w = nW;
      v.h = nH;
    }
    v.pPlayer->Advance(0.0);
    g_hidden.assign(HUD_SLOTS, false);
    PortHudPreview p;
    p.x = x;
    p.y = y;
    p.w = w;
    p.h = h;
    p.pPlayer = v.pPlayer.get();
    p.pEnv = &g_env;
    p.pState = &g_state;
    p.nKey = 0x100000u + v.nRead;
    HudTabMap(&p, s.w / s.h);
    p.pHidden = &g_hidden;
    UiPrims(&p.nAtPrim);
    PortHudPreviewSet(p);
  }
  PortTouchPicture p;
  p.pLayout = &l;
  p.screen = s;
  p.x = x;
  p.y = y;
  p.kx = p.ky = w / s.w;
  p.pState = &g_state;
  p.kinds = {{5, 3, 1.0f}, {2, 2, 0.5f}, {0, 18, 1.0f}, {34, 4, 1.0f}};
  p.bPlates = bPlates;
  p.nLit = -1;
  p.nTool = g_bTools ? static_cast<int>(TOUCH_TOOL_CHOOSE) : -1;
  p.bAll = true;
  p.pfnArt = MenusArt;
  p.prompt = PortTextF("Tap: {0}    Drag: {1}", {PortTouchActName(PAD_ACT_ORDER), PortTouchActName(TOUCH_ACT_PAN)});
  PortTouchPaint(p);
  const float k = w / s.w, t = SDL_max(1.0f, Sc(1.5f));
  for (size_t i = 0; i < l.parts.size(); ++i) {
    const PortTouchPart &e = l.parts[i];
    if (e.bOff)
      continue;
    const PortTouchBox b = PortTouchPlate(l, e, s);
    const float bx = x + b.x * k, by = y + b.y * k, bw = b.w * k, bh = b.h * k;
    const bool bOn = static_cast<int>(i) == g_nSel, bOver = !PortTouchCovers(l, static_cast<int>(i), s).empty();
    UiColor c = bOver ? UiColor{1.0f, 0.35f, 0.25f, 1.0f} : bOn ? kGold : UiColor{0.75f, 0.85f, 0.95f, 0.55f};
    if (bOn || bOver) {
      UiRing(bx - t, by - t, bw + 2 * t, bh + 2 * t, c, 0.0f, t * 1.5f);
    } else {
      const float d = Sc(7);
      for (float a = 0; a < bw; a += d * 2)
        for (int j = 0; j < 2; ++j)
          UiFill(bx + a, by + j * bh - t / 2, SDL_min(d, bw - a), t, c);
      for (float a = 0; a < bh; a += d * 2)
        for (int j = 0; j < 2; ++j)
          UiFill(bx + j * bw - t / 2, by + a, t, SDL_min(d, bh - a), c);
    }
    if (bOn)
      for (int j = 0; j < 4; ++j) {
        const float q = Sc(18), cx = bx + (j & 1 ? bw : 0) - q / 2, cy = by + (j & 2 ? bh : 0) - q / 2;
        UiFill(cx, cy, q, q, kGold, Sc(3));
        UiRing(cx, cy, q, q, UiColor{0, 0, 0, 0.8f}, Sc(3), t);
      }
  }
  if (!g_bWide)
    UiRing(x, y, w, h, kScWellRim, 0.0f, Sc(1.5f));
}

// To the nearest of the places a part's edge would line up with, within a millimetre or so.
float Snapped(float f, const std::vector<float> &at, float fNear)
{
  float fBest = f, d = fNear;
  for (float a : at)
    if (fabsf(a - f) < d) {
      d = fabsf(a - f);
      fBest = a;
    }
  return fBest;
}

void MoveTo(int nPart, float fX, float fY)  // its corner
{
  const PortTouchScreen s = Screen(g_nShape);
  PortTouchLayout &l = Lay();
  const PortTouchBox b = PortTouchPlate(l, l.parts[nPart], s);
  const float m = s.m, g = 0.8f * m, e = 1.2f * m;
  std::vector<float> ax = {s.l + e, s.w - s.r - e - b.w, (s.w - b.w) / 2}, ay = {e, s.h - e - b.h, (s.h - b.h) / 2};
  for (size_t i = 0; i < l.parts.size(); ++i)
    if (static_cast<int>(i) != nPart && !l.parts[i].bOff) {
      const PortTouchBox o = PortTouchPlate(l, l.parts[i], s);
      ax.insert(ax.end(), {o.x, o.x + o.w - b.w, o.x + o.w + g, o.x - g - b.w});
      ay.insert(ay.end(), {o.y, o.y + o.h - b.h, o.y + o.h + g, o.y - g - b.h});
    }
  fX = SDL_clamp(Snapped(fX, ax, 1.1f * m), s.l, (std::max)(s.l, s.w - s.r - b.w));
  fY = SDL_clamp(Snapped(fY, ay, 1.1f * m), 0.0f, (std::max)(0.0f, s.h - b.h));
  PortTouchStand(&l.parts[nPart], s, fX + b.w / 2, fY + b.h / 2);
}

void SizeTo(int nPart, float fX, float fY)  // the corner held
{
  const PortTouchScreen s = Screen(g_nShape);
  PortTouchPart &e = Lay().parts[nPart];
  const PortTouchKind &k = kPortTouchKinds[e.nKind];
  const bool bRight = (g_nCorner & 1) != 0, bLow = (g_nCorner & 2) != 0;
  const float ox = bRight ? g_grabBox.x : g_grabBox.x + g_grabBox.w, oy = bLow ? g_grabBox.y : g_grabBox.y + g_grabBox.h;
  const float f = (std::max)((bRight ? fX - ox : ox - fX) / g_grabBox.w, (bLow ? fY - oy : oy - fY) / g_grabBox.h);
  e.s = SDL_clamp(roundf(g_fGrabS * f * 10) / 10, k.fLeast, k.fMost);
  const PortTouchBox b = PortTouchPlate(Lay(), e, s);
  PortTouchStand(&e, s, ox + (bRight ? 0.5f : -0.5f) * b.w, oy + (bLow ? 0.5f : -0.5f) * b.h);
}

void PictureStep(Clay_ElementId id)
{
  const Clay_ElementData d = Clay_GetElementData(id);
  if (!g_bDown && !g_bReleased) {
    g_nGrab = g_nCorner = -1;
    g_step.clear();
  }
  if (!d.found || d.boundingBox.width < 1.0f || PadParked())
    return;
  const PortTouchScreen s = Screen(g_nShape);
  const PortTouchLayout &l = Lay();
  const float k = d.boundingBox.width / s.w, x = (g_mouseX - d.boundingBox.x) / k, y = (g_mouseY - d.boundingBox.y) / k;
  if (g_bPressed && Over(id)) {
    g_nGrab = g_nCorner = -1;
    g_bMoved = false;
    const float q = Sc(26) / k;
    if (g_nSel >= 0 && !l.parts[g_nSel].bOff) {
      const PortTouchBox b = PortTouchPlate(l, l.parts[g_nSel], s);
      for (int j = 0; j < 4; ++j)
        if (fabsf(x - (b.x + (j & 1 ? b.w : 0))) < q && fabsf(y - (b.y + (j & 2 ? b.h : 0))) < q)
          g_nCorner = j;
    }
    if (g_nCorner >= 0) {
      g_nGrab = g_nSel;
    } else {
      float fLeast = 1e18f;
      for (size_t i = 0; i < l.parts.size(); ++i) {
        const PortTouchBox b = PortTouchPlate(l, l.parts[i], s);
        if (!l.parts[i].bOff && b.Has(x, y) && b.w * b.h < fLeast) {
          fLeast = b.w * b.h;
          g_nGrab = static_cast<int>(i);
        }
      }
      if (g_nSel != g_nGrab)
        g_fRowScroll = 0.0f;
      g_nSel = g_nGrab;
    }
    if (g_nGrab >= 0) {
      g_grabBox = PortTouchPlate(l, l.parts[g_nGrab], s);
      g_fGrabS = l.parts[g_nGrab].s;
      g_fGrabX = x - g_grabBox.x;
      g_fGrabY = y - g_grabBox.y;
      g_fPressX = x;
      g_fPressY = y;
    }
  } else if (g_nGrab >= 0 && g_nGrab < static_cast<int>(l.parts.size()) && g_bDown) {
    if (!g_bMoved && hypotf(x - g_fPressX, y - g_fPressY) * k > Sc(8)) {
      g_bMoved = true;
      Edit("drag");
    }
    if (g_bMoved && g_nCorner >= 0)
      SizeTo(g_nGrab, x, y);
    else if (g_bMoved)
      MoveTo(g_nGrab, x - g_fGrabX, y - g_fGrabY);
  }
}

// ---------------------------------------------------------------------------
// The rows.

Decl Column(float fWidth, float fGap)
{
  Decl d;
  d.d.layout.layoutDirection = CLAY_TOP_TO_BOTTOM;
  d.d.layout.sizing.width = Fixed(fWidth);
  d.d.layout.childGap = Gap(Fs(fGap));
  return d;
}

float MiniWidth(const char *psz) { return SettingsTextWidth(psz, UI_FACE_BOLD, 21) + UiPx(Fs(56)); }

bool Mini(const char *pszId, const char *psz, bool bOn = true, float fWidth = 0.0f, bool bLit = false)
{
  Decl b;
  b.d.id = Id(pszId);
  b.d.layout.sizing.width = Fixed(fWidth > 0.0f ? fWidth : MiniWidth(psz));
  b.d.layout.sizing.height = Fixed(Sc(54));
  if (bLit)
    b.d.border = Border(kLbHyperionRim, Fs(2), Fs(2), Fs(2), Fs(2));
  return ScMini(b, psz, 0, bOn);
}

// A row, left open: its name over what sets it, and what the foot of the page says of it.
void RowOpen(int nIndex, const char *pszLabel, const char *pszAbout)
{
  Decl g;
  g.d.id = Id("layrow", nIndex);
  g.d.layout.layoutDirection = CLAY_TOP_TO_BOTTOM;
  g.d.layout.sizing.width = Grow();
  g.d.layout.childGap = Gap(Fs(5));
  if (Over(g.d.id))
    SettingsHelp(pszLabel, pszAbout);
  Open(g);
  Text(pszLabel, UI_FACE_BOLD, Fs(23), 0.0f, kScInkLabel);
}

int Chips(int nIndex, const char *pszLabel, const char *pszAbout, const std::vector<std::string> &words, int nAt, float fWidth)
{
  RowOpen(nIndex, pszLabel, pszAbout);
  const int n = SettingsRadios("laychip", nIndex, words, nAt, true, false, false, fWidth);
  Close();
  return n;
}

// A slider from fLeast to fMost in steps, its value beside it; true when it moved.
bool Slider(int nIndex, const char *pszLabel, const char *pszAbout, float *pf, float fLeast, float fMost, float fStep, float fTurn,
            const std::string &value, float fWidth)
{
  RowOpen(nIndex, pszLabel, pszAbout);
  Decl line;
  line.d.layout.childAlignment.y = CLAY_ALIGN_Y_CENTER;
  line.d.layout.childGap = Gap(Fs(12));
  Open(line);
  const Clay_ElementId id = Id("layslide", nIndex);
  const std::string key = "slide" + std::to_string(nIndex);
  const float fWas = *pf;
  if (g_bPressed && Over(id))
    g_sliding = key;
  if (!g_bDown && !g_bReleased)
    g_sliding.clear();
  float f = SDL_clamp(fWas + PadTurn(id) * fTurn, fLeast, fMost);
  const Clay_ElementData e = Clay_GetElementData(id);
  if (g_sliding == key && e.found && e.boundingBox.width > Sc(18)) {
    const float at = SDL_clamp((g_mouseX - e.boundingBox.x - Sc(9)) / (e.boundingBox.width - Sc(18)), 0.0f, 1.0f);
    f = SDL_clamp(fLeast + roundf(at * (fMost - fLeast) / fStep) * fStep, fLeast, fMost);
  }
  const float fValue = SettingsTextWidth("00 \xC3\x97 00 mm", UI_FACE_BOLD, 21);
  Decl sl;
  sl.d.id = id;
  sl.d.layout.sizing.width = Fixed(fWidth - fValue - UiPx(Fs(12)));
  sl.d.layout.sizing.height = Fixed(Sc(52));
  sl.d.custom.customData = Custom(DrawBigSlider, kScButton, (f - fLeast) / (fMost - fLeast), Over(id) || g_sliding == key ? 1 : 0);
  Open(sl);
  Close();
  Decl v;
  v.d.layout.sizing.width = Fixed(fValue);
  v.d.layout.childAlignment.x = CLAY_ALIGN_X_RIGHT;
  Open(v);
  Text(Keep(value), UI_FACE_BOLD, Fs(21), 0.0f, kScInkHi);
  Close();
  Close();
  Close();
  if (fabsf(f - fWas) < 0.0001f)
    return false;
  Edit(key.c_str());
  *pf = f;
  return true;
}

std::string SizeOf(const PortTouchPart &e)
{
  const PortTouchScreen s = Screen(g_nShape);
  const PortTouchBox b = PortTouchPlate(Lay(), e, s);
  char sz[48];
  snprintf(sz, sizeof sz, "%.0f \xC3\x97 %.0f mm", b.w / s.m, b.h / s.m);
  return sz;
}

std::string Percent(float f)
{
  return std::to_string(static_cast<int>(lroundf(f * 100))) + " %";
}

std::string CoverText(int nPart)
{
  std::string names;
  const std::vector<int> v = PortTouchCovers(Lay(), nPart, Screen(g_nShape));
  for (size_t i = 0; i < v.size(); ++i)
    names += (i == 0 ? "" : ", ") + PortTouchPartName(Lay().parts[v[i]]);
  // {0} the names of the parts under this one
  return v.empty() ? std::string() : PortTextF("Covers {0}. Move one of them.", {names});
}

// What a button can do: every action but those of a controller's own parts and the lower screen's.
const std::vector<int> &ButtonActs(void)
{
  static std::vector<int> s_v;
  if (s_v.empty())
    for (int n = 0; n < PAD_ACTS; ++n)
      if (n != PAD_ACT_CHOOSE && n != PAD_ACT_WHEEL && !(n >= PAD_ACT_CARDPREV && n <= PAD_ACT_CARDGIVE) && n != PAD_ACT_LOWNEXT &&
          n != PAD_ACT_LOWPREV)
        s_v.push_back(n);
  return s_v;
}

void PartEnds(int nPart, float fWidth)
{
  Decl line;
  line.d.layout.childGap = Gap(Fs(8));
  Open(line);
  const float fHalf = floorf((fWidth - UiPx(Fs(8))) / 2);
  if (Mini("layoff", PortText("Take it off"), true, fHalf))
    OnOff(nPart);
  if (Mini("laydone", PortText("Done"), true, fHalf))
    g_nSel = -1;
  Close();
}

// The rows for the chosen part.
void PartRows(float fWidth)
{
  const int nPart = g_nSel;
  PortTouchPart e = Lay().parts[nPart];
  const PortTouchKind &k = kPortTouchKinds[e.nKind];
  // {0} what the button does
  const std::string name = e.nKind == TOUCH_PART_BUTTON && e.nAct != PAD_ACT_NONE ? PortTextF("Button: {0}", {PortTouchPartName(e)}) : PortTouchPartName(e);
  Text(Keep(name), UI_FACE_WIDE, Fs(25), 0.0f, kScInkHi, -1, 1.1f);
  const std::string covers = CoverText(nPart);
  if (!covers.empty())
    Text(Keep(covers), UI_FACE_TEXT, Fs(21), 0.0f, kGold, -1, 1.15f);
  auto &p = Lay().parts;
  if (e.nKind == TOUCH_PART_BUTTON && !e.bTool) {
    const std::vector<int> &can = ButtonActs();
    std::vector<std::string> words;
    for (int n : can)
      words.push_back(PortTouchActName(n));
    RowOpen(0, PortText("Does"), Keep(PortTouchActAbout(e.nAct)));
    const int n = PadPull("laydoes", 0, words, static_cast<int>(std::find(can.begin(), can.end(), e.nAct) - can.begin()), fWidth);
    Close();
    if (n >= 0 && can[n] != e.nAct) {
      Edit();
      p[nPart].nAct = can[n];
      p[nPart].nWorks = PortPadActKind(can[n]) == PAD_KIND_HELD ? TOUCH_WORKS_HELD : TOUCH_WORKS_TAP;
    }
    if (e.nAct != PAD_ACT_NONE && PortPadActKind(e.nAct) != PAD_KIND_NOW) {
      const int w = Chips(1, PortText("Works"),
                          PortText("One tap does it once. Held does it while your finger is down. Stays on does it until you tap again."),
                          {PortText("One tap"), PortText("Held"), PortText("Stays on")}, e.nWorks, fWidth);
      if (w >= 0 && w != e.nWorks) {
        Edit();
        p[nPart].nWorks = w;
      }
    }
  }
  float f = e.s;
  if (Slider(2, PortText("Size"), PortText("You can also drag a corner in the picture."), &f, k.fLeast, k.fMost, 0.1f, 0.5f, SizeOf(e), fWidth))
    p[nPart].s = f;
  float fClear = 1 - e.fOpacity;
  if (Slider(3, PortText("See-through"), PortText("How much of the map shows through it."), &fClear, 0, 0.7f, 0.05f, 0.05f, Percent(fClear), fWidth))
    p[nPart].fOpacity = 1 - fClear;
  if (k.nShapes > 1) {
    std::vector<std::string> words;
    for (int i = 0; i < k.nShapes; ++i)
      words.push_back(e.nKind == TOUCH_PART_RESOURCES
                          ? std::string(k.aShapes[i][1] == 1 ? PortText("In a row") : PortText("In a column"))
                          : std::to_string(k.aShapes[i][0]) + " \xC3\x97 " + std::to_string(k.aShapes[i][1]));
    const int n = Chips(4, PortText("Shape"), PortText("Across by down."), words, e.nShape, fWidth);
    if (n >= 0 && n != e.nShape) {
      Edit();
      // its middle kept, and all of it on the screen
      const PortTouchScreen s = Screen(g_nShape);
      const PortTouchBox was = PortTouchPlate(Lay(), e, s);
      p[nPart].nShape = n;
      const PortTouchBox b = PortTouchPlate(Lay(), p[nPart], s);
      MoveTo(nPart, was.x + (was.w - b.w) / 2, was.y + (was.h - b.h) / 2);
    }
  }
  if (e.nKind == TOUCH_PART_RESOURCES || e.nKind == TOUCH_PART_CLOCK) {
    const int n = Chips(5, PortText("Panel behind it"), PortText("With none, the figures stand on the map as in classic."),
                        {PortText("Plate"), PortText("None")}, e.bBare ? 1 : 0, fWidth);
    if (n >= 0 && (n == 1) != e.bBare) {
      Edit();
      p[nPart].bBare = n == 1;
    }
  }
  if (e.nKind != TOUCH_PART_KINDS) {
    const int n = Chips(6, PortText("Shown"), PortText("With units chosen, it is away while nothing is chosen."),
                        {PortText("Always"), PortText("With units chosen")}, e.bChosen ? 1 : 0, fWidth);
    if (n >= 0 && (n == 1) != e.bChosen) {
      Edit();
      p[nPart].bChosen = n == 1;
    }
  }
  RowOpen(7, PortText("Move"), PortText("One millimetre at a time."));
  const PortTouchScreen s = Screen(g_nShape);
  Decl line;
  line.d.layout.childGap = Gap(Fs(6));
  Open(line);
  static const struct {
    const char *pszId, *psz;
    int x, y;
  } kMoves[] = {{"laymv0", PT_("Left"), -1, 0}, {"laymv1", PT_("Right"), 1, 0}, {"laymv2", PT_("Up"), 0, -1}, {"laymv3", PT_("Down"), 0, 1}};
  for (const auto &m : kMoves)
    if (Mini(m.pszId, PortText(m.psz), true, floorf((fWidth - 3 * UiPx(Fs(6))) / 4))) {
      Edit();
      const PortTouchBox b = PortTouchPlate(Lay(), p[nPart], s);
      PortTouchStand(&p[nPart], s, SDL_clamp(b.x + m.x * s.m, 0.0f, s.w - b.w) + b.w / 2,
                     SDL_clamp(b.y + m.y * s.m, 0.0f, s.h - b.h) + b.h / 2);
    }
  Close();
  Close();
  PartEnds(nPart, fWidth);
}

// The rows for the whole layout.
void AllRows(float fWidth, bool bHead)
{
  if (bHead)
    // {0} the ready-made layout the player's was made from
    Text(Lay().bOwn ? Keep(PortTextF("{0}, changed", {ReadyName(Lay().nReady)})) : ReadyName(Lay().nReady), UI_FACE_WIDE, Fs(25), 0.0f,
         kScInkHi);
  Text(PortText("Drag a part in the picture to move it. Tap it to change it here."), UI_FACE_TEXT, Fs(21), 0.0f, kScInkButton, -1, 1.15f);
  std::vector<std::string> words;
  for (int i = 0; i < TOUCH_READYS; ++i)
    words.push_back(ReadyName(i));
  int n = Chips(10, PortText("Start from"), PortText("A ready-made layout, to play as it is or to change. Undo brings yours back."), words,
                Lay().bOwn ? -1 : Lay().nReady, fWidth);
  if (n >= 0) {
    Edit("", false);
    const PortTouchScreen s = Screen(g_nShape);
    Lay() = PortTouchReady(n, s, Lay().nFrame);
    PortTouchTools(&Lay(), s, g_bTools);
  }
  n = Chips(11, PortText("Frames"), PortText("The metal round every part. Its colour is the HUD tab\xE2\x80\x99s."),
            {PortText("Armoured"), PortText("Thin"), PortText("None")}, Lay().nFrame, fWidth);
  if (n >= 0 && n != Lay().nFrame && !Lay().bOwn) {
    // a ready-made layout is laid out again, with room for its frames
    Edit("", false);
    const PortTouchScreen s = Screen(g_nShape);
    Lay() = PortTouchReady(Lay().nReady, s, n);
    PortTouchTools(&Lay(), s, g_bTools);
  } else if (n >= 0 && n != Lay().nFrame) {
    Edit();
    Lay().nFrame = n;
    const PortTouchScreen s = Screen(g_nShape);
    for (PortTouchPart &e : Lay().parts) {
      // a thicker frame may not go past the screen's edge
      const PortTouchBox b = PortTouchPlate(Lay(), e, s);
      PortTouchStand(&e, s, SDL_clamp(b.x, 0.0f, (std::max)(0.0f, s.w - b.w)) + b.w / 2, SDL_clamp(b.y, 0.0f, (std::max)(0.0f, s.h - b.h)) + b.h / 2);
    }
  }
  float fLeast = 1;
  for (const PortTouchPart &e : Lay().parts)
    fLeast = (std::min)(fLeast, e.fOpacity);
  float fClear = 1 - fLeast;
  if (Slider(12, PortText("See-through"), PortText("Every part at once. Each has its own too."), &fClear, 0, 0.7f, 0.05f, 0.05f, Percent(fClear), fWidth))
    for (PortTouchPart &e : Lay().parts)
      e.fOpacity = 1 - fClear;
  if (Mini("layswap", PortText("Swap left and right"), true, fWidth)) {
    Edit();
    PortTouchMirror(&Lay());
  }
}

// The parts, each with its tick, nAcross in a row.
void PartGrid(float fWidth, int nAcross)
{
  const float fGap = UiPx(Fs(6)), fCell = floorf((fWidth - fGap * (nAcross - 1)) / nAcross);
  int nAt = 0, nTo = -1, nPick = -1;
  for (size_t i = 0; i < Lay().parts.size(); ++i) {
    const PortTouchPart &e = Lay().parts[i];
    if (e.bAway)
      continue;
    if (nAt % nAcross == 0) {
      Decl line;
      line.d.layout.childGap = static_cast<uint16_t>(fGap);
      Open(line);
    }
    const int n = static_cast<int>(i);
    Decl c;
    c.d.layout.sizing.width = Fixed(fCell);
    c.d.layout.sizing.height = Fixed(Sc(58));
    c.d.layout.childAlignment.y = CLAY_ALIGN_Y_CENTER;
    c.d.backgroundColor = Col(kScWell);
    c.d.border = Border(n == g_nSel ? kGold : kScWellRim, Fs(2), Fs(2), Fs(2), Fs(2));
    Open(c);
    Decl tick;
    tick.d.id = Id("laytick", n);
    const bool bHot = Over(tick.d.id);
    if (Clicked(tick.d.id))
      nTo = n;
    PadSee(tick.d.id, e.bOff ? PortText("Turn on") : PortText("Turn off"));
    tick.d.layout.sizing.width = Fixed(Sc(56));
    tick.d.layout.sizing.height = Grow();
    tick.d.layout.childAlignment.x = CLAY_ALIGN_X_CENTER;
    tick.d.layout.childAlignment.y = CLAY_ALIGN_Y_CENTER;
    Open(tick);
    Decl box;
    box.d.layout.sizing.width = Fixed(Sc(33));
    box.d.layout.sizing.height = Fixed(Sc(32));
    box.d.custom.customData = Custom(DrawScCheck, kScButton, 0.0f, (e.bOff ? 0 : 1) | (bHot ? 2 : 0));
    Open(box);
    Close();
    Close();
    Decl name;
    name.d.id = Id("layname", n);
    const bool bOver = Over(name.d.id);
    if (Clicked(name.d.id))
      nPick = n;
    PadSee(name.d.id, PortText("Change"));
    name.d.layout.sizing.width = Fixed(fCell - Sc(56));
    name.d.layout.sizing.height = Grow();
    name.d.layout.childAlignment.y = CLAY_ALIGN_Y_CENTER;
    Open(name);
    const std::string word = PortTouchPartName(e);
    const float f = SettingsTextWidth(word.c_str(), UI_FACE_BOLD, 21) > fCell - Sc(62) ? 18.0f : 21.0f;
    Text(Keep(word), UI_FACE_BOLD, Fs(f), 0.0f, e.bOff ? kScInkOff : bOver || n == g_nSel ? kScInkHi : kScInkLabel, -1, 1.0f);
    Close();
    Close();
    if (++nAt % nAcross == 0)
      Close();
  }
  if (nAt % nAcross != 0)
    Close();
  if (nTo >= 0 || (nPick >= 0 && Lay().parts[nPick].bOff)) {
    OnOff(nTo >= 0 ? nTo : nPick);
  } else if (nPick >= 0) {
    g_nSel = nPick;
    g_fRowScroll = 0.0f;
  }
}

Decl Panel(const char *pszId, float fWidth, float fHeight)
{
  Decl b = Column(fWidth, 8);
  b.d.id = Id(pszId);
  b.d.layout.sizing.height = Fixed(fHeight);
  b.d.layout.padding = Pad(Fs(12), Fs(12), Fs(10), Fs(10));
  b.d.backgroundColor = Col(kScWell);
  b.d.border = Border(kScWellRim, Fs(2), Fs(2), Fs(2), Fs(2));
  return b;
}

// What the panel beside the picture has: the chosen part's rows, or the parts and the rows for all.
void Side(float fWidth, bool bParts)
{
  const bool bPart = g_nSel >= 0;
  if (!bPart && bParts) {
    const char *pszAdd = PortText("+ Add a button");
    Decl top;
    top.d.layout.childGap = Gap(Fs(6));
    top.d.layout.childAlignment.y = CLAY_ALIGN_Y_CENTER;
    Open(top);
    const float fAdd = g_nSide == 0 ? MiniWidth(pszAdd) : 0.0f;
    const int n = SettingsRadios("layside", 0, {PortText("Parts"), PortText("Layout")}, g_nSide, true, false, false,
                                 fWidth - fAdd - (fAdd > 0 ? UiPx(Fs(6)) : 0));
    if (g_nSide == 0 && Mini("layadd", pszAdd))
      AddButton();
    if (n >= 0 && n != g_nSide) {
      g_nSide = n;
      g_fRowScroll = 0.0f;
    }
    Close();
  }
  ScrollOpen("layrows", "layrowsin", fWidth, g_fRowScroll, g_fRowMax, 10.0f);
  if (bPart && g_nSel >= 0)
    PartRows(fWidth);
  else if (bParts && g_nSide == 0)
    PartGrid(fWidth, fWidth > Sc(660) ? 3 : 2);
  else
    AllRows(fWidth, !bParts);
  ScrollClose();
  ScrollBar("layrows", "layrowsin", g_fRowScroll, g_fRowMax);
}

void KeepWithin(void)
{
  if (g_nSel >= static_cast<int>(Lay().parts.size()) || (g_nSel >= 0 && Lay().parts[g_nSel].bOff))
    g_nSel = -1;
}

void UndoButtons(float fWidth = 0.0f)
{
  if (Mini("layundo", PortText("Undo"), !g_back.empty(), fWidth))
    Undo(&g_back, &g_fwd);
  if (Mini("layredo", PortText("Redo"), !g_fwd.empty(), fWidth))
    Undo(&g_fwd, &g_back);
}

}  // namespace

void HudLayOpen(bool bTools)
{
  const PortTouchScreen now = PortTouchScreenNow();
  if (now.w > 0)
    PortTouchScreenSeen(now);
  g_nShape = now.Square() ? 1 : 0;
  for (int i = 0; i < 2; ++i) {
    const PortTouchScreen s = Screen(i);
    g_lay.a[i] = s.w > 0 ? PortTouchLayoutNow(s) : PortTouchLayout();
  }
  g_was = g_lay;
  g_back.clear();
  g_fwd.clear();
  g_bTools = bTools;
  g_nSel = g_nGrab = -1;
  g_bWide = false;
  g_fRowScroll = g_fPartScroll = 0.0f;
}

void HudLayAccept(void)
{
  bool bAny = false;
  for (int i = 0; i < 2; ++i)
    if (!(g_lay.a[i] == g_was.a[i])) {
      PortTouchLayoutSave(i == 1, g_lay.a[i]);
      bAny = true;
    }
  g_was = g_lay;
  if (bAny)
    PortHudReload();
}

void HudLayRestore(void)
{
  Edit("", false);
  for (int i = 0; i < 2; ++i) {
    const PortTouchScreen s = Screen(i);
    if (s.w <= 0)
      continue;
    g_lay.a[i] = PortTouchReady(TOUCH_READY_STANDARD, s);
    PortTouchTools(&g_lay.a[i], s, g_bTools);
  }
  g_nSel = -1;
}

std::string HudLayText(void)
{
  std::string t;
  for (int i = 0; i < 2; ++i)
    if (Screen(i).w > 0)
      t += std::string(", \"") + (i == 1 ? "square" : "wide") + "\": " + PortTouchLayoutJson(g_lay.a[i]);
  return t;
}

void HudLayTake(const PortJson &j, bool bTools)
{
  Edit("", false);
  g_bTools = bTools;
  for (int i = 0; i < 2; ++i) {
    const PortTouchScreen s = Screen(i);
    PortTouchLayout l;
    if (s.w <= 0)
      continue;
    // one that is a ready-made layout is laid out for this screen, not for the one it was made on
    if (PortTouchLayoutRead(j[i == 1 ? "square" : "wide"], &l))
      g_lay.a[i] = l.bOwn ? l : PortTouchReady(l.nReady, s, l.nFrame);
    PortTouchTools(&g_lay.a[i], s, bTools);
  }
  g_nSel = -1;
}

int HudLayChanges(void) { return !(g_lay.a[0] == g_was.a[0]) + !(g_lay.a[1] == g_was.a[1]); }

// The way to play's tool buttons come and go with it, which is no change to the layout itself.
void HudLayTools(bool bTools)
{
  if (bTools == g_bTools)
    return;
  g_bTools = bTools;
  g_nSel = -1;
  g_back.clear();
  g_fwd.clear();
  for (int i = 0; i < 2; ++i) {
    const PortTouchScreen s = Screen(i);
    if (s.w <= 0)
      continue;
    PortTouchTools(&g_lay.a[i], s, bTools);
    PortTouchTools(&g_was.a[i], s, bTools);
  }
}

void HudLayPage(float fWidth, float fHeight)
{
  const PortTouchScreen s = Screen(g_nShape);
  if (s.w <= 0)
    return;
  Example();
  KeepWithin();
  const bool bTall = FullSquare();
  const float fGap = UiPx(Fs(8)), fBar = Sc(54);
  int nParts = 0;
  for (const PortTouchPart &e : Lay().parts)
    nParts += !e.bAway;
  const float fLow = bTall ? SDL_min(((nParts + 4) / 5) * (Sc(58) + UiPx(Fs(6))) + Sc(54) + UiPx(Fs(30)), fHeight * 0.3f) : 0.0f;
  const float fTop = fHeight - (bTall ? fLow + fGap : 0.0f);
  // as large as leaves the panel beside it its width
  const float fPicW = floorf(SDL_min(fWidth * (bTall ? 0.62f : 0.6f), (fTop - fBar - fGap) * s.w / s.h)), fPicH = floorf(fPicW * s.h / s.w);
  const float fLeft = floorf(SDL_max(fPicW, fWidth * 0.52f)), fSide = fWidth - fLeft - fGap;
  Open(Column(fWidth, 8));
  Decl row;
  row.d.layout.childGap = static_cast<uint16_t>(fGap);
  Open(row);
  Decl left = Column(fLeft, 8);
  left.d.layout.sizing.height = Fixed(fTop);
  Open(left);
  Decl pic;
  pic.d.id = Id("laypic");
  pic.d.layout.sizing.width = Fixed(fPicW);
  pic.d.layout.sizing.height = Fixed(fPicH);
  pic.d.custom.customData = Custom(DrawPicture, kScButton);
  PictureStep(pic.d.id);
  Open(pic);
  Close();
  Decl bar;
  bar.d.layout.childGap = Gap(Fs(6));
  Open(bar);
  if (Screen(1 - g_nShape).w > 0) {
    const char *const apsz[] = {PortText("Fold closed"), PortText("Fold open")};
    for (int i = 1; i >= 0; --i)
      if (Mini(i == 1 ? "layopen" : "layclosed", apsz[i], true, 0.0f, i == g_nShape) && i != g_nShape) {
        g_nShape = i;
        g_nSel = g_nGrab = -1;
      }
  }
  UndoButtons();
  if (Mini("laywide", PortText("Edit full screen"), g_nShape == (PortTouchScreenNow().Square() ? 1 : 0)))
    g_bWide = true;
  Close();
  Close();
  Open(Panel("laypanel", fSide, fTop));
  Side(fSide - 2 * UiPx(Fs(12)), !bTall);
  Close();
  Close();
  if (bTall) {
    Open(Panel("laylow", fWidth, fLow));
    Decl head;
    head.d.layout.sizing.width = Grow();
    head.d.layout.childAlignment.y = CLAY_ALIGN_Y_CENTER;
    Open(head);
    Text(PortText("Parts"), UI_FACE_WIDE, Fs(23), 0.0f, kScInkHi);
    Spacer();
    if (Mini("layadd", PortText("+ Add a button")))
      AddButton();
    Close();
    const float fIn = fWidth - 2 * UiPx(Fs(12));
    ScrollOpen("layparts", "laypartsin", fIn, g_fPartScroll, g_fPartMax, 6.0f);
    PartGrid(fIn, 5);
    ScrollClose();
    ScrollBar("layparts", "laypartsin", g_fPartScroll, g_fPartMax);
    Close();
  }
  Close();
}

bool HudLayWide(void) { return g_bWide; }

void HudLayWideDraw(void)
{
  g_nShape = PortTouchScreenNow().Square() ? 1 : 0;
  Example();
  KeepWithin();
  PadLayer("laywide");
  const float fW = static_cast<float>(UiWidth()), fH = static_cast<float>(UiHeight());
  Decl all;
  all.d.id = Id("laywide");
  all.d.layout.sizing.width = Fixed(fW);
  all.d.layout.sizing.height = Fixed(fH);
  all.d.floating.attachTo = CLAY_ATTACH_TO_ROOT;
  all.d.floating.zIndex = 61;
  all.d.custom.customData = Custom(DrawPicture, kScButton);
  PictureStep(all.d.id);
  Open(all);
  // the panel where the chosen part is not, and away while one is dragged
  if (g_nGrab < 0 || !g_bMoved || !g_bDown) {
    const PortTouchScreen s = Screen(g_nShape);
    const float fPanel = SDL_min(Sc(660), fW * 0.6f), fIn = fPanel - 2 * UiPx(Fs(12));
    const float fHigh = SDL_min(g_nSel >= 0 ? Sc(840) : Sc(640), fH - Sc(30));
    float x = (fW - fPanel) / 2;
    if (g_nSel >= 0) {
      const PortTouchBox b = PortTouchPlate(Lay(), Lay().parts[g_nSel], s);
      const float k = fW / s.w, fRight = fW - (b.x + b.w) * k;
      x = fRight > b.x * k ? SDL_min((b.x + b.w) * k + Sc(24), fW - fPanel - Sc(14)) : SDL_max(b.x * k - Sc(24) - fPanel, Sc(14));
    }
    Decl at = Floating(NULL, 0, x, (fH - fHigh) / 2, 64, CLAY_ATTACH_POINT_LEFT_TOP, CLAY_ATTACH_POINT_LEFT_TOP);
    Open(at);
    Decl b = Panel("laypanel", fPanel, fHigh);
    b.d.backgroundColor = Col(kScFillSolid);
    b.d.border = Border(kScDdRim, Fs(2), Fs(2), Fs(2), Fs(2));
    Open(b);
    Side(fIn, true);
    Decl foot;
    foot.d.layout.childGap = Gap(Fs(6));
    Open(foot);
    const float fBack = MiniWidth(PortText("Back to Settings")), fEach = floorf((fIn - fBack - 2 * UiPx(Fs(6))) / 2);
    UndoButtons(fEach);
    if (Mini("laynarrow", PortText("Back to Settings"), true, fBack, true) || Key(VK_ESCAPE))
      g_bWide = false;
    Close();
    Close();
    Close();
  }
  Close();
}

}  // namespace Front
