// port_touchset.cpp -- the touch controls' four ways to play and their settings (port_touchset.h),
// in touch.json in the player's profile.
#include <windows.h>
#include <math.h>
#include <stdio.h>
#include <algorithm>
#include "port_touchset.h"
#include "port_pad.h"
#include "../front/port_frontscreens.h"  // ProfileFolder
#include "../front/port_text.h"
#include "../platform/port_json.h"
#include "../platform/port_util.h"

namespace {

const char *const kWayIds[TOUCH_WAYS] = {"map", "box", "wheel", "tools"};

struct Row {
  const char *pszId;
  const char *pszName;
  int anDoes[TOUCH_WAYS];  // by way
};
const Row kRows[TOUCH_ROWS] = {
    {"tap", PT_("Tap"), {TOUCH_ACT_AUTO, TOUCH_ACT_AUTO, TOUCH_ACT_AUTO, TOUCH_ACT_AUTO}},
    {"twice", PT_("Tap twice on your unit"), {PAD_ACT_TYPE, PAD_ACT_TYPE, PAD_ACT_TYPE, PAD_ACT_TYPE}},
    {"hold", PT_("Press and hold"), {PAD_ACT_BOX, TOUCH_ACT_PAN, PAD_ACT_WHEEL, TOUCH_ACT_PAN}},
    {"drag", PT_("Drag"), {TOUCH_ACT_PAN, PAD_ACT_BOX, TOUCH_ACT_PAN, TOUCH_ACT_PAN}},
    {"two", PT_("Drag with two fingers"), {TOUCH_ACT_PANZOOM, TOUCH_ACT_PANZOOM, TOUCH_ACT_PANZOOM, TOUCH_ACT_PANZOOM}},
    {"chooseTap", PT_("Choose: tap"), {PAD_ACT_CHOOSE, PAD_ACT_CHOOSE, PAD_ACT_CHOOSE, PAD_ACT_CHOOSE}},
    {"chooseTwice", PT_("Choose: tap twice on your unit"), {PAD_ACT_TYPE, PAD_ACT_TYPE, PAD_ACT_TYPE, PAD_ACT_TYPE}},
    {"chooseDrag", PT_("Choose: drag"), {PAD_ACT_BOX, PAD_ACT_BOX, PAD_ACT_BOX, PAD_ACT_BOX}},
    {"moveTap", PT_("Move: tap"), {PAD_ACT_ORDER, PAD_ACT_ORDER, PAD_ACT_ORDER, PAD_ACT_ORDER}},
    {"moveDrag", PT_("Move: drag"), {PAD_ACT_ORDER, PAD_ACT_ORDER, PAD_ACT_ORDER, PAD_ACT_ORDER}},
    {"attackTap", PT_("Attack: tap"), {PAD_ACT_ATTACK, PAD_ACT_ATTACK, PAD_ACT_ATTACK, PAD_ACT_ATTACK}},
    {"attackDrag", PT_("Attack: drag"), {PAD_ACT_ATTACKBOX, PAD_ACT_ATTACKBOX, PAD_ACT_ATTACKBOX, PAD_ACT_ATTACKBOX}},
    {"lookDrag", PT_("Look: drag"), {TOUCH_ACT_PAN, TOUCH_ACT_PAN, TOUCH_ACT_PAN, TOUCH_ACT_PAN}},
};

struct Own {
  int nAct;
  const char *pszId, *pszName, *pszAbout;
};
// The actions only a finger has, and those whose words are a controller's.
const Own kOwn[] = {
    {TOUCH_ACT_AUTO, "auto", PT_("Choose or order"), PT_("On your unit, selects it. Anywhere else, or on a bunker or transport with room, sends the units you have selected.")},
    {TOUCH_ACT_PAN, "pan", PT_("Move the map"), PT_("Pulls the map along.")},
    {TOUCH_ACT_PANZOOM, "panzoom", PT_("Move and zoom"), PT_("Two fingers: pull to move, spread to come closer.")},
    {PAD_ACT_BOX, "box", PT_("Draw a box"), PT_("Selects every unit of yours in the box.")},
    {PAD_ACT_SWEEP, "sweep", PT_("Paint over units"), PT_("Selects every unit your finger passes over.")},
    {PAD_ACT_ATTACKBOX, "attackbox", PT_("Attack Box"), PT_("Draw a red box: the units you have selected attack every enemy in it.")},
    {PAD_ACT_WHEEL, "wheel", PT_("Order wheel"), PT_("Opens the orders round your finger. Slide to one and let go: it is given there.")},
    {PAD_ACT_CHOOSE, "choose", PT_("Select"), PT_("Selects the unit or building there.")}};

const Own *OwnOf(int nAct)
{
  for (const Own &o : kOwn)
    if (o.nAct == nAct)
      return &o;
  return NULL;
}

std::string IdOf(int nAct)
{
  const Own *o = OwnOf(nAct);
  return o != NULL ? std::string(o->pszId) : PortPadActId(nAct);
}

int ActBy(const std::string &s)
{
  for (const Own &o : kOwn)
    if (s == o.pszId)
      return o.nAct;
  return PortPadActBy(s);
}

std::string FilePath(void)
{
  const std::string folder = FrontKit::ProfileFolder();
  return folder.empty() ? std::string() : folder + "\\touch.json";
}

PortTouchSet g_now;
bool g_bLoaded;
// by shape, a wide screen's and a square one's
PortTouchLayout g_aLayouts[2];
bool g_abLayout[2];
PortTouchScreen g_aScreens[2];
PortTouchLayout g_worn;    // what a game wears, made for g_wornFor
PortTouchScreen g_wornFor;
unsigned g_nChanges = 1, g_nWorn;
const char *const kShapes[2] = {"wide", "square"};

std::vector<PortTouchSetup> g_setups;

// A setup's text made anew from what was read of it: the controls, and each layout there is.
bool SetupText(const PortJson &j, std::string *pOut)
{
  PortTouchSet s;
  if (j.kind != PortJson::OBJECT || !PortTouchRead(j["controls"], &s))
    return false;
  std::string t = "{\"controls\": " + PortTouchJson(s);
  for (const char *pszShape : kShapes) {
    PortTouchLayout l;
    if (PortTouchLayoutRead(j[pszShape], &l))
      t += std::string(", \"") + pszShape + "\": " + PortTouchLayoutJson(l);
  }
  *pOut = t + "}";
  return true;
}

std::string NameOf(const std::string &s)
{
  std::string v;
  for (char c : s)
    if (static_cast<unsigned char>(c) >= 32 && v.size() < 24)
      v += c;
  return v;
}

void Write(void)
{
  ++g_nChanges;
  const std::string path = FilePath();
  FILE *f = NULL;
  if (path.empty() || fopen_s(&f, path.c_str(), "wb") != 0 || f == NULL)
    return;
  std::string t = "{\r\n  \"controls\": " + PortTouchJson(g_now);
  for (int i = 0; i < 2; ++i) {
    if (g_abLayout[i])
      t += std::string(",\r\n  \"") + kShapes[i] + "\": " + PortTouchLayoutJson(g_aLayouts[i]);
    const PortTouchScreen &s = g_aScreens[i];
    char sz[160];
    snprintf(sz, sizeof sz, ",\r\n  \"%sScreen\": [%.0f, %.0f, %.3f, %.0f, %.0f]", kShapes[i], s.w, s.h, s.m, s.l, s.r);
    if (s.w > 0)
      t += sz;
  }
  for (size_t i = 0; i < g_setups.size(); ++i)
    t += (i == 0 ? ",\r\n  \"setups\": [" : ",") + std::string("\r\n    {\"name\": ") + PortJsonQuote(g_setups[i].name) + ", \"setup\": " + g_setups[i].text +
         "}" + (i + 1 == g_setups.size() ? "\r\n  ]" : "");
  t += "\r\n}\r\n";
  fwrite(t.data(), 1, t.size(), f);
  fclose(f);
}

}  // namespace

