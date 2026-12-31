// port_front_setups.cpp -- Settings' saved setups for play by touch: the HUD layout and the touch
// controls together under a name, copied and added as a code (gameplay/port_touchset.h). As on every
// tab, nothing applies until Accept.
#include <windows.h>
#include <string>
#include <vector>
#include <SDL3/SDL.h>
#include "port_frontkit.h"
#include "port_front_internal.h"
#include "port_frontdevice.h"
#include "port_frontlobby.h"  // DialogOpen, DialogTitle
#include "port_ui.h"
#include "../gameplay/port_touchset.h"

using namespace FrontKit;

namespace Front {

namespace {

enum { ASK_NONE, ASK_SAVE, ASK_RENAME, ASK_DELETE, ASK_CODE };
std::vector<PortTouchSetup> g_list, g_was;
int g_nAsk;
int g_nAskFor;
std::string g_name, g_wrong;
Uint64 g_nCopiedMs;

int Now(void)
{
  const std::string text = TouchTabText();
  for (size_t i = 0; i < g_list.size(); ++i)
    if (g_list[i].text == text)
      return static_cast<int>(i);
  return -1;
}

void Ask(int nWhat, int nFor, const std::string &name)
{
  g_nAsk = nWhat;
  g_nAskFor = nFor;
  g_name = name;
  g_wrong.clear();
}

bool Mini(const char *pszId, const char *psz)
{
  Decl b;
  b.d.id = Id(pszId);
  b.d.layout.sizing.width = Fixed(SettingsTextWidth(psz, UI_FACE_BOLD, 21) + UiPx(Fs(56)));
  b.d.layout.sizing.height = Fixed(Sc(54));
  return ScMini(b, psz, 0);
}

void Middle(const char *psz, UiColor c)
{
  Decl d;
  d.d.layout.sizing.width = Grow();
  d.d.layout.childAlignment.x = CLAY_ALIGN_X_CENTER;
  Open(d);
  Text(psz, UI_FACE_TEXT, Fs(19), 0.0f, c, -1, 1.25f, true);
  Close();
}

// The dialog open: a name to type, a deletion to be sure of, or a code to paste.
void AskDialog(void)
{
  DialogIsUp();
  const ZoomIn zoom(760);
  DialogOpen("setupask", 760, 250, 260, 100);
  const bool bName = g_nAsk == ASK_SAVE || g_nAsk == ASK_RENAME;
  const std::string was = g_nAskFor >= 0 && g_nAskFor < static_cast<int>(g_list.size()) ? g_list[g_nAskFor].name : std::string();
  // {0} the setup's name
  DialogTitle(Keep(Upper(g_nAsk == ASK_SAVE     ? PortText("Save as new")
                         : g_nAsk == ASK_RENAME ? PortText("Rename")
                         : g_nAsk == ASK_DELETE ? PortTextF("Delete {0}", {was}).c_str()
                                                : PortText("Add a code"))));
  if (bName) {
    Decl box;
    box.d.id = Id("setupname");
    box.d.layout.sizing.width = Grow();
    box.d.layout.sizing.height = Fixed(Sc(58));
    ScEdit(box, &g_name, 24, PortText("A name"));
  } else {
    Middle(g_nAsk == ASK_DELETE ? PortText("This setup goes away. Cancel in Settings still brings it back.")
                                : PortText("Someone else\xE2\x80\x99s setup, copied to this device. A code holds the HUD layout and controls only, nothing about you."),
           kScInkMsg);
  }
  if (!g_wrong.empty())
    Middle(Keep(g_wrong), kGold);
  Decl row;
  row.d.layout.sizing.width = Grow();
  row.d.layout.childAlignment.x = CLAY_ALIGN_X_CENTER;
  row.d.layout.childGap = Gap(Fs(12));
  Open(row);
  Decl yes, no;
  yes.d.id = Id("setupyes");
  no.d.id = Id("setupno");
  for (Decl *p : {&yes, &no}) {
    p->d.layout.sizing.width = Fixed(Sc(230));
    p->d.layout.sizing.height = Fixed(Sc(56));
  }
  const char *const pszYes = g_nAsk == ASK_RENAME ? PortText("Rename") : g_nAsk == ASK_DELETE ? PortText("Delete") : g_nAsk == ASK_CODE ? PortText("Paste") : PortText("Save");
  const bool bYes = ScButton(yes, pszYes, 0, true) || Key(VK_RETURN);
  const bool bNo = ScButton(PadOn(no, PAD_EAST), PortText("Cancel"), 0, false) || Key(VK_ESCAPE);
  Close();
  Close();
  if (bNo) {
    g_nAsk = ASK_NONE;
  } else if (bYes && bName) {
    if (g_name.find_first_not_of(' ') == std::string::npos) {
      g_wrong = PortText("It needs a name.");
    } else {
      if (g_nAsk == ASK_RENAME && !was.empty())
        g_list[g_nAskFor].name = g_name;
      else
        g_list.push_back({g_name, TouchTabText()});
      g_nAsk = ASK_NONE;
    }
  } else if (bYes && g_nAsk == ASK_DELETE) {
    if (!was.empty())
      g_list.erase(g_list.begin() + g_nAskFor);
    g_nAsk = ASK_NONE;
  } else if (bYes) {
    char *psz = SDL_GetClipboardText();
    PortTouchSetup s;
    if (psz != NULL && PortTouchFromCode(psz, &s)) {
      TouchTabTake(s.text);
      // as this device has it
      s.text = TouchTabText();
      g_list.push_back(s);
      g_nAsk = ASK_NONE;
    } else {
      g_wrong = psz == NULL || psz[0] == 0 ? PortText("No code is copied.") : PortText("This code cannot be read.");
    }
    SDL_free(psz);
  }
}

}  // namespace

void SetupsOpen(void)
{
  g_list = g_was = PortTouchSetups();
  g_nAsk = ASK_NONE;
  g_nCopiedMs = 0;
}

void SetupsAccept(void)
{
  if (g_list != g_was)
    PortTouchSetupsSave(g_list);
  g_was = g_list;
}

int SetupsChanges(void) { return g_list == g_was ? 0 : 1; }
bool SetupsBusy(void) { return g_nAsk != ASK_NONE; }

void SetupsBox(float fWidth, bool bHead)
{
  SettingsRowWidthSet(fWidth);
  SettingsBoxOpen("touchbox", 4, bHead ? PortText("Saved setups") : "");
  Text(PortText("A setup is your HUD layout and these touch controls together."), UI_FACE_TEXT, Fs(21), 0.0f, kScInkButton, -1, 1.2f);
  const int nNow = Now();
  Decl row;
  row.d.layout.childGap = Gap(Fs(8));
  row.d.layout.childAlignment.y = CLAY_ALIGN_Y_CENTER;
  Open(row);
  const float fPull = floorf(SettingsRowWidth() * 0.3f);
  if (g_list.empty()) {
    Decl none;
    none.d.layout.sizing.width = Fixed(fPull);
    Open(none);
    Text(PortText("None saved yet"), UI_FACE_BOLD, Fs(22), 0.0f, kScInkLabel);
    Close();
  } else {
    std::vector<std::string> names;
    for (const PortTouchSetup &s : g_list)
      names.push_back(s.name);
    if (nNow < 0)
      names.push_back(PortText("Not saved"));
    const int nAt = nNow < 0 ? static_cast<int>(names.size()) - 1 : nNow;
    const int n = PadPull("setuplist", 0, names, nAt, fPull);
    if (n >= 0 && n < static_cast<int>(g_list.size()))
      TouchTabTake(g_list[n].text);
  }
  if (Mini("setupsave", PortText("Save as new")))
    Ask(ASK_SAVE, -1, PortText("My setup"));
  if (nNow >= 0 && Mini("setuprename", PortText("Rename")))
    Ask(ASK_RENAME, nNow, g_list[nNow].name);
  if (nNow >= 0 && Mini("setupdelete", PortText("Delete")))
    Ask(ASK_DELETE, nNow, "");
  Close();
  Decl codes;
  codes.d.layout.childGap = Gap(Fs(8));
  codes.d.layout.childAlignment.y = CLAY_ALIGN_Y_CENTER;
  Open(codes);
  if (Mini("setupcopy", PortText("Copy its code"))) {
    SDL_SetClipboardText(PortTouchCode({nNow >= 0 ? g_list[nNow].name : std::string(PortText("My setup")), TouchTabText()}).c_str());
    g_nCopiedMs = SDL_GetTicks();
  }
  if (Mini("setupadd", PortText("Add a code")))
    Ask(ASK_CODE, -1, "");
  if (g_nCopiedMs != 0 && SDL_GetTicks() < g_nCopiedMs + 3000)
    Text(PortText("Copied."), UI_FACE_BOLD, Fs(21), 0.0f, kGold);
  Close();
  Close();
}

void SetupsAsk(void)
{
  if (g_nAsk != ASK_NONE)
    AskDialog();
}

}  // namespace Front
