// port_front_low.cpp -- the Lower screen page of Settings' Controls tab, on a device that has one:
// whether it is used, which of its three layouts it wears, how the orders stand on it, and the
// button that turns its pages. Over a game a change shows at once and Cancel puts it back
// (hud/port_low.h).
#include <windows.h>
#include <math.h>
#include <string>
#include <vector>
#include <SDL3/SDL.h>
#include "port_frontkit.h"
#include "port_front_internal.h"
#include "port_ui.h"
#include "../hud/port_low.h"
#include "../platform/port_lowscreen.h"

using namespace FrontKit;

namespace Front {

namespace {

PortLowOptions g_edit, g_opened;

bool Same(const PortLowOptions &a, const PortLowOptions &b)
{
  return a.bOn == b.bOn && a.nView == b.nView && a.bWheel == b.bWheel && a.nFollow == b.nFollow;
}

const struct {
  const char *pszName, *pszAbout, *pszTurn;
} kViews[LOW_VIEWS] = {
    {PT_("Pages"), PT_("One thing on the whole screen, changed from a rail at the left."), PT_("Next page")},
    {PT_("Console"), PT_("The map and the orders are always there. The part below them changes."), PT_("Change the lower part")},
    {PT_("Trade places"), PT_("One large window and three small. Tap a small one to make it large."), PT_("Change the large window")}};

// A layout in small, on a screen 92 by 80.
void DrawView(float x, float y, float w, float h, void *pCtx)
{
  const ScDraw &d = *static_cast<const ScDraw *>(pCtx);
  const float u = SDL_min(w / 92, h / 80);
  const auto Part = [&](float bx, float by, float bw, float bh, float a) {
    UiFill(x + bx * u, y + by * u, bw * u, bh * u, UiColor{kScInkButton.r, kScInkButton.g, kScInkButton.b, a}, u);
  };
  const auto Orders = [&](float bx, float by, float bw, float bh) {
    for (int i = 0; i < 9; ++i)
      Part(bx + (i % 3) * (bw + 1.5f) / 3, by + (i / 3) * (bh + 1.5f) / 3, (bw + 1.5f) / 3 - 1.5f, (bh + 1.5f) / 3 - 1.5f, 0.75f);
  };
  const auto Map = [&](float bx, float by, float bw, float bh) {
    Part(bx, by, bw, bh, 0.22f);
    Part(bx + bw * 0.14f, by + bh * 0.66f, bw * 0.12f, bh * 0.12f, 0.9f);
    UiRing(x + (bx + bw * 0.45f) * u, y + (by + bh * 0.4f) * u, bw * 0.3f * u, bh * 0.22f * u, kScInkButton, 0.0f, u);
  };
  UiFill(x, y, 92 * u, 80 * u, kScBlack, u);
  UiRing(x, y, 92 * u, 80 * u, kScDdRim, u, u);
  if (d.n == LOW_PAGES) {
    for (int i = 0; i < 5; ++i)
      Part(4, 4 + i * 14.8f, 13, 12.8f, i == 1 ? 0.9f : 0.3f);
    Orders(21, 4, 67, 72);
  } else if (d.n == LOW_CONSOLE) {
    Map(4, 4, 41, 41);
    Orders(48, 4, 40, 41);
    for (int i = 0; i < 5; ++i)
      Part(4 + i * 17.0f, 49, 15, 7, i != 0 ? 0.3f : 0.9f);
    for (int i = 0; i < 4; ++i)
      Part(4 + i * 21.3f, 60, 19.8f, 16, 0.3f);
  } else {
    Map(4, 4, 61, 59);
    for (int i = 0; i < 3; ++i)
      Part(69, 4 + i * 20.3f, 19, 18.3f, 0.3f);
    for (int i = 0; i < 8; ++i)
      Part(4 + i * 10.6f, 67, 9.2f, 9, 0.3f);
  }
}

void Cards(float fWidth)
{
  const float fGap = floorf(Sc(9)), w = floorf((fWidth - 2 * fGap) / LOW_VIEWS), h = Sc(164);
  Decl row;
  row.d.layout.childGap = static_cast<uint16_t>(fGap);
  Open(row);
  for (int k = 0; k < LOW_VIEWS; ++k) {
    Decl card;
    card.d.id = Id("lowview", k);
    const bool bOn = k == g_edit.nView, bHot = Over(card.d.id);
    if (bHot)
      SettingsHelp(PortText(kViews[k].pszName), PortText(kViews[k].pszAbout));
    if (Clicked(card.d.id))
      g_edit.nView = k;
    card.d.layout.sizing.width = Fixed(w);
    card.d.layout.sizing.height = Fixed(h);
    card.d.layout.padding = Pad(Fs(13), Fs(12), Fs(10), Fs(8));
    card.d.layout.childGap = Gap(Fs(14));
    ScLook look = bOn ? kScTabOn : bHot ? kScTabHi : kScTab;
    if (bOn)
      look.bot = UiColor{look.bot.r * 0.2f + look.lip.r * 0.8f, look.bot.g * 0.2f + look.lip.g * 0.8f, look.bot.b * 0.2f + look.lip.b * 0.8f, 1.0f};
    card.d.custom.customData = Custom(DrawScRaised, look);
    Open(card);
    Decl pic;
    pic.d.layout.sizing.width = Fixed(Sc(148));
    pic.d.layout.sizing.height = Fixed(Sc(129));
    pic.d.custom.customData = Custom(DrawView, kScButton, 0.0f, k);
    Open(pic);
    Close();
    Decl words;
    words.d.layout.layoutDirection = CLAY_TOP_TO_BOTTOM;
    words.d.layout.sizing.width = Grow();
    words.d.layout.padding = Pad(0, 0, Fs(2), 0);
    words.d.layout.childGap = Gap(Fs(7));
    Open(words);
    Text(PortText(kViews[k].pszName), UI_FACE_BOLD, Fs(23), 0.0f, bOn || bHot ? kScInkHi : kScInkLabel);
    Text(PortText(kViews[k].pszAbout), UI_FACE_TEXT, Fs(20), 0.0f, bOn ? kScInkHi : kScInkButton, -1, 1.15f);
    Close();
    Close();
  }
  Close();
}

bool Check(const char *pszId, const char *pszLabel, const char *pszAbout, bool bOn)
{
  Decl line;
  line.d.id = Id("lowrow", static_cast<int>(pszId[3]));
  line.d.layout.sizing.width = Grow();
  if (Over(line.d.id))
    SettingsHelp(pszLabel, pszAbout);
  Open(line);
  const bool bClicked = SettingsCheck(pszId, 0, pszLabel, bOn, true, false);
  Close();
  return bClicked;
}

}  // namespace

void LowTabOpen(void) { g_edit = g_opened = PortLowNow(); }

void LowTabAccept(void)
{
  if (!Same(g_edit, g_opened))
    PortLowSet(g_edit);
  g_opened = g_edit;
}

void LowTabCancel(void)
{
  if (!Same(PortLowNow(), g_opened))
    PortLowTry(g_opened);
}

void LowTabRestore(void)
{
  if (PortLowScreenHas(NULL, NULL))
    g_edit = PortLowOptions();
}

int LowTabChanges(void)
{
  return (g_edit.bOn != g_opened.bOn) + (g_edit.nView != g_opened.nView) + (g_edit.bWheel != g_opened.bWheel) +
         (g_edit.nFollow != g_opened.nFollow);
}

void LowTab(float fWidth, float, bool bPad)
{
  if (Check("lowon", PortText("Use the lower screen"), PortText("In a game. Off, it stays dark and everything is on the upper screen."),
            g_edit.bOn))
    g_edit.bOn = !g_edit.bOn;
  if (g_edit.bOn) {
    Cards(fWidth);
    SettingsRowWidthSet(fWidth);
    SettingsBoxOpen("lowbox", 0, "");
    Decl row;
    row.d.id = Id("lowrow", 1);
    row.d.layout.sizing.width = Grow();
    row.d.layout.childAlignment.y = CLAY_ALIGN_Y_CENTER;
    if (Over(row.d.id))
      SettingsHelp(PortText("Orders as"),
                   PortText("How the order buttons stand on the lower screen. The order wheel on your controller is the same either way."));
    Open(row);
    Text(PortText("Orders as"), UI_FACE_BOLD, Fs(23), 0.0f, kScInkLabel);
    Spacer();
    const int n = SettingsRadios("loworders", 0, {"3 x 3", PortText("A wheel")}, g_edit.bWheel ? 1 : 0, true, false, false,
                                 floorf(SettingsRowWidth() * 0.4f));
    if (n >= 0)
      g_edit.bWheel = n == 1;
    Close();
    if (bPad)
      PadTurnRow(PortText(kViews[g_edit.nView].pszTurn));
    if (g_edit.nView != LOW_CONSOLE) {
      const bool bFollows = PortLowFollows(g_edit);
      if (Check("lowfollow", PortText("Show orders when I select units"),
                PortText("Select nothing and the map comes back. Off, you change what is shown yourself."), bFollows))
        g_edit.nFollow = bFollows ? 0 : 1;
    }
    Close();
  }
  // over a game it is worn as it is chosen
  if (SettingsInGame() && !Same(PortLowNow(), g_edit))
    PortLowTry(g_edit);
}

}  // namespace Front