const PortTouchFeel kPortTouchFeels[TOUCH_FEELS] = {
    {"hold", 0.12f, 0.70f, 0.02f, 0.30f}, {"twice", 0.18f, 0.60f, 0.02f, 0.34f}, {"map", 0.4f, 2.5f, 0.1f, 1.0f},
    {"reach", 0.5f, 6.0f, 0.5f, 3.0f},    {"slip", 0.8f, 5.0f, 0.2f, 2.0f},      {"above", 0.0f, 16.0f, 1.0f, 0.0f}};

PortTouchSet::PortTouchSet()
{
  PortTouchWay(this, TOUCH_WAY_PAN);
  for (int i = 0; i < TOUCH_FEELS; ++i)
    afFeel[i] = kPortTouchFeels[i].fDefault;
}

bool PortTouchSet::operator==(const PortTouchSet &o) const
{
  for (int i = 0; i < TOUCH_FEELS; ++i)
    if (fabsf(afFeel[i] - o.afFeel[i]) > 0.001f)
      return false;
  return nWay == o.nWay && std::equal(anDoes, anDoes + TOUCH_ROWS, o.anDoes) && bAsk == o.bAsk && bBuzz == o.bBuzz;
}

void PortTouchWay(PortTouchSet *p, int nWay)
{
  p->nWay = nWay;
  for (int i = 0; i < TOUCH_ROWS; ++i)
    p->anDoes[i] = kRows[i].anDoes[nWay];
}

