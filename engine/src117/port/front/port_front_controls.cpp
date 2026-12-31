// port_front_controls.cpp -- Settings' Controls tab: a card for each ready-made scheme with a
// keyboard in small, and under them the chosen scheme's keys: a keyboard with the unit shown's
// commands on it, the map's keys, the command buttons, the selecting, the groups and the rest.
// The mouse's rows and the scrolling speeds are Settings' own. An action has two keys here, and a
// key taken from another says from what, with a way back. As on every tab, nothing applies until
// Accept (port_controls.h, PortControlsSet).
#include <windows.h>
#include <ctype.h>
#include <math.h>
#include <string.h>
#include <algorithm>
#include <map>
#include <string>
#include <vector>
#include <SDL3/SDL.h>
#include "port_frontkit.h"
#include "port_front_internal.h"
#include "port_ui.h"
#include "../gameplay/port_controls.h"
#include "../gameplay/port_keys.h"
#include "../gameplay/port_pad.h"  // PortPadConnected
#include "../platform/port_lowscreen.h"

using namespace FrontKit;

namespace Front {

namespace {

PortControls g_edit, g_opened;  // as the tab shows it, and as it was when Settings opened
PortCardKeys g_cardKeys;        // the command buttons' keys as the tab shows them
int g_nUnit;                    // kUnits, whose card is shown
bool g_bUnits;                  // their pulldown is open
bool g_bPad;                    // the Controller half is shown (port_front_pad.cpp)
bool g_bTouch;                  // the Touchscreen half, on a device (port_front_touch.cpp)
bool g_bTouchLast = true;
#ifdef SDL_PLATFORM_ANDROID
bool g_bPadLast = true;  // the half chosen last
#else
bool g_bPadLast;
#endif
int g_nUnitsFirst;
int g_nPadPage, g_nKeyPage;  // the page of each half, where Settings fills a small screen
float g_fLeftScroll, g_fLeftMax, g_fRightScroll, g_fRightMax;

// The key being asked for: an action's, its first or second, or a command's; -1 none.
int g_nWaitAct = -1, g_nWaitSlot, g_nWaitCommand = -1;

// What a change took from something else, under the row it was made in, and how it was before.
enum { SAY_NONE = -1, SAY_WASD = 1000, SAY_COMMANDS };
int g_nSay = SAY_NONE;
std::string g_say;
bool g_bSayBack;
PortControls g_before;

const struct {
  const char *pszName, *pszAbout;
} kSchemes[PORT_SCHEMES] = {
    {PT_("Classic"), PT_("StarCraft\xE2\x80\x99s own keys.")},
    {PT_("Grid"), PT_("The command buttons are Q W E, A S D and Z X C, by where they stand.")},
    {PT_("Map on W A S D"), PT_("W A S D move the map. The command buttons are R T Y, F G H and V B N.")}};

// A text with its rows of keys, Q W E, kept on one line: no break between two single letters.
std::string Together(const char *psz)
{
  std::string s;
  for (const char *p = psz; *p != 0; ++p) {
    const bool bOne = p >= psz + 1 && isupper(static_cast<unsigned char>(p[-1])) && (p - 1 == psz || p[-2] == ' ');
    if (*p == ' ' && bOne && isupper(static_cast<unsigned char>(p[1])) && !isalpha(static_cast<unsigned char>(p[2])))
      s += "\xC2\xA0";
    else
      s += *p;
  }
  return s;
}

// The units whose cards can be shown, by their card's number; the builders' menus are cards too.
const struct {
  int nCard, nUnit;
  const char *pszMenu;
} kUnits[] = {
    {0, 0, NULL},     {1, 1, NULL},     {34, 34, NULL},   {2, 2, NULL},     {5, 5, NULL},     {7, 7, NULL},
    {239, 7, PT_("{0}, buildings")},    {242, 7, PT_("{0}, advanced buildings")},             {8, 8, NULL},
    {11, 11, NULL},   {9, 9, NULL},     {12, 12, NULL},   {106, 106, NULL}, {111, 111, NULL}, {113, 113, NULL},
    {114, 114, NULL}, {64, 64, NULL},   {240, 64, PT_("{0}, buildings")},                     {243, 64, PT_("{0}, advanced buildings")},
    {65, 65, NULL},   {67, 67, NULL},   {61, 61, NULL},   {63, 63, NULL},   {83, 83, NULL},   {69, 69, NULL},
    {60, 60, NULL},   {72, 72, NULL},   {71, 71, NULL},   {154, 154, NULL}, {160, 160, NULL}, {155, 155, NULL},
    {167, 167, NULL}, {41, 41, NULL},   {238, 41, PT_("{0}, buildings")},                     {241, 41, PT_("{0}, advanced buildings")},
    {35, 35, NULL},   {37, 37, NULL},   {38, 38, NULL},   {103, 103, NULL}, {43, 43, NULL},   {42, 42, NULL},
    {45, 45, NULL},   {46, 46, NULL},   {131, 131, NULL}};
const int kUnitCount = static_cast<int>(sizeof kUnits / sizeof kUnits[0]);

std::string UnitName(int n)
{
  const std::string name = PortStatText(kUnits[n].nUnit + 1);
  return kUnits[n].pszMenu != NULL ? PortTextF(kUnits[n].pszMenu, {name}) : name;
}

const PortCard *CardOf(int nCard)
{
  for (const PortCard &c : PortCards())
    if (c.nId == nCard)
      return &c;
  return NULL;
}

// The button a place shows: its first, but a building's own before those it has in the air.
const PortCardButton *ButtonAt(const PortCard *pCard, int nSlot)
{
  const PortCardButton *p = NULL;
  for (size_t i = 0; pCard != NULL && i < pCard->buttons.size(); ++i) {
    const PortCardButton &b = pCard->buttons[i];
    if (b.nSlot == nSlot && (p == NULL || (pCard->nId >= 106 && (p->nStr == 664 || p->nStr == 665))))
      p = &b;
  }
  return p;
}

unsigned Letter(char ch) { return static_cast<unsigned>(toupper(static_cast<unsigned char>(ch))); }

bool IsLetter(unsigned nKey) { return nKey >= 'A' && nKey <= 'Z'; }

// ---------------------------------------------------------------------------
// The keyboards.

enum { KEY_FREE, KEY_COMMAND, KEY_MAP, KEY_OWN };

struct Keyboard {
  int anMark[26];
};
Keyboard g_boards[PORT_SCHEMES + 1];  // the ready-made ones, then the one shown

void BoardMake(Keyboard *p, const PortControls &c, const PortCardKeys &keys, const PortCard *pOne)
{
  for (int &nMark : p->anMark)
    nMark = KEY_FREE;
  const auto Mark = [&](const PortCardButton &b) {
    const unsigned k = Letter(keys.Key(b.nStr, b.nSlot, b.cOwn));
    if (IsLetter(k))
      p->anMark[k - 'A'] = KEY_COMMAND;
  };
  if (pOne != NULL) {
    for (int nSlot = 1; nSlot <= 9; ++nSlot)
      if (const PortCardButton *b = ButtonAt(pOne, nSlot))
        Mark(*b);
  } else {
    for (const PortCard &card : PortCards())
      for (const PortCardButton &b : card.buttons)
        Mark(b);
  }
  for (int i = 0; i < PORT_ACTS; ++i)
    for (unsigned k : c.keys[i])
      if (IsLetter(k))
        p->anMark[k - 'A'] = i <= PORT_ACT_RIGHT ? KEY_MAP : KEY_OWN;
}

void Made(void)
{
  g_cardKeys.Make(g_edit, false);
  BoardMake(&g_boards[PORT_SCHEMES], g_edit, g_cardKeys, CardOf(kUnits[g_nUnit].nCard));
}

UiColor Faint(UiColor c, float a) { return UiColor{c.r, c.g, c.b, a}; }

UiColor MarkInk(int nMark)
{
  return nMark == KEY_COMMAND ? kGold : nMark == KEY_MAP ? kScKnob : nMark == KEY_OWN ? kScInkButton : kScWellRim;
}

// Three rows of keys, what each does by its colour.
void DrawBoard(float x, float y, float w, float h, void *pCtx)
{
  const ScDraw &d = *static_cast<const ScDraw *>(pCtx);
  const Keyboard &b = g_boards[SDL_clamp(d.n, 0, PORT_SCHEMES)];
  static const char *const kRows[] = {"QWERTYUIOP", "ASDFGHJKL", "ZXCVBNM"};
  const bool bBig = d.f > 0.5f;
  const float fKey = w / 10.45f, fRow = h / 3, fGap = fKey * 0.1f;
  for (int r = 0; r < 3; ++r)
    for (int i = 0; kRows[r][i] != 0; ++i) {
      const char sz[2] = {kRows[r][i], 0};
      const int n = sz[0] - 'A';
      const float kx = x + (i + r * 0.225f) * fKey, ky = y + r * fRow, kw = fKey - fGap, kh = fRow - fGap;
      const UiColor ink = MarkInk(b.anMark[n]);
      const bool bUsed = b.anMark[n] != KEY_FREE;
      UiFill(kx, ky, kw, kh, bUsed ? Faint(ink, 0.26f) : Faint(kScBlack, 0.55f), Sc(3));
      UiRing(kx, ky, kw, kh, ink, Sc(3), Sc(bBig ? 1.5f : 1.0f));
      const float fSize = kh * (bBig ? 0.44f : 0.66f);
      UiText(kx + (kw - UiTextWidth(UI_FACE_BOLD, fSize, 0.0f, sz)) / 2, ky + kh * 0.5f + fSize * 0.36f, UI_FACE_BOLD,
             fSize, 0.0f, bUsed ? kScInkHi : kScInkOff, sz);
    }
}

void DrawMark(float x, float y, float w, float h, void *pCtx)
{
  const UiColor ink = MarkInk(static_cast<const ScDraw *>(pCtx)->n);
  UiFill(x, y, w, h, Faint(ink, 0.26f), Sc(3));
  UiRing(x, y, w, h, ink, Sc(3), Sc(1.5f));
}

void Legend(void)
{
  static const struct {
    int nMark;
    const char *psz;
  } kMarks[] = {{KEY_MAP, PT_("Moves the map")}, {KEY_COMMAND, PT_("Commands the unit shown")}, {KEY_OWN, PT_("Selects or looks")}};
  Decl row;
  row.d.layout.childGap = Gap(Fs(18));
  Open(row);
  for (const auto &m : kMarks) {
    Decl one;
    one.d.layout.childGap = Gap(Fs(7));
    one.d.layout.childAlignment.y = CLAY_ALIGN_Y_CENTER;
    Open(one);
    Decl box;
    box.d.layout.sizing.width = Fixed(Sc(15));
    box.d.layout.sizing.height = Fixed(Sc(15));
    box.d.custom.customData = Custom(DrawMark, kScButton, 0.0f, m.nMark);
    Open(box);
    Close();
    Text(PortText(m.psz), UI_FACE_TEXT, Fs(15), 0.0f, kScInkMenu);
    Close();
  }
  Close();
}

// ---------------------------------------------------------------------------
// A change, and what it took.

void Say(int nWhere, const std::string &s, const PortControls &before, bool bBack = true)
{
  g_nSay = s.empty() ? static_cast<int>(SAY_NONE) : nWhere;
  g_say = s;
  g_before = before;
  g_bSayBack = bBack;
}

void Unwait(void) { g_nWaitAct = g_nWaitCommand = -1; }

// The commands on every card whose key is a letter, each once.
std::vector<int> CommandsOn(const PortCardKeys &keys, unsigned nKey)
{
  std::vector<int> v;
  for (const PortCard &card : PortCards())
    for (const PortCardButton &b : card.buttons)
      if (Letter(keys.Key(b.nStr, b.nSlot, b.cOwn)) == nKey && std::find(v.begin(), v.end(), b.nCommand) == v.end())
        v.push_back(b.nCommand);
  return v;
}

// Commands by name, a few of them, the unit shown's first.
std::string Named(std::vector<int> v)
{
  const PortCard *pCard = CardOf(kUnits[g_nUnit].nCard);
  std::stable_sort(v.begin(), v.end(), [pCard](int a, int b) {
    const auto On = [pCard](int n) {
      for (int s = 1; s <= 9; ++s)
        if (const PortCardButton *p = ButtonAt(pCard, s))
          if (p->nCommand == n)
            return true;
      return false;
    };
    return On(a) && !On(b);
  });
  std::string s;
  const size_t nShown = v.size() > 3 ? 2 : v.size();
  for (size_t i = 0; i < nShown; ++i)
    s += (i > 0 ? ", " : "") + PortCommands()[v[i]].name;
  if (v.size() > nShown)
    // {0} a list of commands, {1} how many more
    s = PortTextF("{0} and {1} more", {s, std::to_string(v.size() - nShown)});
  return s;
}

// What the command buttons' keys became, after the map took or gave back letters.
std::string Moves(const PortControls &before, const PortCardKeys &was)
{
  if (PortControlsLayout(before) != PortControlsLayout(g_edit))
    return PortControlsLayout(g_edit) == PORT_CARD_RIGHT
               ? PortText("The command buttons are now R T Y, F G H and V B N.")
               : PortText("The command buttons are back as they were.");
  std::vector<int> v;
  for (const PortCard &card : PortCards())
    for (const PortCardButton &b : card.buttons)
      if (was.Key(b.nStr, b.nSlot, b.cOwn) != g_cardKeys.Key(b.nStr, b.nSlot, b.cOwn) &&
          std::find(v.begin(), v.end(), b.nCommand) == v.end())
        v.push_back(b.nCommand);
  if (v.empty())
    return std::string();
  return PortTextF("New keys for {0}. The unit\xE2\x80\x99s buttons show them.", {Named(v)});
}

void WasdSet(bool bOn)
{
  const PortControls before = g_edit;
  const PortCardKeys was = g_cardKeys;
  std::vector<int> lost;
  PortControlsWasdSet(&g_edit, bOn, &lost);
  Made();
  std::string s = Moves(before, was);
  for (int n : lost)
    s += (s.empty() ? "" : " ") + PortTextF("{0} lost its key.", {PortActName(n)});
  Say(SAY_WASD, s, before);
}

// A key for an action, in its first or second place; 0 takes the place's away.
void KeySet(int nAct, int nSlot, unsigned nKey)
{
  const PortControls before = g_edit;
  const PortCardKeys was = g_cardKeys;
  if (nAct <= PORT_ACT_RIGHT)
    nKey &= 0xFF;  // held, so on its own
  std::vector<unsigned> &v = g_edit.keys[nAct];
  const int nHas = nKey != 0 ? PortControlsOf(g_edit, nKey) : -1;
  if (nHas == nAct)
    return;
  if (nHas >= 0 && !PortActShown(nHas)) {
    // {0} a key, {1} what it does
    Say(nAct, PortTextF("{0} is taken: {1}.", {PortKeyName(nKey), PortActName(nHas)}), before, false);
    return;
  }
  std::string s;
  if (nHas >= 0) {
    std::vector<unsigned> &from = g_edit.keys[nHas];
    from.erase(std::remove(from.begin(), from.end(), nKey), from.end());
    s = PortTextF("{0} was {1}.", {PortKeyName(nKey), PortActName(nHas)});
  }
  if (nSlot < static_cast<int>(v.size())) {
    if (nKey != 0)
      v[nSlot] = nKey;
    else
      v.erase(v.begin() + nSlot);
  } else if (nKey != 0) {
    v.push_back(nKey);
  }
  Made();
  if (nAct > PORT_ACT_RIGHT && nHas < 0 && IsLetter(nKey)) {
    const std::vector<int> commands = CommandsOn(g_cardKeys, nKey);
    if (!commands.empty())
      // {0} a key, {1} commands
      s = PortTextF("{0} was the key for {1}. Choose others under Command buttons.",
                    {PortKeyName(nKey), Named(commands)});
  }
  const std::string moves = Moves(before, was);
  Say(nAct, s + (s.empty() || moves.empty() ? "" : " ") + moves, before);
}

// A letter for a command, on every unit that has it. Another command with it on one of those
// cards takes the old one, or a free one where that would clash.
void CommandSet(int nCommand, char cOld, unsigned nKey)
{
  const PortControls before = g_edit;
  if (!IsLetter(nKey & 0xFF)) {
    Say(SAY_COMMANDS, PortText("A command\xE2\x80\x99s key is one letter."), before, false);
    return;
  }
  nKey &= 0xFF;
  if (Letter(cOld) == nKey)
    return;
  const int nHas = PortControlsOf(g_edit, nKey);
  if (nHas >= 0 && nHas <= PORT_ACT_RIGHT) {
    Say(SAY_COMMANDS, PortTextF("{0} moves the map.", {PortKeyName(nKey)}), before, false);
    return;
  }
  std::string s;
  if (nHas >= 0) {
    std::vector<unsigned> &from = g_edit.keys[nHas];
    from.erase(std::remove(from.begin(), from.end(), nKey), from.end());
    s = PortTextF("{0} was {1}.", {PortKeyName(nKey), PortActName(nHas)});
  }
  const auto Give = [](int n, char ch) {
    for (unsigned nStr : PortCommands()[n].strs)
      g_edit.card[nStr] = ch;
  };
  const char ch = static_cast<char>(tolower(static_cast<int>(nKey)));
  std::vector<int> clash;
  for (const PortCard &card : PortCards()) {
    bool bHere = false;
    for (const PortCardButton &b : card.buttons)
      bHere = bHere || b.nCommand == nCommand;
    for (const PortCardButton &b : card.buttons)
      if (bHere && b.nCommand != nCommand && g_cardKeys.Key(b.nStr, b.nSlot, b.cOwn) == ch &&
          std::find(clash.begin(), clash.end(), b.nCommand) == clash.end())
        clash.push_back(b.nCommand);
  }
  Give(nCommand, ch);
  g_cardKeys.Make(g_edit, false);
  std::string moved;
  for (int n : clash) {
    // the old key, when no card of the command's has it
    bool bFree = isalpha(static_cast<unsigned char>(cOld)) != 0 && PortControlsOf(g_edit, Letter(cOld)) < 0;
    for (const PortCard &card : PortCards()) {
      bool bHere = false;
      for (const PortCardButton &b : card.buttons)
        bHere = bHere || b.nCommand == n;
      for (const PortCardButton &b : card.buttons)
        bFree = bFree && !(bHere && b.nCommand != n && g_cardKeys.Key(b.nStr, b.nSlot, b.cOwn) == cOld);
    }
    const char cNew = bFree ? cOld : PortCardFreeKey(g_edit, g_cardKeys, n);
    if (cNew == 0)
      continue;
    Give(n, cNew);
    g_cardKeys.Make(g_edit, false);
    moved += (moved.empty() ? "" : " ") +
             PortTextF("{0} is now {1}.", {PortCommands()[n].name, PortKeyName(Letter(cNew))});
  }
  Made();
  Say(SAY_COMMANDS, s + (s.empty() || moved.empty() ? "" : " ") + moved, before);
}

// ---------------------------------------------------------------------------
// The pieces.

// A key in its box, clicked to be given another.
bool KeyBox(Clay_ElementId id, const std::string &text, bool bWait, bool bLive, float fWidth)
{
  const bool bHot = bLive && Over(id), bNone = text.empty();
  Decl f;
  f.d.id = id;
  fWidth = SettingsSize(fWidth, fWidth * 1.2f);
  f.d.layout.sizing.width = Fixed(Sc(fWidth));
  f.d.layout.sizing.height = Fixed(Sc(SettingsSize(36, 52)));
  f.d.layout.childAlignment.x = CLAY_ALIGN_X_CENTER;
  f.d.layout.childAlignment.y = CLAY_ALIGN_Y_CENTER;
  const ScLook look = {UiRgb(0x010305), UiRgb(0x09223c), bWait ? kGold : bHot ? kScInkButton : kScDdRim, kScBlack, kScBlack, 5};
  f.d.custom.customData = Custom(DrawScBox, look);
  Open(f);
  const std::string s = bWait ? PortText("Press a key") : bNone ? PortText("None") : text;
  const UiFace face = SettingsBig() ? UI_FACE_BOLD : UI_FACE_WIDE;
  const float fSize = SettingsSize(15, 21);
  const float fHas = SettingsTextWidth(s.c_str(), face, fSize), fRoom = Sc(fWidth - 14);
  Text(Keep(s), face, Fs(fHas > fRoom ? SDL_max(fSize * fRoom / fHas, 9.0f) : fSize), 0.0f,
       bWait ? kGold : !bLive || bNone ? kScInkOff : kScInkHi);
  Close();
  return bLive && Clicked(id);
}

Clay_ElementId KeyId(int nAct, int nSlot) { return Id("ctlkey", nAct * 2 + nSlot); }

void ActKey(int nAct, int nSlot)
{
  const std::vector<unsigned> &v = g_edit.keys[nAct];
  const bool bWait = g_nWaitAct == nAct && g_nWaitSlot == nSlot;
  if (KeyBox(KeyId(nAct, nSlot), nSlot < static_cast<int>(v.size()) ? PortKeyName(v[nSlot]) : std::string(), bWait, true,
             118)) {
    g_nWaitAct = nAct;
    g_nWaitSlot = nSlot;
    g_nWaitCommand = -1;
    g_nSay = SAY_NONE;
  }
}

// What the last change took, with the way back.
void SaidRow(int nWhere)
{
  if (g_nSay != nWhere)
    return;
  Decl row;
  row.d.layout.sizing.width = Grow();
  row.d.layout.childGap = Gap(Fs(12));
  row.d.layout.childAlignment.y = CLAY_ALIGN_Y_CENTER;
  Open(row);
  Decl words;
  words.d.layout.sizing.width = Grow();
  Open(words);
  Text(Keep(Together(g_say.c_str())), UI_FACE_TEXT, Fs(SettingsSize(16, 20)), 0.0f, kGold, -1, 1.2f);
  Close();
  if (g_bSayBack) {
    Decl b;
    b.d.id = Id("ctlback");
    b.d.layout.sizing.width = Fixed(SettingsTextWidth(PortText("Put it back"), UI_FACE_TEXT, SettingsSize(16, 21)) + UiPx(Fs(SettingsSize(40, 60))));
    b.d.layout.sizing.height = Fixed(Sc(SettingsSize(36, 54)));
    if (ScMini(b, PortText("Put it back"), 0)) {
      g_edit = g_before;
      g_nSay = SAY_NONE;
      Made();
    }
  }
  Close();
}

void RowOpen(int nIndex, const std::string &label, const std::string &about)
{
  Decl g;
  g.d.id = Id("ctlrow", nIndex);
  g.d.layout.sizing.width = Grow();
  g.d.layout.childGap = Gap(Fs(8));
  g.d.layout.childAlignment.y = CLAY_ALIGN_Y_CENTER;
  if (SettingsBig())
    g.d.layout.sizing.height.size.minMax.min = Sc(56);
  if (Over(g.d.id))
    SettingsHelp(label.c_str(), about.c_str());
  Open(g);
  Decl l;
  l.d.layout.sizing.width = Grow();
  Open(l);
  Text(Keep(label), UI_FACE_BOLD, Fs(SettingsSize(17, 23)), 0.0f, kScInkLabel, -1, 1.15f);
  Close();
}

void ActRow(int nAct, int nOther = -1)
{
  RowOpen(nAct, PortActName(nAct),
          PortActAbout(nAct) + " " + PortText("Click a key, then press the new one. Backspace clears it."));
  ActKey(nAct, 0);
  ActKey(nOther >= 0 ? nOther : nAct, nOther >= 0 ? 0 : 1);
  Close();
  SaidRow(nAct);
  if (nOther >= 0)
    SaidRow(nOther);
}

void RowsOpen(void)
{
  Decl rows;
  rows.d.layout.layoutDirection = CLAY_TOP_TO_BOTTOM;
  rows.d.layout.sizing.width = Grow();
  rows.d.layout.childGap = Gap(Fs(8));
  Open(rows);
}

void ActBox(int nBox, const char *pszTitle, const std::vector<int> &acts)
{
  SettingsBoxOpen("ctlbox", nBox, pszTitle);
  RowsOpen();
  for (int n : acts)
    ActRow(n);
  Close();
  Close();
}

bool CheckRow(const char *pszId, const char *pszLabel, const char *pszLine, bool bOn)
{
  Decl g;
  g.d.id = Id("ctlcheckrow", static_cast<int>(Id(pszId).id & 0x7FFFFFFF));
  g.d.layout.sizing.width = Grow();
  if (Over(g.d.id))
    SettingsHelp(pszLabel, pszLine);
  Open(g);
  const bool bClicked = SettingsCheck(pszId, 0, pszLabel, bOn, true, false);
  Close();
  return bClicked;
}

// The units' pulldown, as Settings' own look.
void UnitDrop(void)
{
  const Clay_ElementId id = Id("ctlunit");
  const bool bHot = Over(id) || g_bUnits;
  const bool bBig = SettingsBig();
  const int kShown = bBig ? 7 : 12;
  const UiFace face = bBig ? UI_FACE_BOLD : UI_FACE_WIDE;
  const float fText = Fs(bBig ? 23.0f : 16.0f), fRow = bBig ? 55.0f : 27.0f;
  if (Clicked(id)) {
    g_bUnits = !g_bUnits;
    g_nUnitsFirst = SDL_clamp(g_nUnit - kShown / 2, 0, kUnitCount - kShown);
  }
  PadSee(id, PortText("Open"));
  Decl dd;
  dd.d.id = id;
  dd.d.layout.sizing.width = Grow();
  dd.d.layout.sizing.height = Fixed(Sc(bBig ? 60.0f : 44.0f));
  dd.d.layout.padding = Pad(Fs(16), Fs(50), 0, 0);
  dd.d.layout.childAlignment.y = CLAY_ALIGN_Y_CENTER;
  dd.d.custom.customData = Custom(DrawScRaised, bHot ? kScDropHi : kScDrop, 0.0f, g_bUnits ? 2 : 1);
  Open(dd);
  Text(Keep(Elide(UnitName(g_nUnit), face, fText, SettingsRowWidth() - UiPx(Fs(70)))), face, fText, 0.0f,
       bHot ? kScInkHi : kScInkButton);
  if (g_bUnits) {
    Decl list;
    list.d.id = Id("ctlunits");
    list.d.layout.layoutDirection = CLAY_TOP_TO_BOTTOM;
    list.d.layout.sizing.width = Fixed(SettingsRowWidth());
    list.d.layout.padding = Pad(Fs(10), Fs(10), Fs(10), Fs(10));
    list.d.floating.attachTo = CLAY_ATTACH_TO_PARENT;
    list.d.floating.attachPoints.element = CLAY_ATTACH_POINT_LEFT_TOP;
    list.d.floating.attachPoints.parent = CLAY_ATTACH_POINT_LEFT_BOTTOM;
    list.d.floating.offset.y = Sc(4);
    list.d.floating.zIndex = 80;
    const ScLook menu = {kScMenuFill, kScMenuFill, kScMenuRim, kScMenuFill, kScBlack, 6};
    list.d.custom.customData = Custom(DrawScBox, menu);
    Open(list);
    const PadList layer;
    g_nUnitsFirst = SDL_clamp(g_nUnitsFirst + WheelRows(list.d.id), 0, kUnitCount - kShown);
    g_nWheel = 0;
    Decl bar = Floating(NULL, 0, -Sc(3), Sc(10) + Sc(fRow) * kShown * g_nUnitsFirst / kUnitCount, 81,
                        CLAY_ATTACH_POINT_RIGHT_TOP, CLAY_ATTACH_POINT_RIGHT_TOP);
    bar.d.layout.sizing.width = Fixed(Sc(4));
    bar.d.layout.sizing.height = Fixed(Sc(fRow) * kShown * kShown / kUnitCount);
    bar.d.backgroundColor = Col(kScKnob);
    bar.d.floating.pointerCaptureMode = CLAY_POINTER_CAPTURE_MODE_PASSTHROUGH;
    Open(bar);
    Close();
    for (int k = g_nUnitsFirst; k < g_nUnitsFirst + kShown && k < kUnitCount; ++k) {
      const Clay_ElementId oid = Id("ctlunitopt", k);
      const bool bLit = Over(oid) || k == g_nUnit;
      if (k == g_nUnit)
        PadStart(oid);
      if (Clicked(oid)) {
        g_nUnit = k;
        g_bUnits = false;
        Unwait();
        Made();
      }
      Decl o;
      o.d.id = oid;
      o.d.layout.sizing.width = Grow();
      o.d.layout.sizing.height = Fixed(Sc(fRow));
      o.d.layout.padding = Pad(Fs(14), Fs(8), 0, 0);
      o.d.layout.childAlignment.y = CLAY_ALIGN_Y_CENTER;
      o.d.cornerRadius.topLeft = Sc(3);
      if (k == g_nUnit)
        o.d.backgroundColor = Col(kScMenuSel);
      Open(o);
      Text(Keep(Elide(UnitName(k), face, fText, SettingsRowWidth() - UiPx(Fs(50)))), face, fText, 0.0f,
           bLit ? kScInkHi : kScInkMenu);
      Close();
    }
    Close();
  }
  Close();
}

// A command of the unit shown: its key over its name.
void CommandButton(int nSlot, float fWidth)
{
  const PortCardButton *b = ButtonAt(CardOf(kUnits[g_nUnit].nCard), nSlot);
  Decl c;
  c.d.id = Id("ctlcmd", nSlot);
  c.d.layout.layoutDirection = CLAY_TOP_TO_BOTTOM;
  c.d.layout.sizing.width = Fixed(fWidth);
  c.d.layout.sizing.height = Fixed(Sc(SettingsSize(58, 78)));
  c.d.layout.childGap = Gap(Fs(3));
  c.d.layout.childAlignment.x = CLAY_ALIGN_X_CENTER;
  c.d.layout.childAlignment.y = CLAY_ALIGN_Y_CENTER;
  if (b == NULL) {
    c.d.border = Border(Faint(kScWellRim, 0.45f), Fs(1), Fs(1), Fs(1), Fs(1));
    Open(c);
    Close();
    return;
  }
  const char cKey = g_cardKeys.Key(b->nStr, b->nSlot, b->cOwn);
  const bool bFixed = !isalnum(static_cast<unsigned char>(cKey));  // Cancel's Escape
  const bool bLost = !bFixed && PortControlsOf(g_edit, Letter(cKey)) >= 0;
  const bool bWait = g_nWaitCommand == b->nCommand;
  const bool bHot = !bFixed && Over(c.d.id);
  const std::string name = PortCommands()[b->nCommand].name;
  if (Over(c.d.id))
    SettingsHelp(name.c_str(), bFixed ? PortText("This key cannot be changed.")
                               : bLost ? PortText("It has no key: that one does something else. Click, then press a letter.")
                                       : PortText("Click, then press a letter. The command has the same key on every unit."));
  if (!bFixed && Clicked(c.d.id)) {
    g_nWaitCommand = b->nCommand;
    g_nWaitSlot = nSlot;
    g_nWaitAct = -1;
    g_nSay = SAY_NONE;
  }
  c.d.custom.customData = Custom(DrawScRaised, bFixed ? kScOff : bHot || bWait ? kScTabHi : kScTab);
  if (bWait)
    c.d.border = Border(kGold, Fs(2), Fs(2), Fs(2), Fs(2));
  Open(c);
  Text(Keep(bWait ? std::string(PortText("Press a key")) : bLost ? std::string("\xE2\x80\x93")
            : cKey == 0x1B ? std::string(PortText("Esc")) : PortKeyName(Letter(cKey))),
       UI_FACE_WIDE, Fs(bWait ? SettingsSize(13, 17) : SettingsSize(17, 24)), 0.0f, bWait ? kGold : bFixed ? kScInkOff : kScInkHi);
  const float fName = Fs(SettingsSize(14, 19));
  Text(Keep(Elide(name, UI_FACE_TEXT, fName, fWidth - UiPx(Fs(12)))), UI_FACE_TEXT, fName, 0.0f,
       bFixed ? kScInkOff : kScInkButton);
  Close();
}

void CommandGrid(void)
{
  Decl grid;
  grid.d.layout.layoutDirection = CLAY_TOP_TO_BOTTOM;
  grid.d.layout.childGap = Gap(Fs(6));
  Open(grid);
  const float fEach = floorf((SettingsRowWidth() - 2 * UiPx(Fs(6))) / 3);
  for (int r = 0; r < 3; ++r) {
    Decl row;
    row.d.layout.childGap = Gap(Fs(6));
    Open(row);
    for (int k = 0; k < 3; ++k)
      CommandButton(r * 3 + k + 1, fEach);
    Close();
  }
  Close();
}

void CommandBox(int nBox)
{
  SettingsBoxOpen("ctlbox", nBox, PortText("Command buttons"));
  const std::vector<std::string> words = {PortTextC("command keys", "By name"), "Q W E", "R T Y"};
  Decl how;
  how.d.id = Id("ctllayout");
  how.d.layout.sizing.width = Grow();
  if (Over(how.d.id))
    SettingsHelp(PortText("Command buttons"),
                 PortText("By name as in StarCraft, or by where a button stands: from Q W E down, or from R T Y down, beside W A S D."));
  Open(how);
  const int n = SettingsRadios("ctllayoutpick", 0, words, PortControlsLayout(g_edit), true, false, false);
  Close();
  if (n >= 0 && n != PortControlsLayout(g_edit)) {
    const PortControls before = g_edit;
    g_edit.nLayout = n;
    g_edit.card.clear();
    Made();
    Say(SAY_COMMANDS, n == PORT_CARD_GRID && PortControlsLayout(g_edit) != n
                          ? std::string(PortText("Q W E shares its keys with the map, so the buttons stay on R T Y."))
                          : std::string(),
        before);
  }
  UnitDrop();
  if (SettingsBig()) {
    SaidRow(SAY_COMMANDS);
    Close();
    return;
  }
  CommandGrid();
  SaidRow(SAY_COMMANDS);
  Close();
}

void MapBox(int nBox, const std::vector<int> &acts)
{
  SettingsBoxOpen("ctlbox", nBox, PortText("Moving the map"));
  const bool bOn = PortControlsWasd(g_edit);
  if (CheckRow("ctlwasd", PortText("Move the map with W A S D"),
               PortText("The arrows and the screen\xE2\x80\x99s edge still work. Commands on those letters get others."), bOn))
    WasdSet(!bOn);
  SaidRow(SAY_WASD);
  if (CheckRow("ctlfast", PortText("Hold Shift to move it faster"), PortText("Shift goes on queueing orders too."),
               g_edit.bFast))
    g_edit.bFast = !g_edit.bFast;
  RowsOpen();
  for (int n : acts)
    ActRow(n);
  Close();
  Close();
}

void GroupsBox(int nBox)
{
  SettingsBoxOpen("ctlbox", nBox, PortText("Control groups"));
  RowsOpen();
  Decl head;
  head.d.layout.sizing.width = Grow();
  head.d.layout.childGap = Gap(Fs(8));
  Open(head);
  Spacer();
  for (const char *psz : {PortTextC("control group", "Select"), PortTextC("control group", "Make")}) {
    Decl h;
    h.d.layout.sizing.width = Fixed(Sc(SettingsSize(118, 118 * 1.2f)));
    h.d.layout.childAlignment.x = CLAY_ALIGN_X_CENTER;
    Open(h);
    Text(psz, UI_FACE_TEXT, Fs(SettingsSize(15, 20)), 0.0f, kScInkMenu);
    Close();
  }
  Close();
  for (int i = 0; i < 10; ++i)
    ActRow(PORT_ACT_GROUP + i, PORT_ACT_SET + i);
  Close();
  Close();
}

void RowsBox(int nBox, const char *pszTitle, const std::vector<int> &rows, void (*pfnRow)(int))
{
  if (rows.empty())
    return;
  SettingsBoxOpen("ctlbox", nBox, pszTitle);
  for (int i : rows)
    pfnRow(i);
  Close();
}

void SchemeCards(float fWidth)
{
  const float fGap = UiPx(Fs(14)), w = floorf((fWidth - 2 * fGap) / 3);
  Decl row;
  row.d.layout.childGap = static_cast<uint16_t>(lroundf(fGap));
  Open(row);
  const bool bChanged = g_edit != PortControlsReady(g_edit.nScheme);
  for (int k = 0; k < PORT_SCHEMES; ++k) {
    Decl card;
    card.d.id = Id("ctlscheme", k);
    const bool bOn = k == g_edit.nScheme, bHot = Over(card.d.id);
    if (bHot)
      SettingsHelp(PortText(kSchemes[k].pszName), PortText("Click to start from it. Every key can be changed after."));
    if (Clicked(card.d.id) && (!bOn || bChanged)) {
      g_edit = PortControlsReady(k);
      g_nSay = SAY_NONE;
      Unwait();
      Made();
    }
    card.d.layout.sizing.width = Fixed(w);
    card.d.layout.sizing.height = Fixed(Sc(104));
    card.d.layout.padding = Pad(Fs(12), Fs(10), Fs(8), Fs(8));
    card.d.layout.childGap = Gap(Fs(13));
    card.d.layout.childAlignment.y = CLAY_ALIGN_Y_CENTER;
    card.d.custom.customData = Custom(DrawScRaised, bOn ? kScTabOn : bHot ? kScTabHi : kScTab);
    Open(card);
    const float fBoard = Sc(116);
    Decl board;
    board.d.layout.sizing.width = Fixed(fBoard);
    board.d.layout.sizing.height = Fixed(Sc(48));
    board.d.custom.customData = Custom(DrawBoard, kScButton, 0.0f, k);
    Open(board);
    Close();
    Decl words;
    words.d.layout.layoutDirection = CLAY_TOP_TO_BOTTOM;
    words.d.layout.sizing.width = Grow();
    words.d.layout.childGap = Gap(Fs(4));
    Open(words);
    const float fWords = w - fBoard - UiPx(Fs(37));
    Text(Keep(Elide(PortText(kSchemes[k].pszName), UI_FACE_WIDE, Fs(16), fWords)), UI_FACE_WIDE, Fs(16), 0.0f,
         bOn || bHot ? kScInkHi : kScInkButton);
    if (bOn && bChanged)
      Text(PortText("Changed by you"), UI_FACE_TEXT, Fs(14), 0.0f, kGold);
    else
      Text(Keep(Together(PortText(kSchemes[k].pszAbout))), UI_FACE_TEXT, Fs(14), 0.0f, kScInkMenu, -1, 1.15f);
    Close();
    Close();
  }
  Close();
}

// A key Windows or the program keeps.
bool Reserved(unsigned nKey)
{
  const unsigned vk = nKey & 0xFF;
  return vk == VK_SNAPSHOT || vk == VK_LWIN || vk == VK_RWIN || vk == VK_APPS || vk == VK_CAPITAL || vk == VK_NUMLOCK ||
         vk == VK_SCROLL || vk == VK_PAUSE || PortKeyName(vk) == "?" ||
         ((nKey & PORT_KEY_ALT) != 0 && (vk == VK_F4 || vk == VK_TAB || vk == VK_RETURN || vk == VK_SPACE));
}

// ---------------------------------------------------------------------------
// The tab on a small screen: whose controls along the top, then short pages the triggers step.

enum { KEY_PAGE_LAYOUT, KEY_PAGE_LOW, KEY_PAGE_MAP, KEY_PAGE_KEYS, KEY_PAGE_MOUSE };

std::vector<Page> Pages(void)
{
  std::vector<Page> v = {{0, PortText("Layout")}};
  if (PortLowScreenHas(NULL, NULL))
    v.push_back({g_bPad ? static_cast<int>(PAD_PAGE_LOW) : static_cast<int>(KEY_PAGE_LOW), PortText("Lower screen")});
  if (g_bPad) {
    v.push_back({PAD_PAGE_BUTTONS, PortText("Buttons")});
    v.push_back({PAD_PAGE_FEEL, PortText("Feel")});
    v.push_back({PAD_PAGE_MENUS, PortText("In the menus")});
  } else {
    v.push_back({KEY_PAGE_MAP, PortText("Map")});
    v.push_back({KEY_PAGE_KEYS, PortText("Keys")});
    v.push_back({KEY_PAGE_MOUSE, PortText("Mouse")});
  }
  return v;
}

void DrawPageTab(float x, float y, float w, float h, void *pCtx)
{
  const ScDraw &d = *static_cast<const ScDraw *>(pCtx);
  if ((d.n & 1) != 0) {
    UiColor c = kScTabOn.lip;
    c.a = 0.75f;
    UiGradient(x, y, w, h, kScTabOn.top, c, false);
    UiFill(x, y + h - Sc(4), w, Sc(4), kScTabOn.rim);
  } else if ((d.n & 2) != 0) {
    UiFill(x, y, w, h, kScWell);
  }
}

}  // namespace

void PageStrip(const std::vector<Page> &pages, int *pnPage, float fWidth)
{
  int nAt = 0;
  for (size_t i = 0; i < pages.size(); ++i)
    nAt = pages[i].nPage == *pnPage ? static_cast<int>(i) : nAt;
  bool bBefore = false, bAfter = false;
  Decl none;
  const int nLeft = PadWears(PadOn(none, PAD_LT), false, true, &bBefore), nRight = PadWears(PadOn(none, PAD_RT), false, true, &bAfter);
  Decl strip;
  strip.d.layout.sizing.width = Fixed(fWidth);
  strip.d.layout.sizing.height = Fixed(Sc(58));
  strip.d.layout.childAlignment.y = CLAY_ALIGN_Y_CENTER;
  strip.d.layout.childGap = Gap(Fs(6));
  strip.d.border = Border(kScDdRim, 0, 0, 0, Fs(2));
  Open(strip);
  if (nLeft >= 0)
    PadIcon(PAD_LT, 34);
  int nClicked = -1;
  for (int k = 0; k < static_cast<int>(pages.size()); ++k) {
    Decl b;
    b.d.id = Id("ctlpage", k);
    const bool bHot = Over(b.d.id);
    if (Clicked(b.d.id))
      nClicked = k;
    b.d.layout.sizing.width = Grow();
    b.d.layout.sizing.height = Grow();
    b.d.layout.childAlignment.x = CLAY_ALIGN_X_CENTER;
    b.d.layout.childAlignment.y = CLAY_ALIGN_Y_CENTER;
    b.d.custom.customData = Custom(DrawPageTab, kScTab, 0.0f, (k == nAt ? 1 : 0) | (bHot ? 2 : 0));
    Open(b);
    Text(pages[k].pszName, UI_FACE_BOLD, Fs(23), 0.0f, k == nAt || bHot ? kScInkHi : kScInkLabel);
    Close();
  }
  if (nRight >= 0)
    PadIcon(PAD_RT, 34);
  Close();
  const int n = static_cast<int>(pages.size());
  if (nClicked >= 0)
    nAt = nClicked;
  else if (bBefore != bAfter)
    nAt = (nAt + (bAfter ? 1 : n - 1)) % n;
  if (*pnPage != pages[nAt].nPage) {
    *pnPage = pages[nAt].nPage;
    g_fLeftScroll = g_fRightScroll = 0.0f;
    g_bUnits = false;
    Unwait();
    // the d-pad begins on the new page, as on a new tab
    if (nClicked < 0)
      g_nTabStep = 1;
  }
}

namespace {

Decl Column(float fWidth, float fGap)
{
  Decl d;
  d.d.layout.layoutDirection = CLAY_TOP_TO_BOTTOM;
  d.d.layout.sizing.width = Fixed(fWidth);
  d.d.layout.childGap = Gap(Fs(fGap));
  return d;
}

void KeysLayout(float fWidth)
{
  const float fGap = UiPx(Fs(18)), fList = Sc(346), fRest = fWidth - fList - fGap;
  Decl cols;
  cols.d.layout.childGap = Gap(Fs(18));
  Open(cols);
  Open(Column(fList, 7));
  Text(PortText("Ready-made"), UI_FACE_WIDE, Fs(22), 0.0f, kScInkHead);
  std::vector<std::string> names;
  for (const auto &s : kSchemes)
    names.push_back(PortText(s.pszName));
  int nPick = SettingsList("ctlscheme", names, g_edit.nScheme, fList);
  nPick = nPick == g_edit.nScheme ? -1 : nPick;
  Close();
  Open(Column(fRest, 10));
  const bool bChanged = g_edit != PortControlsReady(g_edit.nScheme);
  Decl head;
  head.d.layout.sizing.width = Grow();
  head.d.layout.sizing.height = Fixed(Sc(56));
  head.d.layout.childAlignment.y = CLAY_ALIGN_Y_CENTER;
  Open(head);
  Text(Keep(Together(PortText(kSchemes[g_edit.nScheme].pszName))), UI_FACE_WIDE, Fs(29), 0.0f, kScInkHi);
  Spacer();
  if (bChanged) {
    Decl b;
    b.d.id = Id("ctlready");
    b.d.layout.sizing.width = Fixed(SettingsTextWidth(PortText("Put it back"), UI_FACE_BOLD, 21) + UiPx(Fs(56)));
    b.d.layout.sizing.height = Fixed(Sc(54));
    if (ScMini(b, PortText("Put it back"), 0))
      nPick = g_edit.nScheme;
  }
  Close();
  if (nPick >= 0) {
    g_edit = PortControlsReady(nPick);
    g_nSay = SAY_NONE;
    Unwait();
    Made();
  }
  Text(bChanged ? PortText("Changed by you") : Keep(Together(PortText(kSchemes[g_edit.nScheme].pszAbout))), UI_FACE_TEXT, Fs(21),
       0.0f, bChanged ? kGold : kScInkButton, -1, 1.2f);
  Decl two;
  two.d.layout.childGap = Gap(Fs(14));
  Open(two);
  const float fHalf = floorf((fRest - UiPx(Fs(14))) / 2);
  SettingsRowWidthSet(fHalf);
  Open(Column(fHalf, 0));
  CommandBox(2);
  Close();
  Open(Column(fHalf, 0));
  SettingsBoxOpen("ctlbox", 3, "");
  CommandGrid();
  Close();
  Close();
  Close();
  Close();
  Close();
}

void BigTab(const std::vector<int> &mouse, const std::vector<int> &scrolling, void (*pfnRow)(int), float fWidth, float fHeight)
{
  Open(Column(fWidth, 8));
  // the controller first, as a device's own
  const int nDevice = SettingsRadios("ctldevice", 0, {PortText("Controller"), PortText("Keyboard and mouse"), PortText("Touchscreen")},
                                     g_bPad ? 0 : g_bTouch ? 2 : 1, true, false, false, fWidth);
  if (nDevice >= 0) {
    g_bPad = g_bPadLast = nDevice == 0;
    g_bTouch = g_bTouchLast = nDevice == 2;
    g_bUnits = false;
    Unwait();
  }
  PadDropStep();
  if (g_bTouch) {
    PadStartNext();
    TouchTab(fWidth, fHeight - Sc(60) - UiPx(Fs(8)));
    Close();
    return;
  }
  int *pnPage = g_bPad ? &g_nPadPage : &g_nKeyPage;
  PageStrip(Pages(), pnPage, fWidth);
  const float fPage = fHeight - Sc(60 + 58) - 2 * UiPx(Fs(8));
  const float fGap = Sc(14), fCol = floorf((fWidth - fGap) / 2);
  Decl page = Column(fWidth, 8);
  page.d.layout.sizing.height = Fixed(fPage);
  Open(page);
  PadStartNext();
  if (g_bPad ? *pnPage == PAD_PAGE_LOW : *pnPage == KEY_PAGE_LOW) {
    LowTab(fWidth, fPage, g_bPad);
  } else if (g_bPad) {
    PadTabPage(*pnPage, fWidth, fPage);
  } else if (*pnPage == KEY_PAGE_LAYOUT) {
    KeysLayout(fWidth);
  } else if (*pnPage == KEY_PAGE_MOUSE) {
    SettingsRowWidthSet(fWidth);
    RowsBox(5, "", mouse, pfnRow);
  } else {
    const bool bMap = *pnPage == KEY_PAGE_MAP;
    ScrollOpen("ctlpages", "ctlpagesrows", fWidth, g_fLeftScroll, g_fLeftMax);
    SettingsRowWidthSet(fCol);
    Decl cols;
    cols.d.layout.childGap = static_cast<uint16_t>(fGap);
    Open(cols);
    Open(Column(fCol, 14));
    if (bMap) {
      MapBox(0, {PORT_ACT_UP, PORT_ACT_LEFT, PORT_ACT_DOWN, PORT_ACT_RIGHT});
    } else {
      ActBox(3, PortText("Selecting units"), {PORT_ACT_ARMY, PORT_ACT_SCREEN, PORT_ACT_IDLE, PORT_ACT_KIND});
      ActBox(6, PortText("In a game"), {PORT_ACT_CHAT, PORT_ACT_MENU, PORT_ACT_HELP, PORT_ACT_TERRAIN, PORT_ACT_VIEW,
                                        PORT_ACT_ART, PORT_ACT_DEBUG});
    }
    Close();
    Open(Column(fCol, 14));
    if (bMap) {
      ActBox(7, PortText("Looking"), {PORT_ACT_LOOK, PORT_ACT_ALERT, PORT_ACT_CLOSER, PORT_ACT_FURTHER});
      RowsBox(1, PortText("Scrolling"), scrolling, pfnRow);
    } else {
      GroupsBox(4);
    }
    Close();
    Close();
    ScrollClose();
    ScrollBar("ctlpages", "ctlpagesrows", g_fLeftScroll, g_fLeftMax);
  }
  Close();
  Close();
}

}  // namespace

void ControlsTabOpen(void)
{
  PortControlsLoad();
  g_edit = g_opened = PortControlsNow();
  for (int k = 0; k < PORT_SCHEMES; ++k) {
    const PortControls c = PortControlsReady(k);
    PortCardKeys keys;
    keys.Make(c, false);
    BoardMake(&g_boards[k], c, keys, NULL);
  }
  // on a controller's own half when one was used last; else on the half looked at last, which on
  // a device with its own buttons begins as the controller's
  g_bPad = PortPadConnected() && (PadShown() || g_bPadLast);
  g_bTouch = !g_bPad && g_bTouchLast;
  LowTabOpen();
  PadTabOpen();
  TouchTabOpen();
  Unwait();
  g_nSay = SAY_NONE;
  g_bUnits = false;
  g_fLeftScroll = g_fRightScroll = 0.0f;
  Made();
}

// The Touchscreen half's HUD layout, from the HUD tab.
void ControlsTouchShow(void)
{
  g_bPad = g_bPadLast = false;
  g_bTouch = g_bTouchLast = true;
  TouchTabShow();
}

void ControlsTabAccept(void)
{
  LowTabAccept();
  PadTabAccept();
  TouchTabAccept();
  if (g_edit != g_opened)
    PortControlsSet(g_edit);
  g_opened = g_edit;
}

void ControlsTabRestore(void)
{
  LowTabRestore();
  if (g_bPad) {
    PadTabRestore();
    return;
  }
  if (g_bTouch && SettingsBig()) {
    TouchTabRestore();
    return;
  }
  g_edit = PortControlsReady(PORT_SCHEME_CLASSIC);
  g_nSay = SAY_NONE;
  Unwait();
  Made();
}

int ControlsTabChanges(void)
{
  int n = (g_edit.nLayout != g_opened.nLayout) + (g_edit.bFast != g_opened.bFast) + (g_edit.card != g_opened.card);
  for (int i = 0; i < PORT_ACTS; ++i)
    n += g_edit.keys[i] != g_opened.keys[i];
  return (n == 0 && g_edit != g_opened ? 1 : n) + PadTabChanges() + LowTabChanges() + TouchTabChanges();
}

// The frame's keys while a key is asked for or the units are open: true when they are the tab's.
bool ControlsTabKeys(void)
{
  if (HudLayWide() || SetupsBusy())
    return true;
  if (g_bPad || (g_bTouch && SettingsBig()))
    return PadTabKeys();
  if (g_bUnits) {
    if (Key(VK_ESCAPE))
      g_bUnits = false;
    return true;
  }
  if (g_nWaitAct < 0 && g_nWaitCommand < 0)
    return false;
  for (int k : g_keys) {
    if (k == VK_SHIFT || k == VK_CONTROL || k == VK_MENU || (k >= VK_LSHIFT && k <= VK_RMENU))
      continue;
    const int nAct = g_nWaitAct, nSlot = g_nWaitSlot, nCommand = g_nWaitCommand;
    Unwait();
    if (k == VK_ESCAPE)
      break;
    const unsigned nKey = PortHotkeyHeld(static_cast<unsigned>(k));
    if (nCommand >= 0) {
      if (const PortCardButton *b = ButtonAt(CardOf(kUnits[g_nUnit].nCard), nSlot))
        CommandSet(nCommand, g_cardKeys.Key(b->nStr, b->nSlot, b->cOwn), nKey);
    } else if (k == VK_BACK) {
      KeySet(nAct, nSlot, 0);
    } else if (Reserved(nKey)) {
      Say(nAct, PortText("That key cannot be used."), g_edit, false);
    } else {
      KeySet(nAct, nSlot, nKey);
    }
    break;
  }
  return true;
}

void ControlsTab(const std::vector<int> &mouse, const std::vector<int> &scrolling, void (*pfnRow)(int), float fWidth,
                 float fHeight)
{
  // a click elsewhere leaves a key as it was, and closes the units
  if (g_bReleased) {
    if (g_nWaitAct >= 0 && !Over(KeyId(g_nWaitAct, g_nWaitSlot)))
      Unwait();
    if (g_nWaitCommand >= 0 && !Over(Id("ctlcmd", g_nWaitSlot)))
      Unwait();
    if (g_bUnits && !Over(Id("ctlunits")) && !Over(Id("ctlunit")))
      g_bUnits = false;
  }
  if (SettingsBig()) {
    BigTab(mouse, scrolling, pfnRow, fWidth, fHeight);
    return;
  }
  Decl body;
  body.d.layout.layoutDirection = CLAY_TOP_TO_BOTTOM;
  body.d.layout.sizing.width = Fixed(fWidth);
  body.d.layout.sizing.height = Fixed(fHeight);
  body.d.layout.childGap = Gap(Fs(16));
  Open(body);
  const int nDevice = SettingsRadios("ctldevice", 0, {PortText("Keyboard and mouse"), PortText("Controller")}, g_bPad ? 1 : 0,
                                     true, false, false);
  if (nDevice >= 0 && g_bPad != (nDevice == 1)) {
    g_bPad = g_bPadLast = nDevice == 1;
    g_bUnits = false;
    Unwait();
  }
  if (g_bPad) {
    PadTab(fWidth, fHeight - Sc(28) - UiPx(Fs(16)));
    Close();
    return;
  }
  SchemeCards(fWidth);
  const float fGap = Sc(22), fCol = floorf((fWidth - fGap) / 2);
  SettingsRowWidthSet(fCol);
  // the open list has the wheel, not the columns under it
  const int nWheel = g_nWheel;
  if (g_bUnits)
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
  Decl board;
  board.d.layout.sizing.width = Fixed(fCol);
  board.d.layout.sizing.height = Fixed(Sc(168));
  board.d.custom.customData = Custom(DrawBoard, kScButton, 1.0f, PORT_SCHEMES);
  Open(board);
  Close();
  Legend();
  ScrollOpen("ctlleft", "ctlleftrows", fCol, g_fLeftScroll, g_fLeftMax);
  MapBox(0, {PORT_ACT_UP, PORT_ACT_LEFT, PORT_ACT_DOWN, PORT_ACT_RIGHT, PORT_ACT_LOOK, PORT_ACT_ALERT, PORT_ACT_CLOSER,
             PORT_ACT_FURTHER});
  RowsBox(1, PortText("Scrolling"), scrolling, pfnRow);
  ScrollClose();
  ScrollBar("ctlleft", "ctlleftrows", g_fLeftScroll, g_fLeftMax);
  Close();
  ScrollOpen("ctlright", "ctlrightrows", fCol, g_fRightScroll, g_fRightMax);
  if (g_bUnits)
    g_nWheel = nWheel;
  CommandBox(2);
  ActBox(3, PortText("Selecting units"), {PORT_ACT_ARMY, PORT_ACT_SCREEN, PORT_ACT_IDLE, PORT_ACT_KIND});
  GroupsBox(4);
  RowsBox(5, PortText("Mouse"), mouse, pfnRow);
  ActBox(6, PortText("In a game"), {PORT_ACT_CHAT, PORT_ACT_MENU, PORT_ACT_HELP, PORT_ACT_TERRAIN, PORT_ACT_VIEW,
                                    PORT_ACT_ART, PORT_ACT_DEBUG});
  ScrollClose();
  Close();
  ScrollBar("ctlright", "ctlrightrows", g_fRightScroll, g_fRightMax);
  Close();
}

}  // namespace Front
