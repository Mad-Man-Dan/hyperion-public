// port_frontdevice.cpp -- the menus edge to edge on a device, and on its second screen
// (port_frontdevice.h). Presentation only.
#include <math.h>
#include <string>
#include <SDL3/SDL.h>
#include "port_frontdevice.h"
#include "port_front.h"
#include "../gameplay/port_pad.h"
#include "../hud/port_low.h"
#include "../platform/port_lowscreen.h"

namespace FrontKit {

namespace {

const float kUnit = 1.0f / 0.9f;  // Sc's units are nine tenths of a stage's pixel
const float LOW_TOP = 8192.0f;    // where the second screen begins in the layout, in pixels
const float LOW_UNITS = 944.0f;   // its height in its own units: it is smaller, and held closer

int g_nLowW, g_nLowH;
bool g_bLowNow, g_bFocus;
float g_fAtX, g_fAtY;  // the finger, in the layout's pixels
bool g_bFinger, g_bCame, g_bWent;
uint32_t g_nOn;    // what it came down on
int g_nZ;          // how far over a panel a sheet is

void DrawPanelGround(float x, float y, float w, float h, void *)
{
  UiFill(x, y, w, h, kScBlack);
  UiColor top = kLbInner;
  top.a = 0.9f;
  UiColor bot = kScFillSolid;
  UiGradient(x, y, w, h, top, bot, false);
}

void DrawFoot(float x, float y, float w, float h, void *)
{
  UiFill(x, y, w, h, kScFillSolid);
  UiColor c = kScTab.bot;
  UiGradient(x, y, w, h, c, kScFillSolid, false);
  UiFill(x, y, w, fmaxf(1.0f, Sc(2)), kScTab.rim);
}

}  // namespace

bool FullMenus(void) { return MenuZoom() > 1.001f; }

FullUnits::FullUnits(float fTimes) : fWas(UiZoom(kUnit * fTimes)) {}
FullUnits::~FullUnits() { UiZoom(fWas); }

float FullWidth(void) { return UiWidth() / Sc(1); }
float FullHeight(void) { return UiHeight() / Sc(1); }

float FullPanelHeight(void) { return FullHeight() - FULL_BAR - FULL_FOOT; }

bool FullSquare(void) { return UiHeight() > 0.7f * UiWidth(); }

void FullPanelOpen(const char *pszId)
{
  Decl p = Floating(pszId, 0, 0.0f, Sc(FULL_BAR), FullZ(20), CLAY_ATTACH_POINT_LEFT_TOP, CLAY_ATTACH_POINT_LEFT_TOP);
  p.d.floating.attachTo = CLAY_ATTACH_TO_ROOT;
  p.d.layout.sizing.width = Fixed(static_cast<float>(UiWidth()));
  p.d.layout.sizing.height = Fixed(UiHeight() - Sc(FULL_BAR));
  p.d.custom.customData = Custom(DrawPanelGround, kScTab);
  Open(p);
  Decl f = Floating(NULL, 0, 0.0f, Sc(FullPanelHeight()), FullZ(21), CLAY_ATTACH_POINT_LEFT_TOP, CLAY_ATTACH_POINT_LEFT_TOP);
  f.d.layout.sizing.width = Fixed(static_cast<float>(UiWidth()));
  f.d.layout.sizing.height = Fixed(Sc(FULL_FOOT));
  f.d.custom.customData = Custom(DrawFoot, kScTab);
  Open(f);
  Close();
}

int FullZ(int n) { return n + g_nZ; }

void DrawBar(float x, float y, float w, float h, void *)
{
  UiFill(x, y, w, h, kScBlack);
  UiGradient(x, y, w, h, kScFillSolid, kScTab.bot, false);
  UiFill(x, y + h - fmaxf(1.0f, Sc(2)), w, fmaxf(1.0f, Sc(2)), kScTab.rim);
}

FullSheet::FullSheet(const char *pszId, const char *pszTitle)
{
  g_nZ = 40;
  DialogIsUp();
  PadBox(pszId);
  PadHintsAt(UiWidth() - Sc(26), UiHeight() - Sc(44));
  FullPanelOpen(pszId);
  Decl b = Floating(NULL, 0, 0.0f, -Sc(FULL_BAR), FullZ(21), CLAY_ATTACH_POINT_LEFT_TOP, CLAY_ATTACH_POINT_LEFT_TOP);
  b.d.layout.sizing.width = Fixed(static_cast<float>(UiWidth()));
  b.d.layout.sizing.height = Fixed(Sc(FULL_BAR));
  b.d.layout.padding = Pad(Fs(30), 0, 0, 0);
  b.d.layout.childAlignment.y = CLAY_ALIGN_Y_CENTER;
  b.d.custom.customData = Custom(DrawBar, kScTab);
  Open(b);
  TextGlow(Keep(Upper(pszTitle)), UI_FACE_WIDE, Fs(36), 0.04f, kScInkHi);
  Close();
}

FullSheet::~FullSheet()
{
  Close();
  g_nZ = 0;
}

int FullTabs(const char *pszId, const char *const *ppNames, int n, int nAt)
{
  Decl row = Floating(NULL, 0, -Sc(26), -Sc(FULL_BAR - 8), FullZ(22), CLAY_ATTACH_POINT_RIGHT_TOP, CLAY_ATTACH_POINT_RIGHT_TOP);
  row.d.layout.childGap = Gap(Fs(10));
  row.d.layout.childAlignment.y = CLAY_ALIGN_Y_CENTER;
  Open(row);
  if (PadShown())
    PadIcon(PAD_LB, 40);
  int nTo = -1;
  for (int i = 0; i < n; ++i) {
    Decl b = Box(pszId, i);
    const bool bHot = Over(b.d.id), bOn = i == nAt;
    if (Clicked(b.d.id))
      nTo = i;
    b.d.layout.sizing.height = Fixed(Sc(64));
    b.d.layout.padding = Pad(Fs(32), Fs(32), 0, 0);
    b.d.layout.childAlignment.y = CLAY_ALIGN_Y_CENTER;
    b.d.custom.customData = Custom(DrawScRaised, bOn ? kScTabOn : bHot ? kScTabHi : kScTab);
    Open(b);
    Text(ppNames[i], UI_FACE_BOLD, Fs(27), 0.0f, bOn || bHot ? kScInkHi : kScInkButton);
    Close();
  }
  if (PadShown())
    PadIcon(PAD_RB, 40);
  Close();
  if (g_nTabStep != 0)
    nTo = TabStepped(nAt, n);
  return nTo;
}

bool FullFootButton(const char *pszId, float *pfX, float fWidth, const char *pszLabel, char cKey, int nPad, bool bGold,
                    bool bEnabled)
{
  Decl b = Floating(pszId, 0, Sc(*pfX), Sc(FullPanelHeight() + 8), FullZ(22), CLAY_ATTACH_POINT_LEFT_TOP,
                    CLAY_ATTACH_POINT_LEFT_TOP);
  b.d.layout.sizing.width = Fixed(Sc(fWidth));
  b.d.layout.sizing.height = Fixed(Sc(72));
  *pfX += fWidth + 12;
  return ScButton(PadOn(b, nPad), pszLabel, cKey, bGold, bEnabled);
}

void DrawFullRow(float x, float y, float w, float h, void *pCtx)
{
  const int n = static_cast<const ScDraw *>(pCtx)->n;
  UiFill(x, y, w, h, n != 0 ? kLbItemHi : kLbItem, Sc(4));
  if ((n & 1) != 0) {
    UiColor c = kScTabOn.bot;
    c.a *= 0.75f;
    UiColor c2 = c;
    c2.a *= 0.35f;
    UiGradient(x, y, w, h, c, c2, true, Sc(4));
    UiFill(x, y, Sc(6), h, kScSelLine2, Sc(2));
  }
}

void FullText(const std::string &s, UiFace face, float fSize, float w, UiColor c, float fSpacingEm)
{
  const float fLeast = fSize * 0.72f;
  while (fSize > fLeast && UiTextWidth(face, roundf(UiPx(Fs(fSize))), roundf(UiPx(Fs(fSize) * fSpacingEm)), s.c_str()) > Sc(w))
    fSize -= 1;
  Text(Keep(Elide(s, face, Fs(fSize), Sc(w))), face, Fs(fSize), fSpacingEm, c);
}

int FullList(const char *pszId, const char *pszRow, float x, float y, float w, float h, float fRow, int n, int nPick,
             FullListAt *pAt, bool *pbTwice, FullRow (*pfnRow)(int))
{
  const int nFit = SDL_max(1, static_cast<int>((h + 6) / fRow)), nMost = SDL_max(0, n - nFit);
  int nChosen = -1;
  *pbTwice = false;
  Decl well = At(pszId, x, y, w, h);
  well.d.floating.zIndex = static_cast<int16_t>(FullZ(21));
  well.d.clip.vertical = true;
  Open(well);
  pAt->nFirst += WheelRows(Id(pszId), 1);
  if (pAt->nSeen != nPick) {
    pAt->nSeen = nPick;
    if (nPick >= 0)
      pAt->nFirst = SDL_clamp(pAt->nFirst, nPick - nFit + 1, nPick);
  }
  pAt->nFirst = SDL_clamp(pAt->nFirst, 0, nMost);
  const float fWide = w - (nMost > 0 ? 14 : 0);
  for (int i = pAt->nFirst; i < n && (i - pAt->nFirst) * fRow < h; ++i) {
    const FullRow r = pfnRow(i);
    Decl row = Floating(pszRow, i, 0.0f, Sc((i - pAt->nFirst) * fRow), FullZ(22), CLAY_ATTACH_POINT_LEFT_TOP,
                        CLAY_ATTACH_POINT_LEFT_TOP);
    row.d.floating.clipTo = CLAY_CLIP_TO_ATTACHED_PARENT;
    const bool bHot = Over(row.d.id), bOn = i == nPick;
    if (RowPicked(row.d.id)) {
      nChosen = pAt->nSeen = i;
      *pbTwice = DoubleClicked(row.d.id);
    }
    PadSee(row.d.id, r.pszSay != NULL ? r.pszSay : PortText("Choose"));
    if (bOn)
      PadStart(row.d.id);
    row.d.layout.sizing.width = Fixed(Sc(fWide));
    row.d.layout.sizing.height = Fixed(Sc(fRow - 6));
    row.d.layout.padding = Pad(Fs(26), Fs(20), 0, 0);
    row.d.layout.childGap = Gap(Fs(20));
    row.d.layout.childAlignment.y = CLAY_ALIGN_Y_CENTER;
    row.d.custom.customData = Custom(DrawFullRow, kScTab, 0.0f, (bOn ? 1 : 0) | (bHot ? 2 : 0));
    Open(row);
    float fRoom = fWide - 66;
    if (!r.tag.empty()) {
      Decl tag;
      tag.d.layout.sizing.width = Fixed(Sc(76));
      tag.d.layout.sizing.height = Fixed(Sc(42));
      tag.d.layout.childAlignment.x = CLAY_ALIGN_X_CENTER;
      tag.d.layout.childAlignment.y = CLAY_ALIGN_Y_CENTER;
      tag.d.border = Border(r.tagInk, Fs(2), Fs(2), Fs(2), Fs(2));
      Radius(tag, 4);
      Open(tag);
      Text(Keep(r.tag), UI_FACE_BOLD, Fs(24), 0.02f, r.tagInk);
      Close();
      fRoom -= 96;
    }
    const float fEnd = SDL_min(fRoom * 0.55f, SDL_max(UiTextWidth(UI_FACE_BOLD, roundf(UiPx(Fs(27))), 0.0f, r.right.c_str()),
                                                      UiTextWidth(UI_FACE_TEXT, roundf(UiPx(Fs(25))), 0.0f, r.rightUnder.c_str())) /
                                                  Sc(1) + 4);
    Decl t;
    t.d.layout.layoutDirection = CLAY_TOP_TO_BOTTOM;
    t.d.layout.sizing.width = Grow();
    t.d.layout.childGap = Gap(Fs(1));
    Open(t);
    FullText(r.name, UI_FACE_BOLD, 32, fRoom - fEnd, bOn || bHot ? kScInkHi : kLbInkInfo);
    FullText(r.under, UI_FACE_TEXT, 25, fRoom - fEnd, kScInkLabel);
    Close();
    Decl e;
    e.d.layout.layoutDirection = CLAY_TOP_TO_BOTTOM;
    e.d.layout.childAlignment.x = CLAY_ALIGN_X_RIGHT;
    e.d.layout.childGap = Gap(Fs(3));
    Open(e);
    if (!r.right.empty())
      FullText(r.right, UI_FACE_BOLD, 27, fEnd, r.rightInk);
    if (!r.rightUnder.empty())
      FullText(r.rightUnder, UI_FACE_TEXT, 25, fEnd, kScInkLabel);
    Close();
    Close();
  }
  if (nMost > 0) {
    const float fKnob = SDL_max(40.0f, h * nFit / n);
    Decl bar = Floating(NULL, 0, 0.0f, Sc((h - fKnob) * pAt->nFirst / nMost), FullZ(23), CLAY_ATTACH_POINT_RIGHT_TOP,
                        CLAY_ATTACH_POINT_RIGHT_TOP);
    bar.d.layout.sizing.width = Fixed(Sc(6));
    bar.d.layout.sizing.height = Fixed(Sc(fKnob));
    bar.d.backgroundColor = Col(kScKnob);
    bar.d.floating.pointerCaptureMode = CLAY_POINTER_CAPTURE_MODE_PASSTHROUGH;
    Open(bar);
    Close();
  }
  Close();
  return nChosen;
}

int FullPageTabs(const char *pszId, float x, float y, const char *const *ppNames, int n, int nAt)
{
  Decl row = Floating(NULL, 0, Sc(x), Sc(y), FullZ(21), CLAY_ATTACH_POINT_LEFT_TOP, CLAY_ATTACH_POINT_LEFT_TOP);
  row.d.layout.childGap = Gap(Fs(8));
  Open(row);
  int nTo = -1;
  for (int i = 0; i < n; ++i) {
    Decl b = Box(pszId, i);
    const bool bHot = Over(b.d.id), bOn = i == nAt;
    if (Clicked(b.d.id))
      nTo = i;
    PadSee(b.d.id, PortText("Show"));
    b.d.layout.sizing.height = Fixed(Sc(74));
    b.d.layout.padding = Pad(Fs(32), Fs(32), 0, 0);
    b.d.layout.childAlignment.y = CLAY_ALIGN_Y_CENTER;
    b.d.custom.customData = Custom(DrawScRaised, bOn ? kScTabOn : bHot ? kScTabHi : kScTab);
    Open(b);
    Text(ppNames[i], UI_FACE_BOLD, Fs(29), 0.0f, bOn || bHot ? kScInkHi : kScInkButton);
    Close();
  }
  Close();
  return nTo;
}

void FullSideBody(const char *pszId, float x, float y, float w, float h, float fScroll)
{
  Decl box = At(pszId, x, y, w, h);
  box.d.floating.zIndex = static_cast<int16_t>(FullZ(21));
  box.d.layout.layoutDirection = CLAY_TOP_TO_BOTTOM;
  box.d.layout.padding = Pad(Fs(22), Fs(22), Fs(18), Fs(16));
  box.d.layout.childGap = Gap(Fs(12));
  InnerBox(box);
  Open(box);
  const std::string id = pszId;
  Decl clip;
  clip.d.id = Id((id + "text").c_str());
  clip.d.layout.sizing.width = Grow();
  clip.d.layout.sizing.height = Grow();
  clip.d.clip.vertical = true;
  clip.d.clip.childOffset.y = -fScroll;
  Open(clip);
  Decl rows;
  rows.d.id = Id((id + "rows").c_str());
  rows.d.layout.layoutDirection = CLAY_TOP_TO_BOTTOM;
  rows.d.layout.sizing.width = Grow();
  rows.d.layout.childGap = Gap(Fs(8));
  Open(rows);
}

void FullSideEnd(const char *pszId, float *pfScroll)
{
  Close();
  const std::string id = pszId;
  const Clay_ElementId text = Id((id + "text").c_str());
  const Clay_ElementData in = Clay_GetElementData(Id((id + "rows").c_str())), out = Clay_GetElementData(text);
  const float fMax = in.found && out.found ? SDL_max(0.0f, in.boundingBox.height - out.boundingBox.height) : 0.0f;
  if (fMax > 1.0f) {
    *pfScroll = SDL_clamp(*pfScroll + WheelPixels(text, Sc(110)), 0.0f, fMax);
    const float fShare = out.boundingBox.height / in.boundingBox.height;
    Decl bar = Floating(NULL, 0, Sc(14), *pfScroll * fShare, FullZ(23), CLAY_ATTACH_POINT_RIGHT_TOP,
                        CLAY_ATTACH_POINT_RIGHT_TOP);
    bar.d.layout.sizing.width = Fixed(Sc(5));
    bar.d.layout.sizing.height = Fixed(out.boundingBox.height * fShare);
    bar.d.backgroundColor = Col(kScKnob);
    bar.d.floating.pointerCaptureMode = CLAY_POINTER_CAPTURE_MODE_PASSTHROUGH;
    Open(bar);
    Close();
  } else {
    *pfScroll = 0.0f;
  }
  Close();
}

void FullHead(const char *psz)
{
  Decl d;
  d.d.layout.padding = Pad(0, 0, Fs(10), 0);
  Open(d);
  Text(psz, UI_FACE_WIDE, Fs(26), 0.02f, kScInkHead);
  Close();
}

void FullPara(const std::string &s, UiColor c) { Text(Keep(s), UI_FACE_TEXT, Fs(26), 0.0f, c, -1, 1.28f); }

void FullState(const std::string &head, const std::string &line, UiColor ink)
{
  Decl d;
  d.d.layout.layoutDirection = CLAY_TOP_TO_BOTTOM;
  d.d.layout.sizing.width = Grow();
  d.d.layout.padding = Pad(Fs(20), Fs(16), Fs(11), Fs(12));
  d.d.layout.childGap = Gap(Fs(3));
  d.d.backgroundColor = Col(kScWell);
  d.d.border = Border(ink, Fs(5), 0, 0, 0);
  Open(d);
  Text(Keep(head), UI_FACE_BOLD, Fs(29), 0.0f, ink);
  if (!line.empty())
    FullPara(line);
  Close();
}

void FullFact(const char *pszName, const std::string &value, UiColor c)
{
  Decl f;
  f.d.layout.sizing.width = Grow();
  f.d.layout.childGap = Gap(Fs(14));
  Open(f);
  Decl k;
  k.d.layout.sizing.width = Fixed(Sc(184));
  Open(k);
  Text(pszName, UI_FACE_TEXT, Fs(26), 0.0f, kScInkLabel, -1, 1.25f);
  Close();
  Decl v;
  v.d.layout.sizing.width = Grow();
  Open(v);
  Text(Keep(value), UI_FACE_TEXT, Fs(26), 0.0f, c, -1, 1.25f);
  Close();
  Close();
}

void FullNotYet(float y, float h, const char *psz)
{
  const float W = FullWidth(), w = 980;
  Decl d = At(NULL, (W - w) / 2, y, w, h);
  d.d.layout.layoutDirection = CLAY_TOP_TO_BOTTOM;
  d.d.layout.childAlignment.x = CLAY_ALIGN_X_CENTER;
  d.d.layout.childAlignment.y = CLAY_ALIGN_Y_CENTER;
  d.d.layout.childGap = Gap(Fs(14));
  Open(d);
  Text(PortText("Not available yet"), UI_FACE_WIDE, Fs(36), 0.02f, kScInkHi);
  Text(psz, UI_FACE_TEXT, Fs(29), 0.0f, kScInkLabel, -1, 1.35f, true);
  Close();
}

bool FullSmall(const char *pszId, float w, float h, const char *pszLabel, char cKey, bool bEnabled)
{
  Decl b = Box(pszId);
  b.d.layout.sizing.width = Fixed(Sc(w));
  b.d.layout.sizing.height = Fixed(Sc(h));
  const FullUnits units(1.25f);
  return ScMini(b, pszLabel, cKey, bEnabled);
}

void FullName(const char *psz, float x, float y, float w, float h, float fSize, UiColor c)
{
  Decl d = Floating(NULL, 0, Sc(x), Sc(y), FullZ(21), CLAY_ATTACH_POINT_LEFT_TOP, CLAY_ATTACH_POINT_LEFT_TOP);
  d.d.layout.sizing.height = Fixed(Sc(h));
  d.d.layout.childAlignment.y = CLAY_ALIGN_Y_CENTER;
  Open(d);
  FullText(psz, UI_FACE_BOLD, fSize, w, c);
  Close();
}

bool FullMini(const char *pszId, float x, float y, float w, float h, const char *pszLabel, char cKey, bool bEnabled, bool bOn)
{
  Decl b = Floating(pszId, 0, Sc(x), Sc(y), FullZ(21), CLAY_ATTACH_POINT_LEFT_TOP, CLAY_ATTACH_POINT_LEFT_TOP);
  b.d.layout.sizing.width = Fixed(Sc(w));
  b.d.layout.sizing.height = Fixed(Sc(h));
  if (bOn)
    b.d.border = Border(kLbHyperionRim, Fs(3), Fs(3), Fs(3), Fs(3));
  const FullUnits units(1.25f);
  return ScMini(b, pszLabel, cKey, bEnabled);
}

bool FullDoor(const char *pszId, float x, float y, float w, float h, int nPad, const char *pszTitle, const std::string &say,
              bool bLit)
{
  Decl b = PadOn(Floating(pszId, 0, Sc(x), Sc(y), FullZ(21), CLAY_ATTACH_POINT_LEFT_TOP, CLAY_ATTACH_POINT_LEFT_TOP), nPad);
  const bool bHot = Over(b.d.id), bClicked = Clicked(b.d.id);
  PadSee(b.d.id, PortText("Open"));
  bool bPressed = false;
  const int nWears = PadWears(b, false, true, &bPressed);
  b.d.layout.sizing.width = Fixed(Sc(w));
  b.d.layout.sizing.height = Fixed(Sc(h));
  b.d.layout.padding = Pad(Fs(22), Fs(22), 0, 0);
  b.d.layout.childGap = Gap(Fs(20));
  b.d.layout.childAlignment.y = CLAY_ALIGN_Y_CENTER;
  b.d.custom.customData = Custom(DrawScRaised, bHot ? kScButtonHi : kScButton);
  Open(b);
  if (nWears >= 0)
    PadIcon(nWears, 42);
  Decl t;
  t.d.layout.layoutDirection = CLAY_TOP_TO_BOTTOM;
  t.d.layout.childGap = Gap(Fs(2));
  Open(t);
  const float fRoom = w - 48 - (nWears >= 0 ? 90 : 0);
  FullText(Upper(pszTitle), UI_FACE_WIDE, 28, fRoom, bHot ? kScInkHi : kScInkNav, 0.03f);
  FullText(say, UI_FACE_TEXT, 25, fRoom, bLit ? kScInkAccept : kLbInkInfo);
  Close();
  Close();
  return bClicked || bPressed;
}

// ---------------------------------------------------------------------------
// The second screen.

bool LowShown(void) { return g_nLowW > 0; }

float LowZoom(void) { return g_nLowH / LOW_UNITS / (UiScale() / UiZoomNow() * 0.9f); }

float LowWidth(void) { return g_nLowW * LOW_UNITS / SDL_max(g_nLowH, 1); }
float LowHeight(void) { return LOW_UNITS; }

bool LowFocused(void) { return g_bFocus; }
void LowFocus(bool bOn) { g_bFocus = bOn && LowShown(); }

bool LowNow(void) { return g_bLowNow; }
bool LowPlace(float y) { return LowShown() && y > LOW_TOP / 2; }

LowPane::LowPane(const char *pszTitle) : fWas(UiZoomNow()), pLeave(NULL)
{
  g_bLowNow = true;
  UiZoom(LowZoom());
  if (g_bFocus) {
    PadLayer("lowpane");
    PadHintsAt(static_cast<float>(g_nLowW) - Sc(22), LOW_TOP + g_nLowH - Sc(26));
  } else {
    pLeave = new PadLeave;
  }
  Decl p = Floating("lowpane", 0, 0.0f, LOW_TOP, 10, CLAY_ATTACH_POINT_LEFT_TOP, CLAY_ATTACH_POINT_LEFT_TOP);
  p.d.floating.attachTo = CLAY_ATTACH_TO_ROOT;
  p.d.layout.sizing.width = Fixed(static_cast<float>(g_nLowW));
  p.d.layout.sizing.height = Fixed(static_cast<float>(g_nLowH));
  p.d.custom.customData = Custom(DrawPanelGround, kScTab);
  Open(p);
  if (pszTitle == NULL)
    return;
  Decl t = Floating(NULL, 0, Sc(20), Sc(18), 11, CLAY_ATTACH_POINT_LEFT_TOP, CLAY_ATTACH_POINT_LEFT_TOP);
  t.d.layout.sizing.height = Fixed(Sc(52));
  t.d.layout.childAlignment.y = CLAY_ALIGN_Y_CENTER;
  Open(t);
  TextGlow(Keep(Upper(pszTitle)), UI_FACE_WIDE, Fs(32), 0.04f, kScInkHi);
  Close();
}

LowPane::~LowPane()
{
  Close();
  delete pLeave;
  UiZoom(fWas);
  g_bLowNow = false;
}

bool LowOver(Clay_ElementId id)
{
  if (!g_bFinger && !g_bWent)
    return false;
  const Clay_ElementData e = Clay_GetElementData(id);
  const Clay_BoundingBox &b = e.boundingBox;
  return e.found && g_fAtX >= b.x && g_fAtX < b.x + b.width && g_fAtY >= b.y && g_fAtY < b.y + b.height;
}

bool LowClicked(Clay_ElementId id)
{
  if (g_bCame && LowOver(id))
    g_nOn = id.id;
  return g_bWent && g_nOn == id.id && LowOver(id);
}

bool LowAny(void) { return g_bCame; }

void LowTouch(int nKind, float x, float y)
{
  g_fAtX = x;
  g_fAtY = y + LOW_TOP;
  if (nKind == PORT_LOW_DOWN) {
    g_bFinger = g_bCame = true;
    g_nOn = 0;
  } else if (nKind != PORT_LOW_MOVE) {
    g_bWent = g_bFinger && nKind == PORT_LOW_UP;
    g_bFinger = false;
  }
}

void LowFrameEnd(void) { g_bCame = g_bWent = false; }

void LowBegin(void)
{
  int w = 0, h = 0;
  if (!PortLowScreenHas(&w, &h) || !PortLowNow().bOn || PortLowScreenOpened() == 0)
    w = h = 0;
  g_nLowW = w;
  g_nLowH = h;
  g_bFocus = g_bFocus && w > 0;
  UiLayoutLow(w > 0 ? LOW_TOP : 0.0f, w, h);
}

void LowEnd(bool bOn)
{
  int n = 0;
  const UiPrim *p = UiLowPrims(&n);
  PortLowMenus(bOn && LowShown() ? p : NULL, n);
  if (!bOn) {
    g_nLowW = g_nLowH = 0;
    g_bFocus = g_bFinger = g_bCame = g_bWent = false;
    UiLayoutLow(0.0f, 0, 0);
  }
}

bool LowTile(const char *pszId, int nIndex, float w, float h, const char *pszLabel, bool bEnabled)
{
  Decl b = Box(pszId, nIndex);
  const bool bHot = bEnabled && Over(b.d.id), bClicked = bEnabled && Clicked(b.d.id);
  b.d.layout.sizing.width = Fixed(Sc(w));
  b.d.layout.sizing.height = Fixed(Sc(h));
  b.d.layout.childAlignment.x = CLAY_ALIGN_X_CENTER;
  b.d.layout.childAlignment.y = CLAY_ALIGN_Y_CENTER;
  b.d.custom.customData = Custom(DrawScRaised, !bEnabled ? kScOff : bHot ? kScButtonHi : kScButton);
  Open(b);
  const std::string label = Upper(pszLabel);
  Text(Keep(label), UI_FACE_WIDE, FitSize(b, label.c_str(), UI_FACE_WIDE, Fs(38), 0.02f, Fs(20)), 0.02f,
       !bEnabled ? kScInkOff : bHot ? kScInkHi : kScInkNav);
  Close();
  return bClicked;
}

}  // namespace FrontKit
