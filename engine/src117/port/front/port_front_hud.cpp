// port_front_hud.cpp -- Settings' HUD tab: a card for each design the player can choose, with a plan
// of its panels at the screen's shape, Classic and Mech first and the player's own after them
// (port_hud.h, PortHudDesigns); under them a live picture of the chosen one over a map, as its
// picks stand, and its choices in boxes: where it sits, what it looks like, what it shows, and in
// replays. The rows Settings keeps itself (the unit portrait, Classic's look) are drawn by
// Settings. As on every tab, nothing applies until Accept; the picks are Settings' "hud" section
// (port_hud.h), written only when they differ from what was saved.
#include <windows.h>
#include <math.h>
#include <string.h>
#include <array>
#include <map>
#include <memory>
#include <string>
#include <vector>
#include <SDL3/SDL.h>
#include "port_frontkit.h"
#include "port_frontscreens.h"
#include "port_front_internal.h"
#include "port_ui.h"
#include "../hud/port_hud.h"
#include "../hud/port_hudbind.h"
#include "../hud/port_hudfile.h"
#include "../hud/port_hudplay.h"
#include "../hud/port_hudstate.h"    // PortHudState, the picture's
#include "../platform/port_paths.h"  // PortDataFolder
#include "glues.h"                   // mem_free
#include "gluMap.h"                  // FindMapFile
#include "maphdr.h"                  // get_map_chk
#include "port_frontlobby.h"         // MapTerrainRgba
#include "../platform/port_settings.h"
#include "../platform/port_util.h"
#include "../render/port_present.h"  // PortPresentGpu

using namespace FrontKit;