bool PortTouchIsWay(const PortTouchSet &s)
{
  for (int n : PortTouchRows(s.nWay))
    if (s.anDoes[n] != kRows[n].anDoes[s.nWay])
      return false;
  return true;
}

std::vector<int> PortTouchRows(int nWay)
{
  if (nWay == TOUCH_WAY_TOOLS)
    return {TOUCH_CHOOSE_TAP, TOUCH_CHOOSE_TWICE, TOUCH_CHOOSE_DRAG, TOUCH_MOVE_TAP, TOUCH_MOVE_DRAG,
            TOUCH_ATTACK_TAP, TOUCH_ATTACK_DRAG, TOUCH_LOOK_DRAG, TOUCH_HOLD, TOUCH_TWO};
  return {TOUCH_TAP, TOUCH_TWICE, TOUCH_HOLD, TOUCH_DRAG, TOUCH_TWO};
}

std::vector<int> PortTouchChoices(int nRow)
{
  switch (nRow) {
    case TOUCH_TWO: return {TOUCH_ACT_PANZOOM, TOUCH_ACT_PAN};
    case TOUCH_DRAG:
    case TOUCH_CHOOSE_DRAG:
    case TOUCH_ATTACK_DRAG:
    case TOUCH_LOOK_DRAG: return {TOUCH_ACT_PAN, PAD_ACT_BOX, PAD_ACT_SWEEP, PAD_ACT_ATTACKBOX};
    case TOUCH_HOLD:
      return {PAD_ACT_NONE,  PAD_ACT_BOX,   TOUCH_ACT_PAN,   PAD_ACT_WHEEL,   PAD_ACT_SWEEP,  PAD_ACT_ATTACKBOX, PAD_ACT_ATTACK,
              PAD_ACT_MOVE,  PAD_ACT_ORDER, PAD_ACT_PATROL,  PAD_ACT_ADDONE,  PAD_ACT_TYPE,   PAD_ACT_ARMY,      PAD_ACT_SCREEN,
              PAD_ACT_IDLE,  PAD_ACT_KIND,  PAD_ACT_CLEAR,   PAD_ACT_STOP,    PAD_ACT_STAND,  PAD_ACT_ABILITY,   PAD_ACT_LOOK,
              PAD_ACT_BASE,  PAD_ACT_ALERT, PAD_ACT_CLOSER,  PAD_ACT_FURTHER, PAD_ACT_TERRAIN};
    default: return {TOUCH_ACT_AUTO, PAD_ACT_CHOOSE, PAD_ACT_ADDONE, PAD_ACT_TYPE, PAD_ACT_ORDER, PAD_ACT_MOVE, PAD_ACT_ATTACK};
  }
}

