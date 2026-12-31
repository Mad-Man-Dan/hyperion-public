// port_front_touch.cpp -- the Touchscreen half of Settings' Controls tab, on a device: how fingers
// play, what each touch does and how it feels (gameplay/port_touchset.h). As on every tab, nothing
// applies until Accept.
#include <windows.h>
#include <math.h>
#include <algorithm>
#include <string>
#include <vector>
#include <SDL3/SDL.h>
#include "port_frontkit.h"
#include "port_front_internal.h"
#include "port_frontdevice.h"
#include "port_ui.h"
#include "../gameplay/port_touchset.h"
#include "../platform/port_json.h"

using namespace FrontKit;

namespace Front {

namespace {

PortTouchSet g_edit, g_opened;
int g_nFeelDrag = -1;
int g_nSection;  // the part shown where they do not all fit
float g_fScroll, g_fScrollMax;
enum { TOUCH_PAGE_HUD, TOUCH_PAGE_CONTROLS };
int g_nPage = TOUCH_PAGE_HUD;

const struct {
  const char *pszName, *pszAbout;
} kWays[TOUCH_WAYS] = {
    {PT_("Drag moves the map"), PT_("Tap a unit, then tap where it goes. Drag to move the map. Press and hold, then drag, to draw a box.")},
    {PT_("Drag draws a box"), PT_("Tap a unit, then tap where it goes. Drag to draw a box round units. Press and hold, then drag, to move the map.")},
    {PT_("Hold for orders"), PT_("Tap a unit, then tap where it goes. Drag to move the map. Press and hold to open the orders round your finger.")},
    {PT_("Tool buttons"), PT_("Choose, Move, Attack and Look are buttons, and your finger does the one that is lit. Press and hold, then drag, to move the map. The buttons take the place of Attack and Box in your HUD layout.")}};

const struct {
  const char *pszName, *pszAbout;
} kFeels[TOUCH_FEELS] = {
    {PT_("Hold time"), PT_("How long a finger stays still before it counts as a hold.")},
    {PT_("Double tap time"), PT_("How soon the second tap has to follow the first.")},
    {PT_("Map speed"), PT_("How far the map moves when you drag it.")},
    {PT_("Unit touch area"), PT_("How near a unit a tap has to be to count as on it.")},
    {PT_("Finger slip"), PT_("How far a finger may move and still count as a tap.")},
    {PT_("Aim above finger"), PT_("Points a little above your finger, so you can see the spot.")}};

Decl Column(float fWidth, float fGap)
{
  Decl d;
  d.d.layout.layoutDirection = CLAY_TOP_TO_BOTTOM;
  d.d.layout.sizing.width = Fixed(fWidth);
  d.d.layout.childGap = Gap(Fs(fGap));
  return d;
}

// A small button as wide as its words.
bool Mini(const char *pszId, const char *psz)
{
  Decl b;
  b.d.id = Id(pszId);
  b.d.layout.sizing.width = Fixed(SettingsTextWidth(psz, UI_FACE_BOLD, 21) + UiPx(Fs(56)));
  b.d.layout.sizing.height = Fixed(Sc(54));
  return ScMini(b, psz, 0);
}

std::string FeelText(int i, float f)
{
  char sz[32];
  if (i == TOUCH_FEEL_HOLD || i == TOUCH_FEEL_TWICE)
    snprintf(sz, sizeof sz, "%.2f s", f);
  else if (i == TOUCH_FEEL_MAP)
    snprintf(sz, sizeof sz, "\xC3\x97%.1f", f);
  else if (i == TOUCH_FEEL_ABOVE && f < 0.5f)
    return PortText("Off");
  else
    snprintf(sz, sizeof sz, "%.1f mm", f);
  return sz;
}

void DoesRow(int nRow)
{
  const int nAct = g_edit.anDoes[nRow];
  PadRowOpen(5400 + nRow, PortTouchRowName(nRow), PortTouchActAbout(nAct));
  const std::vector<int> can = PortTouchChoices(nRow);
  std::vector<std::string> words;
  for (int n : can)
    words.push_back(PortTouchActName(n));
  const int n = PadPull("touchdoes", nRow, words, static_cast<int>(std::find(can.begin(), can.end(), nAct) - can.begin()),
                        floorf(SettingsRowWidth() * 0.5f));
  if (n >= 0)
    g_edit.anDoes[nRow] = can[n];
  Close();
}

void PlayBox(float fWidth)
{
  SettingsRowWidthSet(fWidth);
  SettingsBoxOpen("touchbox", 0, "");
  const float fIn = SettingsRowWidth(), fGap = UiPx(Fs(18)), fHalf = floorf((fIn - fGap) / 2);
  const bool bOwn = !PortTouchIsWay(g_edit);
  if (g_nSection < 0) {
    Decl head;
    head.d.layout.sizing.width = Grow();
    head.d.layout.sizing.height = Fixed(Sc(54));
    head.d.layout.childAlignment.y = CLAY_ALIGN_Y_CENTER;
    Open(head);
    Text(PortText("How you play"), UI_FACE_WIDE, Fs(25), 0.0f, kScInkHead);
    Spacer();
    if (bOwn && Mini("touchback", PortText("Put it back")))
      PortTouchWay(&g_edit, g_edit.nWay);
    Close();
  }
  std::vector<std::string> ways;
  for (const auto &w : kWays)
    ways.push_back(PortText(w.pszName));
  const int n = SettingsRadios("touchway", 0, ways, g_edit.nWay, true, false, false, fIn);
  if (n >= 0 && n != g_edit.nWay)
    PortTouchWay(&g_edit, n);
  Text(PortText(kWays[g_edit.nWay].pszAbout), UI_FACE_TEXT, Fs(21), 0.0f, kScInkHi, -1, 1.2f);
  const std::vector<int> rows = PortTouchRows(g_edit.nWay);
  const size_t nLeft = (rows.size() + 1) / 2;
  Decl cols;
  cols.d.layout.childGap = static_cast<uint16_t>(fGap);
  Open(cols);
  SettingsRowWidthSet(fHalf + fWidth - fIn);
  for (int c = 0; c < 2; ++c) {
    Open(Column(fHalf, 8));
    for (size_t i = c == 0 ? 0 : nLeft; i < (c == 0 ? nLeft : rows.size()); ++i)
      DoesRow(rows[i]);
    Close();
  }
  Close();
  Close();
}

void FeelRow(int i)
{
  const PortTouchFeel &r = kPortTouchFeels[i];
  float &f = g_edit.afFeel[i];
  Open(Column(SettingsRowWidth(), 0));
  PadRowOpen(5450 + i, PortText(kFeels[i].pszName), PortText(kFeels[i].pszAbout));
  const Clay_ElementId id = Id("touchfeel", i);
  if (g_bPressed && Over(id))
    g_nFeelDrag = i;
  f = SDL_clamp(f + PadTurn(id) * r.fStep, r.fLeast, r.fMost);
  const Clay_ElementData e = Clay_GetElementData(id);
  if (g_nFeelDrag == i && e.found && e.boundingBox.width > Sc(18)) {
    const float at = SDL_clamp((g_mouseX - e.boundingBox.x - Sc(9)) / (e.boundingBox.width - Sc(18)), 0.0f, 1.0f);
    f = SDL_clamp(r.fLeast + roundf(at * (r.fMost - r.fLeast) / r.fStep) * r.fStep, r.fLeast, r.fMost);
  }
  Decl sl;
  sl.d.id = id;
  sl.d.layout.sizing.width = Fixed(floorf(SettingsRowWidth() * 0.42f));
  sl.d.layout.sizing.height = Fixed(Sc(52));
  sl.d.custom.customData = Custom(DrawBigSlider, kScButton, (f - r.fLeast) / (r.fMost - r.fLeast), Over(id) || g_nFeelDrag == i ? 1 : 0);
  Open(sl);
  Close();
  Decl value;
  value.d.layout.sizing.width = Fixed(Sc(96));
  value.d.layout.childAlignment.x = CLAY_ALIGN_X_RIGHT;
  Open(value);
  Text(Keep(FeelText(i, f)), UI_FACE_BOLD, Fs(23), 0.0f, kScInkHi);
  Close();
  Close();
  Text(PortText(kFeels[i].pszAbout), UI_FACE_TEXT, Fs(20), 0.0f, kScInkButton, -1, 1.15f);
  Close();
}

void FeelBoxes(float fWidth)
{
  if (!g_bDown)
    g_nFeelDrag = -1;
  const float fGap = UiPx(Fs(12)), fHalf = floorf((fWidth - fGap) / 2);
  Decl cols;
  cols.d.layout.childGap = static_cast<uint16_t>(fGap);
  Open(cols);
  for (int c = 0; c < 2; ++c) {
    Open(Column(fHalf, 0));
    SettingsRowWidthSet(fHalf);
    SettingsBoxOpen("touchbox", 1 + c, c == 0 ? PortText("Timing") : PortText("Aim"));
    for (int i = c * 3; i < c * 3 + 3; ++i)
      FeelRow(i);
    Close();
    Close();
  }
  Close();
  SettingsRowWidthSet(fWidth);
  SettingsBoxOpen("touchbox", 3, "");
  Decl two;
  two.d.layout.sizing.width = Grow();
  Open(two);
  bool *const apb[] = {&g_edit.bAsk, &g_edit.bBuzz};
  const char *const apszName[] = {PortText("Ask before a building is placed"), PortText("Buzz when an order is given")};
  const char *const apszAbout[] = {PortText("The building stays where you put it until you tap Yes. Off, letting go places it."),
                                   PortText("A short buzz each time your units take an order.")};
  for (int i = 0; i < 2; ++i) {
    Decl half;
    half.d.id = Id("touchtickbox", i);
    half.d.layout.sizing.width = Fixed(floorf(SettingsRowWidth() / 2));
    if (Over(half.d.id))
      SettingsHelp(apszName[i], apszAbout[i]);
    Open(half);
    if (SettingsCheck("touchtick", i, apszName[i], *apb[i], true, false))
      *apb[i] = !*apb[i];
    Close();
  }
  Close();
  Close();
}

}  // namespace

void TouchTabOpen(void)
{
  PortTouchLoad();
  g_edit = g_opened = PortTouchNow();
  g_nFeelDrag = -1;
  g_fScroll = 0.0f;
  SetupsOpen();
  if (FullMenus())
    HudLayOpen(g_edit.nWay == TOUCH_WAY_TOOLS);
}

void TouchTabShow(void) { g_nPage = TOUCH_PAGE_HUD; }

std::string TouchTabText(void) { return "{\"controls\": " + PortTouchJson(g_edit) + HudLayText() + "}"; }

void TouchTabTake(const std::string &text)
{
  PortJson j;
  if (!PortJsonParse(text.c_str(), &j) || !PortTouchRead(j["controls"], &g_edit))
    return;
  HudLayTake(j, g_edit.nWay == TOUCH_WAY_TOOLS);
}

void TouchTabAccept(void)
{
  if (g_edit != g_opened)
    PortTouchSave(g_edit);
  g_opened = g_edit;
  HudLayAccept();
  SetupsAccept();
}

void TouchTabRestore(void)
{
  g_edit = PortTouchSet();
  HudLayTools(false);
  HudLayRestore();
}

int TouchTabChanges(void)
{
  int n = (g_edit.nWay != g_opened.nWay) + (g_edit.bAsk != g_opened.bAsk) + (g_edit.bBuzz != g_opened.bBuzz);
  if (g_edit.nWay == g_opened.nWay)
    for (int i : PortTouchRows(g_edit.nWay))
      n += g_edit.anDoes[i] != g_opened.anDoes[i];
  for (int i = 0; i < TOUCH_FEELS; ++i)
    n += fabsf(g_edit.afFeel[i] - g_opened.afFeel[i]) > 0.001f;
  return n + HudLayChanges() + SetupsChanges();
}

void TouchTab(float fWidth, float fHeight)
{
  PageStrip({{TOUCH_PAGE_HUD, PortText("HUD layout")}, {TOUCH_PAGE_CONTROLS, PortText("Touch controls")}}, &g_nPage, fWidth);
  HudLayTools(g_edit.nWay == TOUCH_WAY_TOOLS);
  if (g_nPage == TOUCH_PAGE_HUD) {
    HudLayPage(fWidth, fHeight - Sc(58) - UiPx(Fs(8)));
    return;
  }
  if (FullSquare()) {
    g_nSection = -1;
  } else {
    g_nSection = (std::max)(g_nSection, 0);
    Decl top;
    top.d.layout.sizing.width = Fixed(fWidth);
    top.d.layout.childGap = Gap(Fs(8));
    Open(top);
    const bool bBack = g_nSection == 0 && !PortTouchIsWay(g_edit);
    const float fBack = bBack ? SettingsTextWidth(PortText("Put it back"), UI_FACE_BOLD, 21) + UiPx(Fs(56 + 8)) : 0.0f;
    const int n = SettingsRadios("touchpart", 0, {PortText("How you play"), PortText("Timing and aim"), PortText("Saved setups")}, g_nSection, true, false, false,
                                 fWidth - fBack);
    if (n >= 0 && n != g_nSection) {
      g_nSection = n;
      g_fScroll = 0.0f;
    }
    if (bBack && Mini("touchback", PortText("Put it back")))
      PortTouchWay(&g_edit, g_edit.nWay);
    Close();
  }
  ScrollOpen("touchpage", "touchpagerows", fWidth, g_fScroll, g_fScrollMax);
  Open(Column(fWidth, 10));
  if (g_nSection <= 0)
    PlayBox(fWidth);
  if (g_nSection < 0 || g_nSection == 1)
    FeelBoxes(fWidth);
  if (g_nSection < 0 || g_nSection == 2)
    SetupsBox(fWidth, g_nSection < 0);
  Close();
  ScrollClose();
  ScrollBar("touchpage", "touchpagerows", g_fScroll, g_fScrollMax);
  SetupsAsk();
}

}  // namespace Front