namespace Front {

namespace {

// The tab's picks: the keys changed since it opened, by key, "" for the design's own.
std::map<std::string, std::string> g_edits;
std::vector<PortHudDesignInfo> g_designs;
int g_nFirst;          // the first card the list shows
float g_fPaneScroll;   // the pane's scroll, and how far it goes
float g_fLookScroll, g_fLookMax;  // the same of the box under the picture
float g_fPaneMax;

std::string Saved(const std::string &key) {
  char sz[512];
  return PortSettingString("hud", key.c_str(), sz, sizeof sz) ? std::string(sz) : std::string();
}

std::string Value(const std::string &key, const char *pszDefault = "") {
  auto it = g_edits.find(key);
  const std::string v = it != g_edits.end() ? it->second : Saved(key);
  return v.empty() ? std::string(pszDefault) : v;
}

void Pick(const std::string &key, const std::string &value) { g_edits[key] = value; }

// A design read for the tab: its options, its lights and its panels laid out at the screen's
// shape, kept while its files and picks are the same.
struct Loaded {
  std::string key;
  bool bOk = false;
  std::unique_ptr<HudDesign> pDesign;
  std::unique_ptr<HudDesign> pReplay;  // the replay layout its layout names, read, or none
  std::vector<std::string> errors;
  std::vector<std::array<float, 4>> plan;  // the panels, 0 to 1 of the screen
  double sideL = 0, sideR = 0;             // its side columns, units (HudPlayer::Sides)
  unsigned int nRead = 0;                  // the reads so far of all designs when this was read
  std::unique_ptr<HudPlayer> pShown;       // the picture's player, laid out at its box
  bool bShownReplay = false;               // and whether it plays the replay layout
  int nShownW = 0, nShownH = 0;
};
std::map<std::string, Loaded> g_loaded;  // by design id
unsigned int g_nReads;

float Aspect(void) { return UiHeight() > 0 ? static_cast<float>(UiWidth()) / UiHeight() : 16.0f / 9.0f; }

// The panels of a design laid out at the screen's shape, and its side columns.
std::vector<std::array<float, 4>> PlanOf(HudDesign *pDesign, double *pfLeft, double *pfRight) {
  std::vector<std::array<float, 4>> plan;
  HudPlayer player;
  player.Load(pDesign);
  const int nH = 1080, nW = static_cast<int>(lroundf(nH * Aspect()));
  player.Layout(nW, nH);
  player.Sides(pfLeft, pfRight);
  HudEnv env;
  player.Frame(env);
  const std::vector<HudPanelFrame> &frames = player.PanelFrames();
  for (size_t p = 0; p < pDesign->panels.size(); ++p) {
    double r[4];
    if (p < frames.size() && !frames[p].bVisible)
      continue;
    if (player.PanelRect(static_cast<int>(p), r) && r[2] > 0 && r[3] > 0)
      plan.push_back({static_cast<float>(r[0] / player.LW()), static_cast<float>(r[1] / player.LH()),
                      static_cast<float>(r[2] / player.LW()), static_cast<float>(r[3] / player.LH())});
  }
  return plan;
}

Loaded &Load(const std::string &id) {
  Loaded &l = g_loaded[id];
  // read again when a pick of its changes, and not otherwise: the files are not looked at each frame
  std::string key = Value("layout") + "|" + Value("size") + "|" + Value("material") + "|" + Value(id + ".light") + "|" +
                    std::to_string(static_cast<int>(Aspect() * 100));
  const std::string options = id + ".option.", replayOptions = id + ".replay.option.";
  for (const auto &e : g_edits)
    if (e.first.compare(0, options.size(), options) == 0 || e.first.compare(0, replayOptions.size(), replayOptions) == 0)
      key += "|" + e.first + "=" + e.second;
  if (key == l.key)
    return l;
  l.key = key;
  l.bOk = false;
  l.pShown.reset();  // it points at the design
  l.pDesign.reset(new HudDesign);
  l.pReplay.reset();
  l.errors.clear();
  l.plan.clear();
  l.sideL = l.sideR = 0;
  l.nRead = ++g_nReads;
  std::string layout, style;
  std::vector<std::string> warnings;
  if (!PortHudDesignFiles(id, Value("layout", "span"), Value("size", "full"), Value("material", "gunmetal"), &layout,
                          &style, NULL, Aspect())) {
    if (id != "classic")
      l.errors.push_back(PortText("Its files are not there."));
    return l;
  }
  l.bOk = PortHudRead(layout, style, Value(id + ".light"), [&](const std::string &o) { return Value(options + o); },
                      l.pDesign.get(), &l.errors, &warnings);
  if (!l.bOk)
    return l;
  // the replay layout it names, for its own options
  if (!l.pDesign->replay.empty()) {
    std::unique_ptr<HudDesign> pReplay(new HudDesign);
    std::vector<std::string> errors, replayWarnings;
    if (PortHudRead(layout.substr(0, layout.find_last_of("/\\") + 1) + l.pDesign->replay, style, Value(id + ".light"),
                    [&](const std::string &o) {
                      const std::string v = Value(replayOptions + o);
                      return v.empty() ? Value(options + o) : v;
                    },
                    pReplay.get(), &errors,
                    &replayWarnings))
      l.pReplay = std::move(pReplay);
  }
  l.plan = PlanOf(l.pDesign.get(), &l.sideL, &l.sideR);
  return l;
}

// Mech's three places, a plan of each, read once a dialog.
const char *const kPlaces[] = {"span", "flank", "flank-right"};
std::vector<std::array<float, 4>> g_places[3];
bool g_bPlaces;

void PlacesRead(void) {
  if (g_bPlaces)
    return;
  g_bPlaces = true;
  for (int k = 0; k < 3; ++k) {
    std::string layout, style;
    std::vector<std::string> errors, warnings;
    HudDesign design;
    double sideL = 0, sideR = 0;
    g_places[k].clear();
    if (PortHudDesignFiles("mech", kPlaces[k], "full", "gunmetal", &layout, &style, NULL, Aspect()) &&
        PortHudRead(layout, style, "", [](const std::string &) { return std::string(); }, &design, &errors, &warnings))
      g_places[k] = PlanOf(&design, &sideL, &sideR);
  }
}

// A plan: the screen at its shape, dark, and the panels on it.
void DrawPanels(float x, float y, float w, float h, const std::vector<std::array<float, 4>> &plan, bool bLit) {
  UiFill(x, y, w, h, UiColor{0.02f, 0.03f, 0.05f, 1.0f}, Sc(4));
  UiRing(x, y, w, h, kScWellRim, Sc(4), Sc(1.5f));
  const UiColor panel = bLit ? kScInkHi : kScInkButton;
  const UiColor fill = UiColor{panel.r, panel.g, panel.b, 0.35f};
  for (const auto &r : plan) {
    const float rx = x + r[0] * w, ry = y + r[1] * h, rw = r[2] * w, rh = r[3] * h;
    UiFill(rx, ry, rw, rh, fill, Sc(1));
    UiRing(rx, ry, rw, rh, panel, Sc(1), Sc(1));
  }
}

// A card's plan. Classic's is the original's console across the foot: the minimap, the status
// panel and the command card, at 4:3 in the middle of the screen.
void DrawPlan(float x, float y, float w, float h, void *pCtx) {
  const ScDraw &d = *static_cast<const ScDraw *>(pCtx);
  static const std::vector<std::array<float, 4>> none;
  if (d.n < 0 || d.n >= static_cast<int>(g_designs.size()))
    return;
  if (g_designs[d.n].id == "classic") {
    const float fShare = SDL_min(1.0f, (4.0f / 3.0f) / Aspect()), fLeft = (1.0f - fShare) / 2;
    const auto at = [&](float px, float py, float pw) {
      return std::array<float, 4>{fLeft + px / 640.0f * fShare, py / 480.0f, pw / 640.0f * fShare, 1.0f - py / 480.0f};
    };
    DrawPanels(x, y, w, h, {at(0, 315, 150), at(150, 388, 345), at(495, 350, 145)}, d.f > 0.5f);
    return;
  }
  auto it = g_loaded.find(g_designs[d.n].id);
  DrawPanels(x, y, w, h, it == g_loaded.end() ? none : it->second.plan, d.f > 0.5f);
}

void DrawPlace(float x, float y, float w, float h, void *pCtx) {
  const ScDraw &d = *static_cast<const ScDraw *>(pCtx);
  DrawPanels(x, y, w, h, g_places[SDL_clamp(d.n, 0, 2)], d.f > 0.5f);
}

// ---------------------------------------------------------------------------
// The pieces the choices are made of.

void Note(const std::string &s, UiColor c) {
  Text(Keep(s), UI_FACE_TEXT, Fs(SettingsSize(16, 19)), 0.0f, c, -1, 1.2f);
}

// A choice's row, left open: its label, and what the foot of the well says of it while it is under
// the pointer.
void RowOpen(const char *pszId, int nIndex, const char *pszLabel, const char *pszLine, bool bLive = true) {
  Decl g;
  g.d.id = Id(pszId, nIndex);
  g.d.layout.layoutDirection = CLAY_TOP_TO_BOTTOM;
  g.d.layout.sizing.width = Grow();
  g.d.layout.childGap = Gap(Fs(7));
  if (Over(g.d.id) && pszLine != NULL)
    SettingsHelp(pszLabel, pszLine);
  Open(g);
  Text(Keep(pszLabel), UI_FACE_BOLD, Fs(SettingsSize(18, 23)), 0.0f, bLive ? kScInkLabel : kScInkOff);
}

// A row that is one check box.
bool CheckRow(const char *pszId, const char *pszLabel, const char *pszLine, bool bOn) {
  Decl g;
  g.d.id = Id("hudcheckrow", static_cast<int>(Id(pszId).id & 0x7FFFFFFF));
  g.d.layout.sizing.width = Grow();
  if (Over(g.d.id))
    SettingsHelp(pszLabel, pszLine);
  Open(g);
  const bool bClicked = SettingsCheck(pszId, 0, pszLabel, bOn, true, false);
  Close();
  return bClicked;
}

// A row of colours to pick: the lights (the design's own, six of Hyperion's) and the selection's
// boxes (classic's blue, the design's light, the same six). One that is no colour is its word.
struct Swatch {
  const char *pszValue, *pszLabel;
};
const Swatch kLights[] = {{"", PT_("The HUD\xE2\x80\x99s own")}, {"#3fa9ff", PT_("Blue")}, {"#39e0c8", PT_("Teal")},
                          {"#5be35b", PT_("Green")}, {"#ffb030", PT_("Amber")}, {"#ff4a3d", PT_("Red")},
                          {"#b07cff", PT_("Violet")}};
const Swatch kBoxes[] = {{"", PT_("As classic")},    {"light", PT_("As the lights")}, {"#3fa9ff", PT_("Blue")},
                         {"#39e0c8", PT_("Teal")},   {"#5be35b", PT_("Green")}, {"#ffb030", PT_("Amber")},
                         {"#ff4a3d", PT_("Red")},    {"#b07cff", PT_("Violet")}};

void DrawSwatch(float x, float y, float w, float h, void *pCtx) {
  const ScDraw &d = *static_cast<const ScDraw *>(pCtx);
  const char *pszColour = ((d.n & 64) != 0 ? kBoxes : kLights)[d.n & 15].pszValue;
  float c[4] = {0.0f, 0.0f, 0.0f, 1.0f};
  const bool bOn = (d.n & 16) != 0, bHot = (d.n & 32) != 0;
  if (pszColour[0] == '#' && HudParseColour(pszColour, c))
    UiFill(x + Sc(3), y + Sc(3), w - Sc(6), h - Sc(6), UiColor{c[0], c[1], c[2], 1.0f}, Sc(2));
  else
    UiFill(x, y, w, h, kScMenuFill, Sc(4));
  UiRing(x, y, w, h, bOn ? kScInkHi : bHot ? kScInkButton : kScWellRim, Sc(4), Sc(bOn ? 3.0f : 1.5f));
}

template <size_t N>
void Swatches(const char *pszId, const char *pszLabel, const char *pszLine, const std::string &key,
              const Swatch (&list)[N]) {
  RowOpen(Keep(std::string(pszId) + "row"), 0, pszLabel, pszLine);
  const std::string now = Value(key);
  SettingsWrap wrap = {UiPx(Fs(7))};
  for (int k = 0; k < static_cast<int>(N); ++k) {
    const bool bWord = list[k].pszValue[0] != '#';
    const char *pszWord = PortText(list[k].pszLabel);
    const float w = bWord ? SettingsTextWidth(pszWord, UI_FACE_BOLD, SettingsSize(16, 20)) + UiPx(Fs(22)) : Sc(38);
    wrap.Next(w);
    Decl sw;
    sw.d.id = Id(pszId, k);
    const bool bOn = SDL_strcasecmp(now.c_str(), list[k].pszValue) == 0;
    const bool bHot = Over(sw.d.id);
    if (Clicked(sw.d.id))
      Pick(key, list[k].pszValue);
    sw.d.layout.sizing.width = Fixed(w);
    sw.d.layout.sizing.height = Fixed(Sc(34));
    sw.d.layout.childAlignment.x = CLAY_ALIGN_X_CENTER;
    sw.d.layout.childAlignment.y = CLAY_ALIGN_Y_CENTER;
    sw.d.custom.customData =
        Custom(DrawSwatch, kScButton, 0.0f, k | (bOn ? 16 : 0) | (bHot ? 32 : 0) | (list == kBoxes ? 64 : 0));
    Open(sw);
    if (bWord)
      Text(pszWord, UI_FACE_BOLD, Fs(SettingsSize(16, 20)), 0.0f, bOn || bHot ? kScInkHi : kScInkButton);
    Close();
  }
  wrap.End();
  Close();
}

// The map raised over the HUD, for every design (port_view.cpp): 0 to 200 px
// at 1080p. The slider is dragged, or stepped while the pointer is on it: the arrows by 1, with
// Shift or Page Up and Page Down by 10, Home and End to its ends. Reset puts it back to 0.
const int kRaiseMost = 200;
bool g_bRaiseDrag;

int Raised(void) { return SDL_clamp(atoi(Value("mapRaise", "0").c_str()), 0, kRaiseMost); }

void PickRaise(int n) {
  n = SDL_clamp(n, 0, kRaiseMost);
  Pick("mapRaise", n > 0 ? std::to_string(n) : std::string());
}

void RaiseRow(bool bLive) {
  RowOpen("hudraiserow", 0, PortText("Move the map up"),
          PortText("Brings units out from under the panels. You lose as much at the top."), bLive);
  int n = Raised();
  Decl line;
  line.d.layout.sizing.width = Grow();
  line.d.layout.childGap = Gap(Fs(16));
  line.d.layout.childAlignment.y = CLAY_ALIGN_Y_CENTER;
  Open(line);
  const Clay_ElementId id = Id("hudraise");
  const bool bOver = bLive && Over(id);
  if (g_bPressed && bOver && !PadParked())
    g_bRaiseDrag = true;
  if (const int nTurn = bLive ? PadTurn(id) : 0) {
    PickRaise(n + 10 * nTurn);
    n = Raised();
  }
  if (!g_bDown || !bLive)
    g_bRaiseDrag = false;
  if (g_bRaiseDrag) {
    const Clay_ElementData e = Clay_GetElementData(id);
    if (e.found && e.boundingBox.width > Sc(18)) {
      const float f = SDL_clamp((g_mouseX - e.boundingBox.x - Sc(9)) / (e.boundingBox.width - Sc(18)), 0.0f, 1.0f);
      n = static_cast<int>(lroundf(f * kRaiseMost));
      PickRaise(n);
    }
  } else if (bOver) {
    const int nStep = (SDL_GetModState() & SDL_KMOD_SHIFT) != 0 ? 10 : 1;
    int nTo = n;
    if (Key(VK_LEFT) || Key(VK_DOWN))
      nTo -= nStep;
    if (Key(VK_RIGHT) || Key(VK_UP))
      nTo += nStep;
    if (Key(VK_NEXT))
      nTo -= 10;
    if (Key(VK_PRIOR))
      nTo += 10;
    if (Key(VK_HOME))
      nTo = 0;
    if (Key(VK_END))
      nTo = kRaiseMost;
    if (nTo != n) {
      PickRaise(nTo);
      n = Raised();
    }
  }
  Decl sl;
  sl.d.id = id;
  sl.d.layout.sizing.width = Grow();
  sl.d.layout.sizing.height = Fixed(Sc(32));
  sl.d.custom.customData = Custom(DrawScSlider, kScButton, static_cast<float>(n) / kRaiseMost,
                                  (bOver || g_bRaiseDrag ? 1 : 0) | (bLive ? 0 : 2));
  Open(sl);
  Close();
  Text(Keep(PortTextF("{0} px", {std::to_string(n)})), UI_FACE_BOLD, Fs(SettingsSize(18, 23)), 0.0f, !bLive ? kScInkOff : kScInkHi);
  Decl reset;
  reset.d.id = Id("hudraisereset");
  reset.d.layout.sizing.width = Fixed(SettingsTextWidth(PortText("Reset"), UI_FACE_TEXT, 16) + UiPx(Fs(48)));
  reset.d.layout.sizing.height = Fixed(Sc(42));
  if (ScMini(reset, PortText("Reset"), 0, bLive && n > 0))
    PickRaise(0);
  Close();
  if (!bLive)
    SettingsWhy(PortText("Not needed at the sides: the map is beside the panels."));
  Close();
}

// ---------------------------------------------------------------------------
// The picture: the chosen design over a part of a melee map at the screen's shape, as
// the game would show it with the tab's picks: the map from its left edge, low on it, beside a
// side column or raised. Drawn on the GPU into its box between the frame's other parts
// (port_hud.h, PortHudPreview); the box itself is black until then.

// The map: the first of a few melee maps every install has, read once.
struct PreviewMap {
  bool bTried = false;
  std::string title;
  std::vector<BYTE> chk;
  int nTilesW = 0, nTilesH = 0;
  std::vector<unsigned char> rgba;  // the picture, in the game's pixels
  int w = 0, h = 0;
  unsigned long long key = 0;
};
PreviewMap g_previewMap;
PortHudState g_previewState;
HudEnv g_previewEnv;
std::vector<bool> g_previewHidden;
Uint64 g_nPreviewMs;
bool g_bPreviewReplay;  // the picture is a replay's, while the pointer is on the replays' choices

void PreviewMapRead(void) {
  PreviewMap &m = g_previewMap;
  if (m.bTried)
    return;
  m.bTried = true;
  // in the install's Maps, or a map folder's own (--maps)
  static const char *const kMaps[][2] = {{"Maps\\(2)Bottleneck.scm", "Bottleneck"},
                                         {"(2)Bottleneck.scm", "Bottleneck"},
                                         {"Maps\\(4)Lost Civilization.scm", "Lost Civilization"},
                                         {"(4)Lost Civilization.scm", "Lost Civilization"}};
  for (const auto &map : kMaps) {
    char szPath[MAX_PATH];
    if (!FindMapFile(map[0], szPath, sizeof szPath))
      continue;
    DWORD cb = 0;
    BYTE *p = static_cast<BYTE *>(get_map_chk(szPath, &cb));
    if (p == NULL)
      continue;
    std::vector<unsigned char> one;
    if (MapTerrainRgba(p, cb, 0, 0, 1, 1, &one, &m.nTilesW, &m.nTilesH)) {
      m.chk.assign(p, p + cb);
      m.title = map[1];
    }
    mem_free(p, __FILE__, __LINE__);
    if (!m.chk.empty())
      return;
  }
}

// The picture for the screen's shape, nW game pixels across, past a left column of fLeft pixels
// and raised nRaise: made again when one of them changes.
void PreviewMapPicture(int nW, int nLeft, int nRaise) {
  PreviewMap &m = g_previewMap;
  if (m.chk.empty() || nW <= 0)
    return;
  const int nH = 480;
  const int x0 = -nLeft;
  const int y0 = SDL_max(0, m.nTilesH * 32 - nH - 96) + nRaise;
  const unsigned long long key = (static_cast<unsigned long long>(nW) << 40) ^ (static_cast<unsigned long long>(x0 & 0xFFFFF) << 20) ^
                                 static_cast<unsigned long long>(y0);
  if (key == m.key && !m.rgba.empty())
    return;
  if (MapTerrainRgba(m.chk.data(), static_cast<DWORD>(m.chk.size()), x0, y0, nW, nH, &m.rgba)) {
    m.w = nW;
    m.h = nH;
    m.key = key;
  }
}

// What the picture's readouts show: a game a few minutes in.
void PreviewStateFill(void) {
  PortHudState &s = g_previewState;
  s = PortHudState();
  s.bInGame = true;
  s.nSeconds = 420;
  s.nRace = 1;
  s.nColour = 0xF40404;
  s.nMinerals = 1250;
  s.nGas = 640;
  s.nSupplyUsed = s.anSupplyUsed[1] = 74;
  s.nSupplyMax = s.anSupplyMax[1] = 134;
  s.nApm = 186;
  s.nIdleWorkers = 2;
  s.nArmy = 38;
  s.anGroups[1] = 12;
  s.anGroups[2] = 8;
  s.anGroups[3] = 1;
  s.nGroupLast = -1;
  s.bTerrain = true;
  for (int i = 0; i < PORT_HUD_BTN_KINDS; ++i)
    s.abButton[i] = i != PORT_HUD_BTN_MESSAGING;
  if (g_bPreviewReplay) {
    // two players, a third of the way in, the figures at the side
    s.bReplay = true;
    s.bStatsSide = true;
    s.fProgress = 0.35;
    s.nReplaySeconds = 420;
    s.nReplayLength = 1200;
    s.nSpeedStep = 6;
    SDL_strlcpy(s.szSpeed, "Fastest", sizeof s.szSpeed);
    s.nPlayers = s.nTeams = 2;
    for (int i = 0; i < 2; ++i) {
      PortHudPlayer &p = s.aPlayers[i];
      p.nSlot = i;
      p.nRace = i + 1;
      p.nColour = i == 0 ? 0xF40404 : 0x0C48CC;
      // {0} the player's number
      SDL_strlcpy(p.szName, PortTextF("Player {0}", {std::to_string(i + 1)}).c_str(), sizeof p.szName);
      p.nMinerals = 1250 - 430 * i;
      p.nGas = 640 - 210 * i;
      p.nSupplyUsed = 74 - 6 * i;
      p.nSupplyMax = 134 - 16 * i;
      p.nWorkers = 38 - 3 * i;
      p.nApm = 186 - 22 * i;
      p.bSeen = p.bEye = true;
      p.nArmySupply = 36 - 3 * i;
      p.nArmyValue = 2900 - 350 * i;
      p.nIncomeMinerals = 1640 - 120 * i;
      p.nIncomeGas = 480 - 60 * i;
    }
  }
  g_previewEnv.Fill(s);
}

// The box's draw: the picture at the screen's shape at its left, black, and its place in the
// frame's list. The box is as wide as the pane, so its width never comes from the picture's.
void DrawPreview(float x, float y, float w, float h, void *pCtx) {
  const ScDraw &d = *static_cast<const ScDraw *>(pCtx);
  w = SDL_min(w, h * Aspect());
  h = w / Aspect();
  UiFill(x, y, w, h, UiColor{0.0f, 0.0f, 0.0f, 1.0f});
  auto it = g_loaded.find(Value("design", "classic"));
  if (d.n == 1 && it != g_loaded.end() && it->second.pShown) {
    PortHudPreview p;
    p.x = x;
    p.y = y;
    p.w = w;
    p.h = h;
    UiPrims(&p.nAtPrim);
    p.pPlayer = it->second.pShown.get();
    p.pEnv = &g_previewEnv;
    p.pState = &g_previewState;
    p.nKey = it->second.nRead * 2 + (it->second.bShownReplay ? 1 : 0);
    if (!g_previewMap.rgba.empty()) {
      p.pMap = g_previewMap.rgba.data();
      p.nMapW = g_previewMap.w;
      p.nMapH = g_previewMap.h;
      p.nMapKey = g_previewMap.key;
    }
    p.pHidden = &g_previewHidden;
    PortHudPreviewSet(p);
  }
  UiRing(x, y, w, h, kScWellRim, 0.0f, Sc(1.5f));
}


// The live picture, fWidth pixels wide at most and fHeight high: the chosen design over a map as its
// picks stand, a replay's while the pointer is on the replays' choices.
void Preview(float fWidth, float fHeight) {
  const std::string id = Value("design", "classic");
  if (id == "classic" || !PortPresentGpu())
    return;
  // over a game the picture is the game's own console, which takes the design on Accept: the
  // picture's drawing is the menus' (PortGpuUiEnd), and it shares the console's
  if (SettingsInGame()) {
    Note(PortText("In a game, your console takes the design once you accept it."), kScInkMenu);
    return;
  }
  Loaded &l = Load(id);
  if (!l.bOk)
    return;
  const float fAspect = Aspect();
  const float h = SDL_min(fWidth / fAspect, fHeight), w = h * fAspect;
  const int nW = SDL_max(1, static_cast<int>(lroundf(w))), nH = SDL_max(1, static_cast<int>(lroundf(h)));
  const bool bReplay = g_bPreviewReplay && l.pReplay;
  // its player, laid out at the box, its clock the window's
  if (!l.pShown || l.bShownReplay != bReplay) {
    l.pShown.reset(new HudPlayer);
    l.pShown->Load(bReplay ? l.pReplay.get() : l.pDesign.get());
    l.bShownReplay = bReplay;
    l.nShownW = l.nShownH = 0;
  }
  if (nW != l.nShownW || nH != l.nShownH) {
    l.pShown->Layout(nW, nH);
    l.nShownW = nW;
    l.nShownH = nH;
  }
  const Uint64 nNow = SDL_GetTicks();
  const double dt = g_nPreviewMs != 0 ? static_cast<double>(nNow - g_nPreviewMs) : 0.0;
  g_nPreviewMs = nNow;
  l.pShown->Advance(dt < 100.0 ? dt : 100.0);
  PreviewStateFill();
  // the buttons left out, as the tab has them
  g_previewHidden.assign(HUD_SLOTS, false);
  for (int k = 0; k < HUD_SLOTS; ++k)
    g_previewHidden[k] = Value(id + ".hide." + HudSlotName(k)) == "1";
  // the map, past a left column or raised, as the game places it (port_view.cpp)
  PreviewMapRead();
  const double fRows = 480.0 / 1080.0;
  const bool bSides = l.sideL > 0 || l.sideR > 0;
  PreviewMapPicture(static_cast<int>(lround(480.0 * fAspect)), static_cast<int>(lround(l.sideL * fRows)),
                    bSides ? 0 : static_cast<int>(lround(Raised() * fRows)));
  Decl box;
  box.d.layout.sizing.width = Fixed(w);
  box.d.layout.sizing.height = Fixed(h);
  box.d.custom.customData = Custom(DrawPreview, kScButton, 0.0f, 1);
  Open(box);
  Close();
  Note(bReplay ? PortText("Live, as a replay looks on your screen.") : PortText("Live, as it looks on your screen."),
       kScInkMenu);
}

// ---------------------------------------------------------------------------
// The choices.

// The buttons a player may leave out of a design; the menu, diplomacy and messaging always show.
const struct {
  int nSlot;
  const char *pszLabel;
} kHideable[] = {{HUD_SLOT_IDLE, PT_("Idle workers")},
                 {HUD_SLOT_ARMY, PT_("Your army")},
                 {HUD_SLOT_GROUPS, PT_("Control groups")},
                 {HUD_SLOT_APM, PT_("Actions per minute")},
                 {HUD_SLOT_TERRAIN, PT_("Minimap terrain")},
                 {HUD_SLOT_TV, PT_("Replay TV")},
                 {HUD_SLOT_FOLLOW, PT_("Follow a player")}};

bool HasSlot(const HudDesign &d, int nSlot) {
  for (const HudPanelDef &p : d.panels)
    for (const HudLayerDef &l : p.layers)
      if ((l.kind == HUD_SLOT && l.nSlot == nSlot) || (l.nAction >= 0 && HudActionSlot(l.nAction) == nSlot))
        return true;
  return false;
}

// The boxes a design's choices stand in.
enum { BOX_WHERE, BOX_LOOK, BOX_SHOWN, BOX_REPLAYS, BOX_OWN };

// The words Hyperion gives the choices its own designs' files offer: the box each is in, its label,
// what it does and its values. A player's design keeps its file's words, in a box of its own.
struct OptionWords {
  const char *pszId;
  int nBox;
  const char *pszLabel, *pszLine;
  const char *aapszValues[3][2];
};
const OptionWords kOptions[] = {
    {"width", BOX_WHERE, PT_("On a very wide screen"),
     PT_("Keep to the middle leaves the minimap and buttons nearer your eyes."),
     {{"full", PT_("Reach the edges")}, {"band", PT_("Keep to the middle")}}},
    {"resources", BOX_WHERE, PT_("Minerals, gas and supply"), PT_("Always along the top."),
     {{"centre", PT_("Near the middle")}, {"edge", PT_("In the corner")}}},
    {"resourcesBacking", BOX_LOOK, PT_("Panel behind the resources"),
     PT_("Off, the figures stand on the map as in classic."), {{"on", NULL}, {"off", NULL}}},
    {"replayTime", BOX_REPLAYS, PT_("Replay position shown as"), PT_("Beside the replay\xE2\x80\x99s length."),
     {{"time", PT_("Time")}, {"share", PT_("Per cent")}}},
    {"statsDrawn", BOX_REPLAYS, PT_("Player figures"), PT_("With a chart adds a supply chart and the teams."),
     {{"game", PT_("Plain")}, {"layout", PT_("With a chart")}}},
    {"statsBacking", BOX_REPLAYS, PT_("Shade behind the figures"), PT_("Darker reads better over a busy map."),
     {{"none", PT_("None")}, {"faint", PT_("Light")}, {"plate", PT_("Dark")}}}};

const OptionWords *WordsOf(const std::string &design, const std::string &option) {
  if (design.compare(0, 5, "user:") != 0)
    for (const OptionWords &o : kOptions)
      if (option == o.pszId)
        return &o;
  return NULL;
}

// An option the design's file offers, kept under key.
void OptionRow(const HudOption &o, const OptionWords *pWords, const std::string &key, int nRow) {
  const std::string v = Value(key, o.def.c_str());
  // an on or off is a check box
  if (pWords != NULL && pWords->aapszValues[0][1] == NULL) {
    if (CheckRow(pWords->pszId, PortText(pWords->pszLabel), PortText(pWords->pszLine), v != "off"))
      Pick(key, v != "off" ? "off" : "on");
    return;
  }
  std::vector<std::string> words;
  int nAt = 0;
  for (size_t k = 0; k < o.values.size(); ++k) {
    std::string word = o.values[k].label.empty() ? o.values[k].id : o.values[k].label;
    for (int j = 0; pWords != NULL && j < 3; ++j)
      if (pWords->aapszValues[j][0] != NULL && o.values[k].id == pWords->aapszValues[j][0])
        word = PortText(pWords->aapszValues[j][1]);
    words.push_back(word);
    if (o.values[k].id == v)
      nAt = static_cast<int>(k);
  }
  RowOpen("hudoption", nRow, pWords != NULL ? PortText(pWords->pszLabel) : (o.label.empty() ? o.id : o.label).c_str(),
          pWords != NULL ? PortText(pWords->pszLine) : NULL);
  const int n = SettingsRadios("hudradio", nRow, words, nAt, true, false, false);
  if (n >= 0)
    Pick(key, o.values[n].id);
  // a screen no wider than 16:9 has no edges past the middle
  if (pWords != NULL && o.id == "width" && Aspect() < 16.0f / 9.0f + 0.02f)
    SettingsWhy(PortText("Both are the same on your screen."));
  Close();
}

// The design's options that stand in one box: the game layout's, then the replay layout's own. One
// both have (the width) follows the game layout's pick.
void OptionRows(const std::string &id, const Loaded &l, int nBox) {
  int nRow = 4;
  for (const HudOption &o : l.pDesign->options) {
    const OptionWords *pWords = WordsOf(id, o.id);
    if ((pWords != NULL ? pWords->nBox : BOX_OWN) == nBox)
      OptionRow(o, pWords, id + ".option." + o.id, nRow);
    ++nRow;
  }
  if (!l.pReplay)
    return;
  for (const HudOption &o : l.pReplay->options) {
    bool bShared = false;
    for (const HudOption &g : l.pDesign->options)
      bShared = bShared || g.id == o.id;
    const OptionWords *pWords = WordsOf(id, o.id);
    if (!bShared && (pWords != NULL ? pWords->nBox : BOX_REPLAYS) == nBox)
      OptionRow(o, pWords, id + ".replay.option." + o.id, nRow);
    ++nRow;
  }
}

// Whether a box of options has any.
bool HasOptions(const std::string &id, const Loaded &l, int nBox) {
  for (const HudOption &o : l.pDesign->options) {
    const OptionWords *pWords = WordsOf(id, o.id);
    if ((pWords != NULL ? pWords->nBox : BOX_OWN) == nBox)
      return true;
  }
  return nBox == BOX_REPLAYS && l.pReplay && !l.pReplay->options.empty();
}

// Mech's place on the screen, a picture each.
void PlaceRow(int nPlace) {
  PlacesRead();
  RowOpen("hudplacerow", 0, PortText("Position"), PortText("Where the panels sit."));
  const char *const kNames[] = {PortText("Bottom"), PortText("Left side"), PortText("Right side")};
  const float fGap = UiPx(Fs(10)), w = (SettingsRowWidth() - 2 * fGap) / 3, fPad = UiPx(Fs(6));
  Decl row;
  row.d.layout.childGap = static_cast<uint16_t>(lroundf(fGap));
  Open(row);
  for (int k = 0; k < 3; ++k) {
    Decl b;
    b.d.id = Id("hudplace", k);
    const bool bOn = k == nPlace, bHot = Over(b.d.id);
    if (Clicked(b.d.id))
      Pick("layout", kPlaces[k]);
    b.d.layout.layoutDirection = CLAY_TOP_TO_BOTTOM;
    b.d.layout.sizing.width = Fixed(floorf(w));
    b.d.layout.childAlignment.x = CLAY_ALIGN_X_CENTER;
    b.d.layout.padding = Pad(Fs(6), Fs(6), Fs(6), Fs(8));
    b.d.layout.childGap = Gap(Fs(6));
    b.d.custom.customData = Custom(DrawScRaised, bOn ? kScTabOn : bHot ? kScTabHi : kScTab);
    Open(b);
    Decl plan;
    plan.d.layout.sizing.width = Fixed(floorf(w) - 2 * fPad);
    plan.d.layout.sizing.height = Fixed((floorf(w) - 2 * fPad) / Aspect());
    plan.d.custom.customData = Custom(DrawPlace, kScButton, bOn ? 1.0f : 0.0f, k);
    Open(plan);
    Close();
    Text(kNames[k], UI_FACE_BOLD, Fs(SettingsSize(16, 20)), 0.0f, bOn || bHot ? kScInkHi : kScInkButton);
    Close();
  }
  Close();
  Close();
}

// The buttons the design has, in two columns, one ticked while it shows.
void ButtonsRow(const std::string &id, const Loaded &l) {
  std::vector<int> has;
  for (size_t k = 0; k < sizeof kHideable / sizeof kHideable[0]; ++k)
    if (HasSlot(*l.pDesign, kHideable[k].nSlot) || (l.pReplay && HasSlot(*l.pReplay, kHideable[k].nSlot)))
      has.push_back(static_cast<int>(k));
  if (has.empty())
    return;
  RowOpen("hudbuttons", 0, PortText("Buttons"), PortText("Untick the ones you do not use."));
  Decl cols;
  cols.d.layout.sizing.width = Grow();
  cols.d.layout.childGap = Gap(Fs(20));
  Open(cols);
  const size_t nHalf = (has.size() + 1) / 2;
  for (int c = 0; c < 2; ++c) {
    Decl col;
    col.d.layout.layoutDirection = CLAY_TOP_TO_BOTTOM;
    col.d.layout.sizing.width = Grow();
    col.d.layout.childGap = Gap(Fs(9));
    Open(col);
    for (size_t j = c == 0 ? 0 : nHalf; j < (c == 0 ? nHalf : has.size()); ++j) {
      const int k = has[j];
      const std::string key = id + ".hide." + HudSlotName(kHideable[k].nSlot);
      const bool bOn = Value(key) != "1";
      if (SettingsCheck("hudshow", k, PortText(kHideable[k].pszLabel), bOn, true, false))
        Pick(key, bOn ? "1" : "");
    }
    Close();
  }
  Close();
  Close();
}

void WhereBox(const std::string &id, const Loaded &l) {
  SettingsBoxOpen("hudbox", BOX_WHERE, PortText("Where it sits"));
  if (id == "mech") {
    const std::string layout = Value("layout", "span");
    int nPlace = 0;
    for (int k = 0; k < 3; ++k)
      nPlace = layout == kPlaces[k] ? k : nPlace;
    PlaceRow(nPlace);
    RowOpen("hudsizerow", 0, PortText("Size"),
            PortText("Compact has a smaller minimap, portrait and buttons, and two rows of units."), nPlace == 0);
    const int n = SettingsRadios("hudradio", 0, {PortText("Full"), PortText("Compact")},
                                 nPlace == 0 && Value("size", "full") == "min" ? 1 : 0, nPlace == 0, nPlace != 0, false);
    if (n >= 0)
      Pick("size", n == 1 ? "min" : "full");
    if (nPlace != 0)
      SettingsWhy(PortText("The side panels come in one size."));
    Close();
  }
  OptionRows(id, l, BOX_WHERE);
  RaiseRow(!(l.sideL > 0 || l.sideR > 0));
  Close();
}

void LookBox(const std::string &id, const Loaded &l) {
  SettingsBoxOpen("hudbox", BOX_LOOK, PortText("What it looks like"));
  if (id == "mech") {
    static const char *const kMaterials[] = {"gunmetal", "graphite", "blackout"};
    const std::string material = Value("material", "gunmetal");
    int nAt = 0;
    for (int k = 0; k < 3; ++k)
      nAt = material == kMaterials[k] ? k : nAt;
    RowOpen("hudlookrow", 0, PortText("Look"), PortText("What the panels are made of."));
    const int n = SettingsRadios("hudradio", 1, {PortText("Gunmetal"), PortText("Graphite"), PortText("Black")}, nAt, true,
                                 false, false);
    if (n >= 0)
      Pick("material", kMaterials[n]);
    Close();
  }
  Swatches("hudlight", PortText("Colour of the lights"), PortText("The lines and lamps on the panels."), id + ".light",
           kLights);
  Swatches("hudboxes", PortText("Colour around selected units"), PortText("Tooltips take it too."), id + ".selection",
           kBoxes);
  OptionRows(id, l, BOX_LOOK);
  Close();
}

// The chosen design's boxes beside the picture.
void Boxes(const std::string &id, const std::vector<int> &shown, void (*pfnRow)(int)) {
  const Loaded *pl = id == "classic" ? NULL : &Load(id);
  if (pl != NULL && !pl->bOk) {
    SettingsBoxOpen("hudbox", BOX_OWN, PortText("This design does not load:"));
    for (size_t k = 0; k < pl->errors.size() && k < 4; ++k)
      Note(pl->errors[k], kScInkMsg);
    Close();
    return;
  }
  if (pl != NULL)
    WhereBox(id, *pl);
  if (pl != NULL && HasOptions(id, *pl, BOX_OWN)) {
    SettingsBoxOpen("hudbox", BOX_OWN, PortText("Its own choices"));
    OptionRows(id, *pl, BOX_OWN);
    Close();
  }
  SettingsBoxOpen("hudbox", BOX_SHOWN, PortText("What it shows"));
  for (int i : shown)
    pfnRow(i);
  if (pl != NULL) {
    ButtonsRow(id, *pl);
    // the style's tooltips, set in its fonts and lit in the colour above; off, the original's
    const bool bTips = Value("tooltips", "on") != "off";
    if (CheckRow("hudtips", PortText("Tooltips in this HUD\xE2\x80\x99s style"), PortText("Off, they look as in classic."), bTips))
      Pick("tooltips", bTips ? "off" : "on");
    const bool bSound = Value("sound", "off") == "on";  // off unless turned on
    if (CheckRow("hudsound", PortText("This HUD\xE2\x80\x99s sounds"), PortText("Its own clicks, hums and alarms."), bSound))
      Pick("sound", bSound ? "off" : "on");
  }
  Close();
  if (pl != NULL && HasOptions(id, *pl, BOX_REPLAYS)) {
    SettingsBoxOpen("hudbox", BOX_REPLAYS, PortText("In replays"));
    OptionRows(id, *pl, BOX_REPLAYS);
    Close();
  }
  // the pointer on the replays' choices turns the picture to a replay, on any other back
  if (Over(Id("hudbox", BOX_REPLAYS)))
    g_bPreviewReplay = true;
  else if (Over(Id("hudbox", BOX_WHERE)) || Over(Id("hudbox", BOX_LOOK)) || Over(Id("hudbox", BOX_SHOWN)))
    g_bPreviewReplay = false;
}

// The designs side by side, a card each; the wheel goes through them past what one row shows.
void Cards(float fWidth) {
  const bool bGpu = PortPresentGpu();
  const int nDesigns = static_cast<int>(g_designs.size());
  const int nShown = SDL_clamp(nDesigns, 2, 3);
  const float fGap = UiPx(Fs(14)), w = floorf((fWidth - (nShown - 1) * fGap) / nShown);
  Decl row;
  row.d.id = Id("hudlist");
  row.d.layout.childGap = static_cast<uint16_t>(lroundf(fGap));
  g_nFirst = SDL_max(0, SDL_min(g_nFirst + WheelRows(row.d.id, 1), nDesigns - nShown));
  Open(row);
  const std::string chosen = Value("design", "classic");
  const float fPlanH = Sc(84), fPlanW = fPlanH * SDL_min(Aspect(), 2.4f);
  for (int k = g_nFirst; k < nDesigns && k < g_nFirst + nShown; ++k) {
    const PortHudDesignInfo &d = g_designs[k];
    const bool bLive = bGpu || d.id == "classic";
    if (d.id != "classic")
      Load(d.id);  // its plan
    Decl card;
    card.d.id = Id("hudcard", k);
    const bool bOn = d.id == chosen, bHot = bLive && Over(card.d.id);
    if (bLive && Clicked(card.d.id) && !bOn) {
      Pick("design", d.id == "classic" ? "" : d.id);
      g_bPreviewReplay = false;
      g_fPaneScroll = g_fLookScroll = 0.0f;
    }
    card.d.layout.sizing.width = Fixed(w);
    card.d.layout.sizing.height = Fixed(Sc(104));
    card.d.layout.padding = Pad(Fs(10), Fs(12), Fs(10), Fs(10));
    card.d.layout.childGap = Gap(Fs(14));
    card.d.layout.childAlignment.y = CLAY_ALIGN_Y_CENTER;
    card.d.custom.customData = Custom(DrawScRaised, bOn ? kScTabOn : bHot ? kScTabHi : kScTab);
    Open(card);
    Decl plan;
    plan.d.layout.sizing.height = Fixed(fPlanH);
    plan.d.layout.sizing.width = Fixed(fPlanW);
    plan.d.custom.customData = Custom(DrawPlan, kScButton, bOn ? 1.0f : 0.0f, k);
    Open(plan);
    Close();
    Decl words;
    words.d.layout.layoutDirection = CLAY_TOP_TO_BOTTOM;
    words.d.layout.sizing.width = Grow();
    words.d.layout.childGap = Gap(Fs(5));
    Open(words);
    const float fWords = w - fPlanW - UiPx(Fs(36));
    const float fName = Fs(SettingsSize(18, 23));
    Text(Keep(Elide(d.name, UI_FACE_WIDE, fName, fWords)), UI_FACE_WIDE, fName, 0.0f,
         !bLive ? kScInkOff : bOn || bHot ? kScInkHi : kScInkButton);
    Text(Keep(!d.bBuiltIn && d.note.empty() ? std::string(PortText("Yours")) : d.note), UI_FACE_TEXT, Fs(SettingsSize(15, 18)), 0.0f,
         bLive ? kScInkMenu : kScInkOff, -1, 1.2f);
    Close();
    Close();
  }
  Close();
  if (nDesigns > nShown)
    // {0} and {1} the designs shown, {2} how many there are
    Note(PortTextF("{0}\xE2\x80\x93{1} of {2}. The wheel shows the rest.",
                   {std::to_string(g_nFirst + 1), std::to_string(SDL_min(nDesigns, g_nFirst + nShown)),
                    std::to_string(nDesigns)}),
         kScInkMenu);
  if (!bGpu)
    Note(PortText("Hyperion\xE2\x80\x99s own HUDs need the graphics card\xE2\x80\x99s renderer."), kGold);
}

}  // namespace

std::string HudTabValue(const char *pszKey, const char *pszDefault) { return Value(pszKey, pszDefault); }

void HudTabMap(PortHudPreview *p, float fAspect)
{
  PreviewMapRead();
  PreviewMapPicture(static_cast<int>(lround(480.0 * fAspect)), 0, 0);
  if (g_previewMap.rgba.empty())
    return;
  p->pMap = g_previewMap.rgba.data();
  p->nMapW = g_previewMap.w;
  p->nMapH = g_previewMap.h;
  p->nMapKey = g_previewMap.key;
}

void HudTabOpen(void) {
  g_edits.clear();
  g_bRaiseDrag = false;
  g_loaded.clear();
  g_nPreviewMs = 0;
  g_bPlaces = false;
  g_bPreviewReplay = false;
  g_designs.clear();
  for (const PortHudDesignInfo &d : PortHudDesigns())
    if (!d.bHeld)
      g_designs.push_back(d);
  // a design held back from players, chosen before it was, is Classic again
  if (PortHudDesignHeld(Saved("design")))
    Pick("design", "");
  g_nFirst = 0;
  g_fPaneScroll = g_fPaneMax = g_fLookScroll = g_fLookMax = 0.0f;
}

void HudTabAccept(void) {
  bool bAny = false;
  for (const auto &e : g_edits)
    if (e.second != Saved(e.first)) {
      PortSettingSetString("hud", e.first.c_str(), e.second.c_str());
      bAny = true;
    }
  g_edits.clear();
  if (bAny)
    PortHudReload();
}

void HudTabRestore(void) {
  // Classic, and every pick of the designs back to their own
  Pick("design", "");
  Pick("layout", "");
  Pick("size", "");
  Pick("material", "");
  Pick("sound", "");
  Pick("tooltips", "");
  Pick("mapRaise", "");
  for (const PortHudDesignInfo &d : g_designs) {
    Pick(d.id + ".light", "");
    Pick(d.id + ".selection", "");
    auto it = g_loaded.find(d.id);
    if (it != g_loaded.end() && it->second.pDesign)
      for (const HudOption &o : it->second.pDesign->options)
        Pick(d.id + ".option." + o.id, "");
    if (it != g_loaded.end() && it->second.pReplay)
      for (const HudOption &o : it->second.pReplay->options)
        Pick(d.id + ".replay.option." + o.id, "");
    for (const auto &h : kHideable)
      Pick(d.id + ".hide." + HudSlotName(h.nSlot), "");
  }
}

int HudTabChanges(void) {
  int n = 0;
  for (const auto &e : g_edits)
    n += e.second != Saved(e.first) ? 1 : 0;
  return n;
}

void HudTab(const std::vector<int> &look, const std::vector<int> &shown, void (*pfnRow)(int), float fWidth,
            float fHeight) {
  const std::string id = Value("design", "classic");
  Decl body;
  body.d.layout.layoutDirection = CLAY_TOP_TO_BOTTOM;
  body.d.layout.sizing.width = Fixed(fWidth);
  body.d.layout.sizing.height = Fixed(fHeight);
  body.d.layout.childGap = Gap(Fs(16));
  Open(body);
  Cards(fWidth);
  if (SettingsBig()) {
    Decl touch;
    touch.d.layout.sizing.width = Grow();
    touch.d.layout.childAlignment.y = CLAY_ALIGN_Y_CENTER;
    touch.d.layout.childGap = Gap(Fs(16));
    Open(touch);
    const char *const pszGo = PortText("Touch HUD layout");
    Decl b;
    b.d.id = Id("hudtouch");
    b.d.layout.sizing.width = Fixed(SettingsTextWidth(pszGo, UI_FACE_BOLD, 21) + UiPx(Fs(56)));
    b.d.layout.sizing.height = Fixed(Sc(54));
    if (ScMini(b, pszGo, 0)) {
      ControlsTouchShow();
      SettingsTabGo("controls");
    }
    Note(PortText("These designs are for a controller, or a keyboard and mouse. By touch the HUD is your own layout, in the metal "
                  "and light chosen here."),
         kScInkMenu);
    Close();
  }

  const float fGap = Sc(22), fCol = floorf((fWidth - fGap) / 2);
  SettingsRowWidthSet(fCol);
  Decl cols;
  cols.d.layout.sizing.width = Grow();
  cols.d.layout.sizing.height = Grow();
  cols.d.layout.childGap = static_cast<uint16_t>(lroundf(fGap));
  Open(cols);
  // the picture, and what the design looks like under it
  Decl left;
  left.d.layout.layoutDirection = CLAY_TOP_TO_BOTTOM;
  left.d.layout.sizing.width = Fixed(fCol);
  left.d.layout.sizing.height = Grow();
  left.d.layout.childGap = Gap(Fs(10));
  Open(left);
  Preview(fCol, Sc(320));
  ScrollOpen("hudlook", "hudlookrows", fCol, g_fLookScroll, g_fLookMax);
  if (id == "classic") {
    SettingsBoxOpen("hudbox", BOX_LOOK, PortText("What it looks like"));
    for (int i : look)
      pfnRow(i);
    Close();
  } else if (Load(id).bOk) {
    LookBox(id, Load(id));
  }
  ScrollClose();
  ScrollBar("hudlook", "hudlookrows", g_fLookScroll, g_fLookMax);
  Close();
  // the rest at the right
  ScrollOpen("hudpane", "hudpanerows", fCol, g_fPaneScroll, g_fPaneMax);
  Boxes(id, shown, pfnRow);
  ScrollClose();
  Close();
  ScrollBar("hudpane", "hudpanerows", g_fPaneScroll, g_fPaneMax);
  Close();
}

}  // namespace Front