std::string PortTouchRowName(int nRow) { return PortText(kRows[nRow].pszName); }

std::string PortTouchActName(int nAct)
{
  const Own *o = OwnOf(nAct);
  return o != NULL ? std::string(PortText(o->pszName)) : PortPadActName(nAct);
}

std::string PortTouchActAbout(int nAct)
{
  const Own *o = OwnOf(nAct);
  return o != NULL ? std::string(PortText(o->pszAbout)) : PortPadActAbout(nAct);
}

std::string PortTouchActId(int nAct)
{
  return nAct >= TOUCH_ACT_TOOL ? "tool" + std::to_string(nAct - TOUCH_ACT_TOOL + 1) : IdOf(nAct);
}

int PortTouchActBy(const std::string &id)
{
  for (int i = 0; i < TOUCH_TOOLS; ++i)
    if (id == "tool" + std::to_string(i + 1))
      return TOUCH_ACT_TOOL + i;
  return ActBy(id);
}

std::string PortTouchJson(const PortTouchSet &s)
{
  std::string t = std::string("{\"way\": \"") + kWayIds[s.nWay] + "\", \"feel\": {";
  for (int i = 0; i < TOUCH_FEELS; ++i) {
    char sz[64];
    snprintf(sz, sizeof sz, "%s\"%s\": %.2f", i > 0 ? ", " : "", kPortTouchFeels[i].pszId, s.afFeel[i]);
    t += sz;
  }
  t += std::string("}, \"ask\": ") + (s.bAsk ? "true" : "false") + ", \"buzz\": " + (s.bBuzz ? "true" : "false");
  // the touches the player has changed
  std::string does;
  for (int n : PortTouchRows(s.nWay))
    if (s.anDoes[n] != kRows[n].anDoes[s.nWay])
      does += std::string(does.empty() ? "" : ", ") + "\"" + kRows[n].pszId + "\": \"" + IdOf(s.anDoes[n]) + "\"";
  return t + (does.empty() ? "" : ", \"does\": {" + does + "}") + "}";
}

bool PortTouchRead(const PortJson &j, PortTouchSet *p)
{
  if (j.kind != PortJson::OBJECT)
    return false;
  *p = PortTouchSet();
  const std::string way = j["way"].Str();
  for (int i = 0; i < TOUCH_WAYS; ++i)
    if (way == kWayIds[i])
      PortTouchWay(p, i);
  for (int i = 0; i < TOUCH_FEELS; ++i) {
    const PortTouchFeel &r = kPortTouchFeels[i];
    if (j["feel"][r.pszId].kind == PortJson::NUMBER)
      p->afFeel[i] = (std::min)((std::max)(static_cast<float>(j["feel"][r.pszId].Num()), r.fLeast), r.fMost);
  }
  if (j["ask"].kind == PortJson::BOOL)
    p->bAsk = j["ask"].b;
  if (j["buzz"].kind == PortJson::BOOL)
    p->bBuzz = j["buzz"].b;
  for (int n : PortTouchRows(p->nWay)) {
    const std::string does = j["does"][kRows[n].pszId].Str();
    const std::vector<int> can = PortTouchChoices(n);
    const int nAct = does.empty() ? -1 : ActBy(does);
    if (std::find(can.begin(), can.end(), nAct) != can.end())
      p->anDoes[n] = nAct;
  }
  return true;
}

