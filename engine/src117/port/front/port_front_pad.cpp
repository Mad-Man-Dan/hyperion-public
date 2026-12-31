// port_front_pad.cpp -- the Controller half of Settings' Controls tab: a card for each ready-made
// scheme, a controller drawn with the buttons lit as they are pressed, how it feels, and what each
// stick and button does. As on every tab, nothing applies until Accept (port_pad.h, PortPadSet).
#include <windows.h>
#include <math.h>
#include <algorithm>
#include <string>
#include <vector>
#include <SDL3/SDL.h>
#include "port_frontkit.h"
#include "port_front_internal.h"
#include "port_ui.h"
#include "../gameplay/port_pad.h"
#include "../hud/port_low.h"
#include "../platform/port_lowscreen.h"

using namespace FrontKit;

namespace Front {

namespace {

PortPadScheme g_edit, g_opened;  // as the tab shows it, and as it was when Settings opened
PortPadMenus g_menus, g_menusOpened;
bool g_bLow;        // there is a lower screen in use, whose page a button turns
int g_nWithShown;   // the Buttons page: the button held, -1 none, or PAD_BUTTONS to add another
float g_fPageScroll, g_fPageMax;
float g_fLeftScroll, g_fLeftMax, g_fRightScroll, g_fRightMax;
int g_nFeelDrag = -1;
uint32_t g_nDropId;  // the pulldown that is open, 0 none
int g_nDropFirst;
PortPadRule g_add = {PAD_WEST, PAD_HOLD, -1, PAD_ACT_NONE};  // the row being added

const struct {
  const char *pszName, *pszAbout;
} kSchemes[PAD_SCHEMES] = {
    {PT_("One job a button"), PT_("One button selects, one sends, one attacks.")},
    {PT_("Order panel"), PT_("The d-pad moves a light on the command buttons, and one button gives the lit order.")},
    {PT_("Like a mouse"), PT_("One button is the left click, one the right.")}};

const struct {
  const char *pszName, *pszAbout;
} kFeels[PAD_FEELS] = {
    {PT_("How long a hold is"), PT_("A button held longer than this does its other job.")},
    {PT_("How quick \xE2\x80\x9Ctwice\xE2\x80\x9D is"), PT_("Two presses within this time count as twice.")},
    {PT_("Map speed"), PT_("How fast a stick moves the map.")},
    {PT_("Pointer speed"), PT_("How fast a stick moves the pointer.")},
    {PT_("Stick dead zone"), PT_("How far a stick is pushed before it counts. More if the pointer creeps by itself.")},
    {PT_("Pull towards units"), PT_("The pointer slows over a unit, and goes to one you stop near.")}};

const char *const kUses[PAD_STICK_USES] = {PT_("Nothing"), PT_("Move the pointer"), PT_("Move the map under a fixed aim"),
                                           PT_("Move the map")};

UiColor Faint(UiColor c, float a) { return UiColor{c.r, c.g, c.b, a}; }

// A ready-made scheme as this device wears it.
PortPadScheme Ready(int nScheme)
{
  return g_bLow ? PortPadTurning(PortPadReady(nScheme)) : PortPadReady(nScheme);
}

bool Differs(void)
{
  PortPadScheme now = g_edit;
  now.nNames = PAD_NAMES_AUTO;
  return now != Ready(g_edit.nReady);
}

void SchemePick(int nScheme)
{
  const int nNames = g_edit.nNames;
  g_edit = Ready(nScheme);
  g_edit.nNames = nNames;
}

std::string Name(int nButton) { return PortPadButtonName(g_edit, nButton); }

// ---------------------------------------------------------------------------
// The picture.

void DrawPad(float x, float y, float w, float h, void *)
{
  const unsigned nDown = PortPadConnected() ? PortPadButtonsDown() : 0;
  const auto Lit = [nDown](int n) { return (nDown >> n & 1) != 0; };
  const float u = (std::min)(w / 300, h / 168), ox = x + (w - 300 * u) / 2, oy = y + (h - 168 * u) / 2;
  const auto Shape = [&](float bx, float by, float bw, float bh, float r, bool bLit) {
    UiFill(ox + bx * u, oy + by * u, bw * u, bh * u, bLit ? Faint(kGold, 0.85f) : Faint(kScBlack, 0.55f), r * u);
    UiRing(ox + bx * u, oy + by * u, bw * u, bh * u, bLit ? kGold : kScDdRim, r * u, (std::max)(1.0f, 1.3f * u));
  };
  const auto Label = [&](float cx, float cy, float fSize, bool bLit, const char *psz) {
    const float f = fSize * u;
    UiText(ox + cx * u - UiTextWidth(UI_FACE_BOLD, f, 0, psz) / 2, oy + cy * u + f * 0.36f, UI_FACE_BOLD, f, 0,
           bLit ? kScBlack : kScInkHi, psz);
  };
  // triggers and shoulders, the body with its grips, then what is on it
  for (int i = 0; i < 2; ++i) {
    const float bx = i == 0 ? 52.0f : 196.0f;
    Shape(bx + 6, 2, 40, 16, 6, Lit(PAD_LT + i));
    Label(bx + 26, 10, 9, Lit(PAD_LT + i), Name(PAD_LT + i).c_str());
    Shape(bx, 20, 52, 13, 5, Lit(PAD_LB + i));
    Label(bx + 26, 26.5f, 9, Lit(PAD_LB + i), Name(PAD_LB + i).c_str());
  }
  // one outline round the three: the rims first, then the fills inside them
  static const float kBody[3][5] = {{32, 52, 66, 112, 31}, {202, 52, 66, 112, 31}, {40, 36, 220, 88, 34}};
  const float t = (std::max)(1.0f, 1.3f * u);
  for (const auto &b : kBody)
    UiFill(ox + b[0] * u, oy + b[1] * u, b[2] * u, b[3] * u, Faint(kScDdRim, 1.0f), b[4] * u);
  for (const auto &b : kBody)
    UiFill(ox + b[0] * u + t, oy + b[1] * u + t, b[2] * u - 2 * t, b[3] * u - 2 * t, Faint(kScFillSolid, 1.0f), b[4] * u - t);
  // the sticks lean as they are pushed
  for (int i = 0; i < PAD_STICKS; ++i) {
    const float cx = i == PAD_LS ? 78.0f : 182.0f, cy = i == PAD_LS ? 66.0f : 98.0f;
    Shape(cx - 17, cy - 17, 34, 34, 17, false);
    Shape(cx - 11, cy - 11, 22, 22, 11, Lit(i == PAD_LS ? PAD_L3 : PAD_R3));
  }
  Shape(112, 83, 11, 14, 2.5f, Lit(PAD_UP));
  Shape(112, 100, 11, 14, 2.5f, Lit(PAD_DOWN));
  Shape(101, 93, 14, 11, 2.5f, Lit(PAD_LEFT));
  Shape(120, 93, 14, 11, 2.5f, Lit(PAD_RIGHT));
  Shape(128, 58, 12, 8, 4, Lit(PAD_SELECT));
  Shape(160, 58, 12, 8, 4, Lit(PAD_START));
  static const struct {
    int n;
    float x, y;
  } kFaces[] = {{PAD_NORTH, 222, 49}, {PAD_WEST, 206, 65}, {PAD_EAST, 238, 65}, {PAD_SOUTH, 222, 81}};
  for (const auto &f : kFaces) {
    const int n = PortPadPlace(g_edit, f.n);  // the pairs trade, so this is the button at that place too
    Shape(f.x - 8.5f, f.y - 8.5f, 17, 17, 8.5f, Lit(n));
    const std::string s = Name(n);
    if (s.size() == 1)
      Label(f.x, f.y, 10, Lit(n), s.c_str());
  }
}

// ---------------------------------------------------------------------------
// The pieces.

// A pulldown as Settings draws its own: the choice picked, or -1. One is open at a time, over what
// is under it, above its button where there is no room below.
int Drop(Clay_ElementId id, const std::vector<std::string> &words, int nAt, float fWidth)
{
  const bool bBig = SettingsBig();
  const int kShown = bBig ? 7 : 11, nWords = static_cast<int>(words.size()), nShown = (std::min)(nWords, kShown);
  int nPicked = -1;
  const UiFace face = bBig ? UI_FACE_BOLD : UI_FACE_WIDE;
  const float fText = Fs(bBig ? 23.0f : 15.0f), fRow = bBig ? 55.0f : 27.0f;
  const bool bOpen = g_nDropId == id.id, bHot = Over(id) || bOpen;
  if (Clicked(id)) {
    g_nDropId = bOpen ? 0 : id.id;
    g_nDropFirst = SDL_clamp(nAt - nShown / 2, 0, nWords - nShown);
  }
  PadSee(id, PortText("Open"));
  Decl dd;
  dd.d.id = id;
  dd.d.layout.sizing.width = Fixed(fWidth);
  dd.d.layout.sizing.height = Fixed(Sc(bBig ? 60.0f : 38.0f));
  dd.d.layout.padding = Pad(Fs(13), Fs(42), 0, 0);
  dd.d.layout.childAlignment.y = CLAY_ALIGN_Y_CENTER;
  dd.d.custom.customData = Custom(DrawScRaised, bHot ? kScDropHi : kScDrop, 0.0f, bOpen ? 2 : 1);
  Open(dd);
  Text(Keep(Elide(nAt >= 0 && nAt < nWords ? words[nAt] : std::string(), face, fText, fWidth - UiPx(Fs(58)))),
       face, fText, 0.0f, bHot ? kScInkHi : kScInkButton);
  if (bOpen) {
    const Clay_ElementData e = Clay_GetElementData(id);
    const Clay_ElementData all = Clay_GetElementData(Id(bBig ? "setdlg" : "padtab"));
    const bool bUp = e.found && all.found && e.boundingBox.y > all.boundingBox.y + all.boundingBox.height * 0.55f;
    Decl list;
    list.d.id = Id("paddroplist");
    list.d.layout.layoutDirection = CLAY_TOP_TO_BOTTOM;
    list.d.layout.sizing.width = Fixed(fWidth);
    list.d.layout.padding = Pad(Fs(10), Fs(10), Fs(10), Fs(10));
    list.d.floating.attachTo = CLAY_ATTACH_TO_PARENT;
    list.d.floating.attachPoints.element = bUp ? CLAY_ATTACH_POINT_LEFT_BOTTOM : CLAY_ATTACH_POINT_LEFT_TOP;
    list.d.floating.attachPoints.parent = bUp ? CLAY_ATTACH_POINT_LEFT_TOP : CLAY_ATTACH_POINT_LEFT_BOTTOM;
    list.d.floating.offset.y = Sc(bUp ? -4.0f : 4.0f);
    list.d.floating.zIndex = 80;
    const ScLook menu = {kScMenuFill, kScMenuFill, kScMenuRim, kScMenuFill, kScBlack, 6};
    list.d.custom.customData = Custom(DrawScBox, menu);
    Open(list);
    const PadList layer;
    g_nDropFirst = SDL_clamp(g_nDropFirst + WheelRows(list.d.id), 0, nWords - nShown);
    g_nWheel = 0;
    if (nWords > nShown) {
      Decl bar = Floating(NULL, 0, -Sc(3), Sc(10) + Sc(fRow) * nShown * g_nDropFirst / nWords, 81,
                          CLAY_ATTACH_POINT_RIGHT_TOP, CLAY_ATTACH_POINT_RIGHT_TOP);
      bar.d.layout.sizing.width = Fixed(Sc(4));
      bar.d.layout.sizing.height = Fixed(Sc(fRow) * nShown * nShown / nWords);
      bar.d.backgroundColor = Col(kScKnob);
      bar.d.floating.pointerCaptureMode = CLAY_POINTER_CAPTURE_MODE_PASSTHROUGH;
      Open(bar);
      Close();
    }
    for (int k = g_nDropFirst; k < g_nDropFirst + nShown; ++k) {
      const Clay_ElementId oid = Id("paddropopt", k);
      const bool bLit = Over(oid) || k == nAt;
      if (k == nAt)
        PadStart(oid);
      if (Clicked(oid)) {
        nPicked = k;
        g_nDropId = 0;
      }
      Decl o;
      o.d.id = oid;
      o.d.layout.sizing.width = Grow();
      o.d.layout.sizing.height = Fixed(Sc(fRow));
      o.d.layout.padding = Pad(Fs(14), Fs(8), 0, 0);
      o.d.layout.childAlignment.y = CLAY_ALIGN_Y_CENTER;
      o.d.cornerRadius.topLeft = Sc(3);
      if (k == nAt)
        o.d.backgroundColor = Col(kScMenuSel);
      Open(o);
      Text(Keep(Elide(words[k], face, fText, fWidth - UiPx(Fs(44)))), face, fText, 0.0f,
           bLit ? kScInkHi : kScInkMenu);
      Close();
    }
    Close();
  }
  Close();
  return nPicked;
}

void RowOpen(int nIndex, const std::string &label, const std::string &about, bool bLit = false)
{
  Decl g;
  g.d.id = Id("padrow", nIndex);
  g.d.layout.sizing.width = Grow();
  g.d.layout.childGap = Gap(Fs(8));
  g.d.layout.childAlignment.y = CLAY_ALIGN_Y_CENTER;
  if (SettingsBig())
    g.d.layout.sizing.height.size.minMax.min = Sc(60);
  if (Over(g.d.id))
    SettingsHelp(label.c_str(), about.c_str());
  Open(g);
  Decl l;
  l.d.layout.sizing.width = Grow();
  Open(l);
  Text(Keep(label), UI_FACE_BOLD, Fs(SettingsSize(17, 23)), 0.0f, bLit ? kGold : kScInkLabel, -1, 1.15f);
  Close();
}

void RowsOpen(void)
{
  Decl rows;
  rows.d.layout.layoutDirection = CLAY_TOP_TO_BOTTOM;
  rows.d.layout.sizing.width = Grow();
  rows.d.layout.childGap = Gap(Fs(8));
  Open(rows);
}

float DropWidth(void) { return floorf(SettingsRowWidth() * 0.58f); }

const std::vector<std::string> &ActWords(void)
{
  static std::vector<std::string> s_words;
  s_words.clear();
  for (int i = 0; i < PAD_ACTS; ++i)
    s_words.push_back(PortPadActName(i));
  return s_words;
}

std::string RuleName(int nButton, int nHow)
{
  // {0} a controller's button
  return nHow == PAD_HOLD    ? PortTextF("{0}, held", {Name(nButton)})
         : nHow == PAD_TWICE ? PortTextF("{0}, twice", {Name(nButton)})
                             : Name(nButton);
}

// What a press does set; "Nothing" takes the press away.
void RuleSet(const PortPadRule &r)
{
  const int n = PortPadRuleOf(g_edit, r.nButton, r.nHow, r.nWith);
  if (n >= 0 && r.nAct != PAD_ACT_NONE)
    g_edit.rules[n].nAct = r.nAct;
  else if (n >= 0)
    g_edit.rules.erase(g_edit.rules.begin() + n);
  else if (r.nAct != PAD_ACT_NONE)
    g_edit.rules.push_back(r);
}

void RuleRow(const PortPadRule &r, unsigned nDown)
{
  const int nIndex = (r.nWith + 1) * PAD_BUTTONS * PAD_HOWS + r.nButton * PAD_HOWS + r.nHow;
  RowOpen(nIndex, RuleName(r.nButton, r.nHow), PortPadActAbout(r.nAct), (nDown >> r.nButton & 1) != 0);
  const int n = Drop(Id("padrule", nIndex), ActWords(), r.nAct, DropWidth());
  if (n >= 0)
    RuleSet({r.nButton, r.nHow, r.nWith, n});
  Close();
}

bool IsWith(int nButton)
{
  for (const PortPadRule &r : g_edit.rules)
    if (r.nWith == nButton)
      return true;
  return false;
}

// The presses with one button held, or none (-1): a button with no press yet has an empty row.
// pOnly the ones of that group, with a row for each.
struct ButtonGroup {
  const char *pszName;
  std::vector<int> buttons;
};

void RuleRows(int nWith, const ButtonGroup *pOnly = NULL)
{
  const unsigned nDown = PortPadButtonsDown();
  const std::vector<PortPadRule> rules = g_edit.rules;  // a row may change them
  RowsOpen();
  for (int i = 0; i < PAD_BUTTONS; ++i) {
    if (pOnly != NULL && std::find(pOnly->buttons.begin(), pOnly->buttons.end(), i) == pOnly->buttons.end())
      continue;
    bool bAny = false;
    for (int nHow = 0; nHow < PAD_HOWS; ++nHow)
      for (const PortPadRule &r : rules)
        if (r.nButton == i && r.nHow == nHow && r.nWith == nWith) {
          RuleRow(r, nDown);
          bAny = true;
        }
    if (!bAny && i != nWith && (nWith < 0 || pOnly != NULL) && !IsWith(i))
      RuleRow({i, PAD_PRESS, nWith, PAD_ACT_NONE}, nDown);
  }
  Close();
}

void StickRows(void)
{
  std::vector<std::string> words;
  for (const char *psz : kUses)
    words.push_back(PortText(psz));
  for (int i = 0; i < PAD_STICKS; ++i) {
    RowOpen(5000 + i, i == PAD_LS ? PortText("Left stick") : PortText("Right stick"),
            PortText("What the stick moves in a game. In the menus the left one moves the pointer and the right one scrolls."));
    const int n = Drop(Id("padstick", i), words, g_edit.anStick[i], DropWidth());
    if (n >= 0)
      g_edit.anStick[i] = n;
    Close();
  }
}

void SticksBox(int nBox)
{
  SettingsBoxOpen("padbox", nBox, PortText("Sticks"));
  RowsOpen();
  StickRows();
  Close();
  Close();
}

const std::vector<std::string> &NameWords(void)
{
  static std::vector<std::string> s_words;
  s_words = {PortTextC("button names", "Auto"), "Xbox", "Nintendo", "PlayStation"};
  return s_words;
}

void ButtonsBox(int nBox)
{
  SettingsBoxOpen("padbox", nBox, PortText("Buttons"));
  Decl how;
  how.d.id = Id("padnamesrow");
  how.d.layout.sizing.width = Grow();
  if (Over(how.d.id))
    SettingsHelp(PortText("Names of the buttons"),
                 PortText("Hyperion goes by the controller you connect. Change it if the letters are not yours."));
  Open(how);
  const int n = SettingsRadios("padnames", 0, NameWords(), g_edit.nNames, true, false, false);
  if (n >= 0)
    g_edit.nNames = n;
  Close();
  RuleRows(-1);
  Close();
}

void AddBox(int nBox)
{
  SettingsBoxOpen("padbox", nBox, PortText("Add another"));
  RowsOpen();
  std::vector<std::string> buttons, with = {PortTextC("held button", "Nothing else")};
  std::vector<int> anWith = {-1};
  for (int i = 0; i < PAD_BUTTONS; ++i) {
    buttons.push_back(Name(i));
    if (i != g_add.nButton) {
      with.push_back(Name(i));
      anWith.push_back(i);
    }
  }
  RowOpen(5100, PortText("Button"), PortText("The button to give another job."));
  int n = Drop(Id("padaddbutton"), buttons, g_add.nButton, DropWidth());
  if (n >= 0) {
    g_add.nButton = n;
    if (g_add.nWith == n)
      g_add.nWith = -1;
  }
  Close();
  RowOpen(5101, PortText("How"), PortText("Pressed, held down, or pressed twice."));
  Decl radios;
  radios.d.layout.sizing.width = Fixed(DropWidth());
  Open(radios);
  n = SettingsRadios("padaddhow", 0,
                     {PortTextC("button press", "Press"), PortTextC("button press", "Hold"), PortTextC("button press", "Twice")},
                     g_add.nHow, true, false, false, DropWidth());
  if (n >= 0)
    g_add.nHow = n;
  Close();
  Close();
  RowOpen(5102, PortText("While holding"), PortText("With that button down, the others can do something else."));
  n = Drop(Id("padaddwith"), with,
           static_cast<int>(std::find(anWith.begin(), anWith.end(), g_add.nWith) - anWith.begin()), DropWidth());
  if (n >= 0)
    g_add.nWith = anWith[n];
  Close();
  RowOpen(5103, PortText("Does"), PortPadActAbout(g_add.nAct));
  n = Drop(Id("padaddact"), ActWords(), g_add.nAct, DropWidth());
  if (n >= 0)
    g_add.nAct = n;
  Close();
  const int nHad = PortPadRuleOf(g_edit, g_add.nButton, g_add.nHow, g_add.nWith);
  if (nHad >= 0 && g_add.nAct != PAD_ACT_NONE)
    // {0} what a button does now
    SettingsWhy(Keep(PortTextF("That is {0} now. Add puts the new one in its place.",
                               {PortPadActName(g_edit.rules[nHad].nAct)})));
  Decl add;
  add.d.id = Id("padadd");
  add.d.layout.sizing.width = Fixed(SettingsTextWidth(PortText("Add"), UI_FACE_TEXT, SettingsSize(16, 21)) + UiPx(Fs(SettingsSize(60, 120))));
  add.d.layout.sizing.height = Fixed(Sc(SettingsSize(38, 60)));
  if (ScMini(add, PortText("Add"), 0, g_add.nAct != PAD_ACT_NONE)) {
    RuleSet(g_add);
    g_add.nAct = PAD_ACT_NONE;
  }
  Close();
  Close();
}

std::string FeelText(int i, float f)
{
  char sz[32];
  if (i == PAD_FEEL_HOLD || i == PAD_FEEL_TWICE)
    snprintf(sz, sizeof sz, "%d ms", static_cast<int>(lroundf(f * 1000)));
  else if (i == PAD_FEEL_MAP || i == PAD_FEEL_POINTER)
    snprintf(sz, sizeof sz, "\xC3\x97%.1f", f);
  else if (i == PAD_FEEL_PULL && f < 0.05f)
    return PortText("Off");
  else
    snprintf(sz, sizeof sz, "%d %%", static_cast<int>(lroundf(f * 100)));
  return sz;
}

void FeelBox(int nBox)
{
  SettingsBoxOpen("padbox", nBox, SettingsBig() ? "" : PortText("How it feels"));
  if (!g_bDown)
    g_nFeelDrag = -1;
  for (int i = 0; i < PAD_FEELS; ++i) {
    const PortPadFeel &r = kPortPadFeels[i];
    float &f = g_edit.afFeel[i];
    RowOpen(5200 + i, PortText(kFeels[i].pszName), PortText(kFeels[i].pszAbout));
    const Clay_ElementId id = Id("padfeel", i);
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
    sl.d.layout.sizing.width = Fixed(floorf(SettingsRowWidth() * SettingsSize(0.36f, 0.5f)));
    sl.d.layout.sizing.height = Fixed(Sc(SettingsSize(32, 56)));
    sl.d.custom.customData = Custom(SettingsBig() ? DrawBigSlider : DrawScSlider, kScButton, (f - r.fLeast) / (r.fMost - r.fLeast),
                                    Over(id) || g_nFeelDrag == i ? 1 : 0);
    Open(sl);
    Close();
    Decl value;
    value.d.layout.sizing.width = Fixed(Sc(SettingsSize(66, 96)));
    value.d.layout.childAlignment.x = CLAY_ALIGN_X_RIGHT;
    Open(value);
    Text(Keep(FeelText(i, f)), UI_FACE_BOLD, Fs(SettingsSize(17, 23)), 0.0f, kScInkHi);
    Close();
    Close();
  }
  Close();
}

void SchemeCards(float fWidth)
{
  const float fGap = Sc(14), w = floorf((fWidth - fGap * (PAD_SCHEMES - 1)) / PAD_SCHEMES);
  Decl row;
  row.d.layout.childGap = static_cast<uint16_t>(lroundf(fGap));
  Open(row);
  const bool bChanged = Differs();
  for (int k = 0; k < PAD_SCHEMES; ++k) {
    Decl card;
    card.d.id = Id("padscheme", k);
    const bool bOn = k == g_edit.nReady, bHot = Over(card.d.id);
    if (bHot)
      SettingsHelp(PortText(kSchemes[k].pszName), PortText("Click to start from it. Every button can be changed after."));
    if (Clicked(card.d.id) && (!bOn || bChanged))
      SchemePick(k);
    card.d.layout.layoutDirection = CLAY_TOP_TO_BOTTOM;
    card.d.layout.sizing.width = Fixed(w);
    card.d.layout.sizing.height = Fixed(Sc(88));
    card.d.layout.padding = Pad(Fs(16), Fs(14), Fs(10), Fs(8));
    card.d.layout.childGap = Gap(Fs(5));
    card.d.layout.childAlignment.y = CLAY_ALIGN_Y_CENTER;
    card.d.custom.customData = Custom(DrawScRaised, bOn ? kScTabOn : bHot ? kScTabHi : kScTab);
    Open(card);
    Text(Keep(Elide(PortText(kSchemes[k].pszName), UI_FACE_WIDE, Fs(16), w - UiPx(Fs(32)))), UI_FACE_WIDE, Fs(16), 0.0f,
         bOn || bHot ? kScInkHi : kScInkButton);
    if (bOn && bChanged)
      Text(PortText("Changed by you"), UI_FACE_TEXT, Fs(14), 0.0f, kGold);
    else
      Text(PortText(kSchemes[k].pszAbout), UI_FACE_TEXT, Fs(14), 0.0f, kScInkMenu, -1, 1.15f);
    Close();
  }
  Close();
}

// ---------------------------------------------------------------------------
// The pages of a small screen's Settings.

const ButtonGroup kGroups[] = {{PT_("The four at the right"), {PAD_SOUTH, PAD_EAST, PAD_WEST, PAD_NORTH}},
                               {PT_("Shoulders"), {PAD_LB, PAD_RB, PAD_LT, PAD_RT}},
                               {PT_("D-pad"), {PAD_UP, PAD_DOWN, PAD_LEFT, PAD_RIGHT}},
                               {PT_("The others"), {PAD_L3, PAD_R3, PAD_SELECT, PAD_START}}};

Decl Column(float fWidth, float fGap)
{
  Decl d;
  d.d.layout.layoutDirection = CLAY_TOP_TO_BOTTOM;
  d.d.layout.sizing.width = Fixed(fWidth);
  d.d.layout.childGap = Gap(Fs(fGap));
  return d;
}

// A button's cap with its name, and what a press of it does.
void Cap(int nButton)
{
  Decl row;
  row.d.layout.childGap = Gap(Fs(12));
  row.d.layout.childAlignment.y = CLAY_ALIGN_Y_CENTER;
  row.d.layout.sizing.width = Grow();
  Open(row);
  Decl cap;
  cap.d.layout.sizing.width = Fixed(Sc(66));
  cap.d.layout.sizing.height = Fixed(Sc(36));
  cap.d.layout.childAlignment.x = CLAY_ALIGN_X_CENTER;
  cap.d.layout.childAlignment.y = CLAY_ALIGN_Y_CENTER;
  cap.d.cornerRadius = {Sc(17), Sc(17), Sc(17), Sc(17)};
  cap.d.border = Border(kScDdRim, Fs(2), Fs(2), Fs(2), Fs(2));
  Open(cap);
  Text(Keep(Name(nButton)), UI_FACE_BOLD, Fs(19), 0.0f, kScInkHi);
  Close();
  const int n = PortPadRuleOf(g_edit, nButton, PAD_PRESS, -1);
  const std::string does = n >= 0 ? PortPadActName(g_edit.rules[n].nAct) : PortPadActName(PAD_ACT_NONE);
  Text(Keep(Elide(does, UI_FACE_TEXT, Fs(21), SettingsRowWidth() / 2 - Sc(100))), UI_FACE_TEXT, Fs(21), 0.0f,
       n >= 0 ? kScInkButton : kScInkOff);
  Close();
}

void LayoutPage(float fWidth, float fHeight)
{
  Decl cols;
  cols.d.layout.childGap = Gap(Fs(18));
  Open(cols);
  const float fList = Sc(346), fRest = fWidth - fList - UiPx(Fs(18));
  Decl left = Column(fList, 7);
  left.d.layout.sizing.height = Fixed(fHeight);
  Open(left);
  Text(PortText("Ready-made"), UI_FACE_WIDE, Fs(22), 0.0f, kScInkHead);
  std::vector<std::string> names;
  for (const auto &s : kSchemes)
    names.push_back(PortText(s.pszName));
  const int nPick = SettingsList("padscheme", names, g_edit.nReady, fList);
  if (nPick >= 0 && nPick != g_edit.nReady)
    SchemePick(nPick);
  Decl gap;
  gap.d.layout.sizing.height = Grow();
  Open(gap);
  Close();
  const std::string device = PortPadDevice();
  Text(!PortPadConnected() ? PortText("No controller is connected.")
       : device.empty()    ? PortText("A controller is connected.")
                           : Keep(device),
       UI_FACE_TEXT, Fs(19), 0.0f, PortPadConnected() ? kScInkMenu : kGold, -1, 1.15f);
  Close();

  Open(Column(fRest, 10));
  SettingsRowWidthSet(fRest);
  const bool bChanged = Differs();
  Decl head;
  head.d.layout.sizing.width = Grow();
  head.d.layout.sizing.height = Fixed(Sc(56));
  head.d.layout.childAlignment.y = CLAY_ALIGN_Y_CENTER;
  Open(head);
  Text(PortText(kSchemes[g_edit.nReady].pszName), UI_FACE_WIDE, Fs(29), 0.0f, kScInkHi);
  Spacer();
  if (bChanged) {
    Decl b;
    b.d.id = Id("padback");
    b.d.layout.sizing.width = Fixed(SettingsTextWidth(PortText("Put it back"), UI_FACE_BOLD, 21) + UiPx(Fs(56)));
    b.d.layout.sizing.height = Fixed(Sc(54));
    if (ScMini(b, PortText("Put it back"), 0))
      SchemePick(g_edit.nReady);
  }
  Close();
  Text(bChanged ? PortText("Changed by you") : PortText(kSchemes[g_edit.nReady].pszAbout), UI_FACE_TEXT, Fs(21), 0.0f,
       bChanged ? kGold : kScInkButton, -1, 1.2f);
  SettingsBoxOpen("padbox", 0, "");
  for (int i = 0; i < 4; ++i) {
    Decl pair;
    pair.d.layout.sizing.width = Grow();
    Open(pair);
    Cap(kGroups[0].buttons[i]);
    Cap(kGroups[1].buttons[i]);
    Close();
  }
  Close();
  SettingsBoxOpen("padbox", 1, "");
  RowOpen(5300, PortText("Names of the buttons"),
          PortText("Hyperion goes by the controller you connect. Change it if the letters are not yours."));
  const int n = SettingsRadios("padnames", 0, NameWords(), g_edit.nNames, true, false, false, DropWidth());
  if (n >= 0)
    g_edit.nNames = n;
  Close();
  StickRows();
  Close();
  Close();
  Close();
}

void ButtonsPage(float fWidth)
{
  std::vector<std::string> words = {PortText("On its own")};
  std::vector<int> anWith = {-1};
  for (int i = 0; i < PAD_BUTTONS; ++i)
    if (IsWith(i)) {
      words.push_back(PortTextF("While {0} is held", {Name(i)}));
      anWith.push_back(i);
    }
  words.push_back(PortText("Add another"));
  anWith.push_back(PAD_BUTTONS);
  int nAt = 0;
  for (size_t i = 0; i < anWith.size(); ++i)
    nAt = anWith[i] == g_nWithShown ? static_cast<int>(i) : nAt;
  const int nPick = SettingsRadios("padwith", 0, words, nAt, true, false, false, fWidth);
  if (nPick >= 0 && nPick != nAt) {
    g_nWithShown = anWith[nPick];
    g_fPageScroll = 0.0f;
  }
  // the open list has the wheel, not the page under it
  const int nWheel = g_nWheel;
  if (g_nDropId != 0)
    g_nWheel = 0;
  ScrollOpen("padpage", "padpagerows", fWidth, g_fPageScroll, g_fPageMax);
  if (g_nDropId != 0)
    g_nWheel = nWheel;
  if (anWith[nAt] == PAD_BUTTONS) {
    SettingsRowWidthSet(fWidth);
    AddBox(3);
  } else {
    const float fGap = Sc(14), fCol = floorf((fWidth - fGap) / 2);
    SettingsRowWidthSet(fCol);
    Decl cols;
    cols.d.layout.childGap = static_cast<uint16_t>(fGap);
    Open(cols);
    for (int c = 0; c < 2; ++c) {
      Open(Column(fCol, 14));
      for (int g = c * 2; g < c * 2 + 2; ++g) {
        SettingsBoxOpen("padbox", 20 + g, PortText(kGroups[g].pszName));
        RuleRows(anWith[nAt], &kGroups[g]);
        Close();
      }
      Close();
    }
    Close();
  }
  ScrollClose();
  ScrollBar("padpage", "padpagerows", g_fPageScroll, g_fPageMax);
}

const struct {
  const char *pszName, *pszAbout;
} kMenus[PAD_MENUS] = {
    {PT_("Press what is chosen"), PT_("Presses the button or opens the row the light is on.")},
    {PT_("Back, Cancel"), PT_("Goes back a screen, or closes a window without keeping anything.")},
    {PT_("The gold button"), PT_("The main button of any screen, such as Start Game or Accept.")},
    {PT_("The second button"), PT_("Load Game, Restore Defaults and the like.")},
    {PT_("Section or tab before"), PT_("Steps along the bar at the top, or a screen\xE2\x80\x99s own tabs.")},
    {PT_("Section or tab after"), PT_("Steps along the bar at the top, or a screen\xE2\x80\x99s own tabs.")},
    {PT_("Page or episode before"), PT_("Moves a long list by a page, or goes to the episode before.")},
    {PT_("Page or episode after"), PT_("Moves a long list by a page, or goes to the next episode.")},
    {PT_("Profile"), PT_("Opens the profile card.")},
    {PT_("The Menu"), PT_("Opens the Menu, in a game and out of one.")}};

void MenusPage(float fWidth)
{
  Decl line;
  line.d.id = Id("padmenusrow");
  line.d.layout.sizing.width = Grow();
  const char *pszOn = PortText("Use the controller\xE2\x80\x99s buttons in the menus");
  if (Over(line.d.id))
    SettingsHelp(pszOn, PortText("Off, the controller only moves the pointer and clicks."));
  Open(line);
  if (SettingsCheck("padmenuson", 0, pszOn, g_menus.bOn, true, false))
    g_menus.bOn = !g_menus.bOn;
  Close();
  if (!g_menus.bOn)
    return;
  static const int kPress[] = {PAD_SOUTH, PAD_EAST, PAD_WEST, PAD_NORTH, PAD_LB, PAD_RB,
                               PAD_LT,    PAD_RT,   PAD_L3,   PAD_R3,    PAD_SELECT, PAD_START};
  std::vector<std::string> words;
  for (int n : kPress)
    words.push_back(PortPadButtonName(g_edit, n));
  const float fGap = Sc(14), fCol = floorf((fWidth - fGap) / 2);
  SettingsRowWidthSet(fCol);
  Decl cols;
  cols.d.layout.childGap = static_cast<uint16_t>(fGap);
  Open(cols);
  for (int c = 0; c < 2; ++c) {
    Open(Column(fCol, 0));
    SettingsBoxOpen("padbox", 30 + c, "");
    for (int i = c * 5; i < c * 5 + 5; ++i) {
      RowOpen(5400 + i, PortText(kMenus[i].pszName), PortText(kMenus[i].pszAbout));
      int nAt = 0;
      for (int k = 0; k < static_cast<int>(words.size()); ++k)
        nAt = kPress[k] == g_menus.anButton[i] ? k : nAt;
      const int n = Drop(Id("padmenu", i), words, nAt, floorf(SettingsRowWidth() * 0.48f));
      if (n >= 0) {
        // the one that had it takes this one's, so none is left without
        for (int &nHas : g_menus.anButton)
          if (nHas == kPress[n])
            nHas = g_menus.anButton[i];
        g_menus.anButton[i] = kPress[n];
      }
      Close();
    }
    Close();
    Close();
  }
  Close();
}

}  // namespace

void PadTurnRow(const char *pszLabel)
{
  int nAt = -1;
  std::vector<std::string> words;
  for (int i = 0; i < PAD_BUTTONS; ++i)
    words.push_back(Name(i));
  for (const PortPadRule &r : g_edit.rules)
    if (r.nAct == PAD_ACT_LOWNEXT && r.nWith < 0)
      nAt = r.nButton;
  RowOpen(5500, pszLabel, PortText("The button that does it. The one that had the button before takes this one\xE2\x80\x99s."));
  const int n = Drop(Id("padturn"), words, nAt, floorf(SettingsRowWidth() * 0.4f));
  if (n >= 0 && n != nAt) {
    const int nHad = PortPadRuleOf(g_edit, n, PAD_PRESS, -1), nHadAct = nHad >= 0 ? g_edit.rules[nHad].nAct : PAD_ACT_NONE;
    for (PortPadRule &r : g_edit.rules)
      if (r.nAct == PAD_ACT_LOWNEXT)
        r.nAct = PAD_ACT_NONE;
    if (nAt >= 0)
      RuleSet({nAt, PAD_PRESS, -1, nHadAct});
    RuleSet({n, PAD_PRESS, -1, PAD_ACT_LOWNEXT});
    for (size_t i = g_edit.rules.size(); i-- != 0;)
      if (g_edit.rules[i].nAct == PAD_ACT_NONE)
        g_edit.rules.erase(g_edit.rules.begin() + static_cast<long>(i));
  }
  Close();
}

void PadRowOpen(int nIndex, const std::string &label, const std::string &about) { RowOpen(nIndex, label, about); }

int PadPull(const char *pszId, int nIndex, const std::vector<std::string> &words, int nAt, float fWidth)
{
  return Drop(Id(pszId, nIndex), words, nAt, fWidth);
}

void PadTabPage(int nPage, float fWidth, float fHeight)
{
  switch (nPage) {
    case PAD_PAGE_LAYOUT: LayoutPage(fWidth, fHeight); break;
    case PAD_PAGE_BUTTONS: ButtonsPage(fWidth); break;
    case PAD_PAGE_FEEL:
      SettingsRowWidthSet(fWidth);
      FeelBox(0);
      break;
    case PAD_PAGE_MENUS: MenusPage(fWidth); break;
  }
}

void PadTabOpen(void)
{
  PortPadLoad();
  g_bLow = PortLowScreenHas(NULL, NULL) && PortLowNow().bOn;
  g_edit = g_opened = g_bLow ? PortPadTurning(PortPadNow()) : PortPadNow();
  g_menus = g_menusOpened = PortPadMenusNow();
  g_nWithShown = -1;
  g_fPageScroll = 0.0f;
  g_nDropId = 0;
  g_nFeelDrag = -1;
  g_add = {PAD_WEST, PAD_HOLD, -1, PAD_ACT_NONE};
  g_fLeftScroll = g_fRightScroll = 0.0f;
}

void PadTabAccept(void)
{
  if (g_edit != g_opened)
    PortPadSet(g_edit);
  g_opened = g_edit;
  if (!(g_menus == g_menusOpened))
    PortPadMenusSet(g_menus);
  g_menusOpened = g_menus;
}

void PadTabRestore(void)
{
  g_edit = Ready(PAD_SCHEME_ONEJOB);
  g_menus = PortPadMenus();
  g_nDropId = 0;
}

int PadTabChanges(void)
{
  int nMenus = g_menus.bOn != g_menusOpened.bOn;
  for (int i = 0; i < PAD_MENUS; ++i)
    nMenus += g_menus.anButton[i] != g_menusOpened.anButton[i];
  if (g_edit == g_opened)
    return nMenus;
  int n = g_edit.nNames != g_opened.nNames;
  for (int i = 0; i < PAD_STICKS; ++i)
    n += g_edit.anStick[i] != g_opened.anStick[i];
  for (int i = 0; i < PAD_FEELS; ++i)
    n += fabsf(g_edit.afFeel[i] - g_opened.afFeel[i]) > 0.001f;
  for (int i = 0; i < PAD_BUTTONS; ++i)
    for (int nHow = 0; nHow < PAD_HOWS; ++nHow)
      for (int nWith = -1; nWith < PAD_BUTTONS; ++nWith) {
        const int a = PortPadRuleOf(g_edit, i, nHow, nWith), b = PortPadRuleOf(g_opened, i, nHow, nWith);
        n += (a < 0 ? PAD_ACT_NONE : g_edit.rules[a].nAct) != (b < 0 ? PAD_ACT_NONE : g_opened.rules[b].nAct);
      }
  return (n > 0 ? n : 1) + nMenus;
}

bool PadTabKeys(void)
{
  if (g_nDropId == 0)
    return false;
  if (Key(VK_ESCAPE))
    g_nDropId = 0;
  return true;
}

void PadDropStep(void)
{
  // a click elsewhere closes the pulldown
  static uint32_t s_nDropWas;
  if (g_bReleased && g_nDropId != 0 && g_nDropId == s_nDropWas && !Over(Id("paddroplist")) && g_nPressedOn != g_nDropId)
    g_nDropId = 0;
  s_nDropWas = g_nDropId;
}

void PadTab(float fWidth, float fHeight)
{
  PadDropStep();
  Decl body;
  body.d.id = Id("padtab");
  body.d.layout.layoutDirection = CLAY_TOP_TO_BOTTOM;
  body.d.layout.sizing.width = Fixed(fWidth);
  body.d.layout.sizing.height = Fixed(fHeight);
  body.d.layout.childGap = Gap(Fs(16));
  Open(body);
  SchemeCards(fWidth);
  const float fGap = Sc(22), fCol = floorf((fWidth - fGap) / 2);
  SettingsRowWidthSet(fCol);
  // the open list has the wheel, not the columns under it
  const int nWheel = g_nWheel;
  if (g_nDropId != 0)
    g_nWheel = 0;
  Decl cols;
  cols.d.layout.sizing.width = Grow();
  cols.d.layout.sizing.height = Grow();
  cols.d.layout.childGap = static_cast<uint16_t>(lroundf(fGap));
  Open(cols);
  Decl left;
  left.d.layout.layoutDirection = CLAY_TOP_TO_BOTTOM;
  left.d.layout.sizing.width = Fixed(fCol);
  left.d.layout.sizing.height = Grow();
  left.d.layout.childGap = Gap(Fs(10));
  Open(left);
  Decl pad;
  pad.d.layout.sizing.width = Fixed(fCol);
  pad.d.layout.sizing.height = Fixed(Sc(190));
  pad.d.custom.customData = Custom(DrawPad, kScButton);
  Open(pad);
  Close();
  const std::string device = PortPadDevice();
  Decl line;
  line.d.layout.sizing.width = Grow();
  line.d.layout.childAlignment.x = CLAY_ALIGN_X_CENTER;
  Open(line);
  if (PortPadConnected())
    Text(Keep(device.empty() ? std::string(PortText("A controller is connected.")) : device), UI_FACE_TEXT, Fs(16), 0.0f, kScInkMenu);
  else
    Text(PortText("No controller is connected."), UI_FACE_TEXT, Fs(16), 0.0f, kGold);
  Close();
  ScrollOpen("padleft", "padleftrows", fCol, g_fLeftScroll, g_fLeftMax);
  FeelBox(0);
  ScrollClose();
  ScrollBar("padleft", "padleftrows", g_fLeftScroll, g_fLeftMax);
  Close();
  ScrollOpen("padright", "padrightrows", fCol, g_fRightScroll, g_fRightMax);
  if (g_nDropId != 0)
    g_nWheel = nWheel;
  SticksBox(1);
  ButtonsBox(2);
  for (int i = 0; i < PAD_BUTTONS; ++i)
    if (IsWith(i)) {
      // {0} a controller's button
      SettingsBoxOpen("padbox", 10 + i, Keep(PortTextF("While {0} is held", {Name(i)})));
      RuleRows(i);
      Close();
    }
  AddBox(3);
  ScrollClose();
  Close();
  ScrollBar("padright", "padrightrows", g_fRightScroll, g_fRightMax);
  Close();
}

}  // namespace Front