void PortTouchLoad(void)
{
  std::string text;
  PortJson j;
  g_now = PortTouchSet();
  const std::string path = FilePath();
  if (!path.empty() && PortReadFile(path, &text) && PortJsonParse(text.c_str(), &j))
    PortTouchRead(j["controls"], &g_now);
  for (int i = 0; i < 2; ++i) {
    g_abLayout[i] = PortTouchLayoutRead(j[kShapes[i]], &g_aLayouts[i]);
    const PortJson &s = j[(std::string(kShapes[i]) + "Screen").c_str()];
    if (s.size() == 5 && s.At(0).Num() > 0 && s.At(1).Num() > 0 && s.At(2).Num() > 0)
      g_aScreens[i] = PortTouchScreen{static_cast<float>(s.At(0).Num()), static_cast<float>(s.At(1).Num()), static_cast<float>(s.At(2).Num()),
                                      static_cast<float>(s.At(3).Num()), static_cast<float>(s.At(4).Num())};
  }
  g_setups.clear();
  for (const PortJson &e : j["setups"].items) {
    PortTouchSetup s;
    s.name = NameOf(e["name"].Str());
    if (!s.name.empty() && g_setups.size() < 40 && SetupText(e["setup"], &s.text))
      g_setups.push_back(s);
  }
  ++g_nChanges;
  g_bLoaded = true;
}

const std::vector<PortTouchSetup> &PortTouchSetups(void)
{
  PortTouchNow();
  return g_setups;
}

void PortTouchSetupsSave(const std::vector<PortTouchSetup> &v)
{
  PortTouchNow();
  g_setups = v;
  Write();
}

std::string PortTouchCode(const PortTouchSetup &s)
{
  std::string t;
  for (char c : "{\"name\":" + PortJsonQuote(s.name) + ",\"setup\":" + s.text + "}")
    if (c != '\r' && c != '\n')
      t += c;
  return "HYT1-" + PortBase64(t.data(), t.size());
}

bool PortTouchFromCode(const std::string &code, PortTouchSetup *p)
{
  std::string t;
  for (char c : code)
    if (static_cast<unsigned char>(c) > 32)
      t += c;
  if (t.size() > 100000 || t.compare(0, 5, "HYT1-") != 0)
    return false;
  const std::vector<unsigned char> v = PortBase64Bytes(t.substr(5));
  const std::string text(v.begin(), v.end());
  PortJson j;
  if (text.empty() || !PortJsonParse(text.c_str(), &j) || !SetupText(j["setup"], &p->text))
    return false;
  p->name = NameOf(j["name"].Str());
  if (p->name.empty())
    p->name = PortText("My setup");
  return true;
}

const PortTouchSet &PortTouchNow(void)
{
  if (!g_bLoaded)
    PortTouchLoad();
  return g_now;
}

void PortTouchSave(const PortTouchSet &s)
{
  PortTouchNow();
  g_now = s;
  Write();
}

const PortTouchLayout &PortTouchLayoutNow(const PortTouchScreen &s)
{
  PortTouchNow();
  if (g_nWorn != g_nChanges || s.w != g_wornFor.w || s.h != g_wornFor.h || s.m != g_wornFor.m || s.l != g_wornFor.l || s.r != g_wornFor.r) {
    const int i = s.Square() ? 1 : 0;
    g_worn = g_abLayout[i] && g_aLayouts[i].bOwn ? g_aLayouts[i]
                                                 : PortTouchReady(g_abLayout[i] ? g_aLayouts[i].nReady : TOUCH_READY_STANDARD, s,
                                                                  g_abLayout[i] ? g_aLayouts[i].nFrame : TOUCH_FRAME_THIN);
    PortTouchTools(&g_worn, s, g_now.nWay == TOUCH_WAY_TOOLS);
    g_wornFor = s;
    g_nWorn = g_nChanges;
  }
  return g_worn;
}

void PortTouchLayoutSave(bool bSquare, const PortTouchLayout &l)
{
  PortTouchNow();
  g_aLayouts[bSquare] = l;
  g_abLayout[bSquare] = true;
  Write();
}

PortTouchScreen PortTouchScreenOf(bool bSquare)
{
  PortTouchNow();
  return g_aScreens[bSquare];
}

void PortTouchScreenSeen(const PortTouchScreen &s)
{
  PortTouchNow();
  PortTouchScreen &o = g_aScreens[s.Square()];
  if (o.w == s.w && o.h == s.h && fabsf(o.m - s.m) < 0.01f && o.l == s.l && o.r == s.r)
    return;
  o = s;
  Write();
}

unsigned PortTouchChanges(void)
{
  PortTouchNow();
  return g_nChanges;
}
