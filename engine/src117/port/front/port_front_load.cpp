// port_front_load.cpp -- Load Game (docs/modules/front-end.md), the dialog over
// the campaign screen: the profile's saves,
// where 1.17 keeps them (save\<ID>\), all of them, the campaign's or the skirmishes', each with
// its map and when it was saved, read from the text a save starts with (write_save_header).
// Load starts one as 1.17's Load screen does (port_launch.cpp), and Delete deletes it after
// asking. Presentation only.
//
// The game menu's Load Game and Save Game are the same dialog over a game (port_front_gamemenu.cpp,
// the saves of the kind the game makes, Load sending the load as 1.17's Load dialog does,
// and Save, with a name to save under, as its Save dialog does (PortGameLoad, PortGameSave). What
// either chose waits for GameSavesStep, which the game menu's step calls out of the frame.
#include <windows.h>
#include <math.h>
#include <stdio.h>
#include <string.h>
#include <algorithm>
#include <string>
#include <vector>
#include "../gameplay/port_launch.h"  // PortLaunchLoadFile
#include "grid.h"         // IsBroodwar
#include "saveload.h"     // MakeSaveDir, GetSaveExtension, sub_498B30
#include "port_frontkit.h"
#include "port_frontdevice.h"
#include "../gameplay/port_pad.h"
#include "port_frontlobby.h"
#include "port_frontscreens.h"
#include "port_gamemenu.h"  // PortGameLoad, PortGameSave
#include "port_ui.h"
#include "../../gen/globals117.h"

using namespace FrontKit;

namespace {

struct Save {
  std::string path, name, title, type;
  std::string map;  // its map, in the game's archives or a file
  bool bCampaign = false;
  bool bExpansion = false;  // Brood War's rather than StarCraft's, as its extension says
  FILETIME when;
};

std::vector<Save> g_saves;
bool g_bLoadUp;
bool g_bLoaded;
int g_nLoadTab;     // 0 all, 1 the campaign's, 2 the skirmishes'
int g_nSave;        // in the tab's list
bool g_bDeleteSave;
std::string g_loadNote;

// Over a game: which of its dialogs this is, the name Save saves under (and the one saved under
// last, which the next Save starts with, as 1.17 remembers it), a Replace asked for, and what
// waits for GameSavesStep.
enum { SAVES_MENU, SAVES_GAME_LOAD, SAVES_GAME_SAVE };
int g_nMode;
std::string g_name, g_lastName;
bool g_bReplaceSave;
enum { ASKED_NONE, ASKED_LOAD, ASKED_SAVE, ASKED_REPLACE };
int g_nAsked;
std::string g_asked;

const size_t kNameMost = 27;  // the characters 1.17's edit box takes (edit_key_evt)

// What write_save_header writes before the save's data, a line each: the game type, the map's
// title and its path, which for a campaign's mission is in the game's archives (campaign\...).
void ReadSave(Save &s)
{
  FILE *f = fopen(s.path.c_str(), "rb");
  if (f == NULL)
    return;
  char line[512];
  for (int n = 0; n < 24 && fgets(line, sizeof line, f) != NULL; ++n) {
    if (strchr(line, 0x1A) != NULL)
      break;
    std::string l = line;
    while (!l.empty() && (l.back() == '\r' || l.back() == '\n' || l.back() == ' '))
      l.pop_back();
    const size_t c = l.find(":  ");
    if (c == std::string::npos)
      continue;
    std::string key = l.substr(0, c), value = l.substr(c + 3);
    key.erase(0, key.find_first_not_of(' '));
    if (key == "Game Type")
      s.type = value;
    else if (key == "SCM Title")
      s.title = value;
    else if (key == "SCM Path") {
      s.bCampaign = _strnicmp(value.c_str(), "campaign\\", 9) == 0;
      s.map = value;
    }
  }
  fclose(f);
}

// The saves of the kind GetSaveExtension names, added to the list.
void AddSaves(const std::string &dir)
{
  WIN32_FIND_DATAA fd;
  const HANDLE h = FindFirstFileA((dir + "*" + GetSaveExtension()).c_str(), &fd);
  if (h == INVALID_HANDLE_VALUE)
    return;
  do {
    if (fd.dwFileAttributes & FILE_ATTRIBUTE_DIRECTORY)
      continue;
    Save s;
    s.path = dir + fd.cFileName;
    s.name = fd.cFileName;
    const size_t nDot = s.name.rfind('.');
    if (nDot != std::string::npos)
      s.name.erase(nDot);
    s.when = fd.ftLastWriteTime;
    s.bExpansion = gbIsExpansion != 0;
    ReadSave(s);
    g_saves.push_back(s);
  } while (FindNextFileA(h, &fd));
  FindClose(h);
}

// The saves a list shows: a single-player game's in the menus, of both games, and in one, or a
// multiplayer game's in one, of the game played.
void ListSaves(void)
{
  g_saves.clear();
  char szDir[MAX_PATH];
  if (!MakeSaveDir(gLocalPlayerName, szDir, sizeof szDir, 0))
    return;
  AddSaves(szDir);
  if (g_nMode == SAVES_MENU && IsBroodwar()) {
    gbIsExpansion ^= 1;
    AddSaves(szDir);
    gbIsExpansion ^= 1;
  }
  std::sort(g_saves.begin(), g_saves.end(),
            [](const Save &a, const Save &b) { return CompareFileTime(&a.when, &b.when) > 0; });
}

std::vector<int> TabSaves(void)
{
  std::vector<int> v;
  for (size_t i = 0; i < g_saves.size(); ++i)
    if (g_nLoadTab == 0 || (g_nLoadTab == 1) == g_saves[i].bCampaign)
      v.push_back(static_cast<int>(i));
  return v;
}

void LoadSave(void)
{
  const std::vector<int> v = TabSaves();
  if (g_nSave < 0 || g_nSave >= static_cast<int>(v.size()))
    return;
  const Save &s = g_saves[v[g_nSave]];
  if (g_nMode == SAVES_GAME_LOAD) {
    g_nAsked = ASKED_LOAD;
    g_asked = s.name;
    return;
  }
  // a save loads only in its own game
  const BYTE bWasExpansion = gbIsExpansion;
  gbIsExpansion = s.bExpansion ? 1 : 0;
  if (PortLaunchLoadFile(s.path.c_str())) {
    FrontLog("load game: %s\n", s.path.c_str());
    g_bLoadUp = false;
    g_bLoaded = true;
  } else {
    gbIsExpansion = bWasExpansion;
    g_loadNote = PortText("That save could not be loaded.");
    FrontLog("load game: %s did not load\n", s.path.c_str());
  }
}

// Save under the name given, its trailing spaces left off, asking first when a save of that name
// is there.
void SaveName(void)
{
  std::string name = g_name;
  while (!name.empty() && name.back() == ' ')
    name.pop_back();
  if (name.empty())
    return;
  g_asked = name;
  for (const Save &s : g_saves)
    if (_stricmp(s.name.c_str(), name.c_str()) == 0) {
      g_bReplaceSave = true;
      return;
    }
  g_nAsked = ASKED_SAVE;
}

void DeleteSave(void)
{
  g_bDeleteSave = false;
  const std::vector<int> v = TabSaves();
  if (g_nSave < 0 || g_nSave >= static_cast<int>(v.size()))
    return;
  const Save &s = g_saves[v[g_nSave]];
  const BYTE bWasExpansion = gbIsExpansion;
  gbIsExpansion = s.bExpansion ? 1 : 0;  // the file's extension
  const bool bDeleted = sub_498B30(s.name.c_str()) != 0;
  gbIsExpansion = bWasExpansion;
  if (!bDeleted) {
    g_loadNote = PortText("That save could not be deleted.");
    return;
  }
  FrontLog("load game: %s deleted\n", s.path.c_str());
  ListSaves();
  const int n = static_cast<int>(TabSaves().size());
  g_nSave = g_nSave >= n ? n - 1 : g_nSave;
}

// The row picked, and for Save its name, as 1.17's list puts the name in the box.
void Pick(int k, const std::vector<int> &v)
{
  g_nSave = k;
  g_loadNote.clear();
  if (g_nMode == SAVES_GAME_SAVE && k >= 0 && k < static_cast<int>(v.size()))
    g_name = g_saves[v[k]].name.substr(0, kNameMost);
}

void SaveTab(int i, const char *pszLabel)
{
  Decl t = Box("lgtab", i);
  const bool bOn = i == g_nLoadTab;
  const bool bHot = Over(t.d.id);
  if (Clicked(t.d.id)) {
    g_nLoadTab = i;
    g_nSave = g_nMode == SAVES_GAME_SAVE ? -1 : 0;
  }
  t.d.layout.sizing.width = Grow();
  t.d.layout.sizing.height = Fixed(Sc(46));
  t.d.layout.padding = Pad(Fs(22), Fs(22), 0, 0);
  t.d.layout.childAlignment.y = CLAY_ALIGN_Y_CENTER;
  t.d.custom.customData = Custom(DrawScRaised, bOn ? kScTabOn : bHot ? kScTabHi : kScTab);
  Open(t);
  Text(pszLabel, UI_FACE_WIDE, Fs(16), 0.03f, bOn || bHot ? kScInkHi : kScInkButton);
  if (bOn && PadShown()) {
    Spacer();
    PadShoulders();
  }
  Close();
}

// Save's name box: the typing a file's name can hold, as 1.17's edit_key_evt takes it, no space to
// start it; none while a confirm is up.
void NameBox(bool bFocus)
{
  // a file's name: ASCII, as 1.17 names its files with Windows' ANSI calls
  g_typed.erase(std::remove_if(g_typed.begin(), g_typed.end(),
                               [](char c) { return strchr("\\/:*?\"<>|", c) != NULL || (c & 0x80) != 0; }),
                g_typed.end());
  while (g_name.empty() && !g_typed.empty() && g_typed[0] == ' ')
    g_typed.erase(0, 1);
  Decl row;
  row.d.layout.sizing.width = Grow();
  row.d.layout.childGap = Gap(Fs(16));
  row.d.layout.childAlignment.y = CLAY_ALIGN_Y_CENTER;
  Open(row);
  Text(PortText("Save as"), UI_FACE_BOLD, Fs(18), 0.0f, kScInkLabel);
  Decl edit = Box("lgname");
  edit.d.layout.sizing.width = Grow();
  edit.d.layout.sizing.height = Fixed(Sc(52));
  ScEdit(edit, &g_name, kNameMost, PortText("A name for the save"), bFocus);
  Close();
}

// The questions over the dialog, and what its buttons do.
void SavesAnswer(const std::vector<int> &v, bool bLoad, bool bDelete, bool bClose)
{
  const bool bSave = g_nMode == SAVES_GAME_SAVE, bPicked = g_nSave >= 0 && g_nSave < static_cast<int>(v.size());
  if (g_bDeleteSave && bPicked) {
    const char *const kButtons[] = {PortText("Delete"), PortText("Cancel")};
    // {0} the save's name
    const int n = FrontDialog(Keep(PortTextF("Delete {0}?", {g_saves[v[g_nSave]].name})),
                              PortText("The saved game is deleted. Your campaign progress stays."), kButtons, "DC", 2);
    if (n == 0)
      DeleteSave();
    else if (n == 1)
      g_bDeleteSave = false;
    return;
  }
  if (g_bReplaceSave) {
    const char *const kButtons[] = {PortText("Replace"), PortText("Cancel")};
    // {0} the name the game would be saved under
    const int n = FrontDialog(Keep(PortTextF("Replace {0}?", {g_asked})),
                              PortText("A saved game of that name is there already. Saving replaces it."), kButtons,
                              "RC", 2);
    if (n == 0)
      g_nAsked = ASKED_REPLACE;
    if (n >= 0)
      g_bReplaceSave = false;
    return;
  }
  if (bLoad && bSave)
    SaveName();
  else if (bLoad)
    LoadSave();
  else if (bDelete)
    g_bDeleteSave = true;
  else if (bClose)
    g_bLoadUp = false;
}

// What a save is of: the campaign or a skirmish, its type, its map and its game.
std::string SaveWhat(const Save &s)
{
  std::string what = s.bCampaign ? std::string(PortText("Campaign"))
                     : s.type.empty() ? std::string(PortText("Skirmish"))
                                      : PortText("Skirmish") + std::string(kDot) + s.type;
  if (!s.title.empty())
    what += kDot + s.title;
  if (g_nMode == SAVES_MENU)
    what += std::string(kDot) + (s.bExpansion ? "Brood War" : "StarCraft");
  return what;
}

// The dialog on a device (port_frontdevice.h): over everything, the list beside the chosen save's map.
void SavesFull(void)
{
  const bool bSave = g_nMode == SAVES_GAME_SAVE;
  std::vector<int> v = TabSaves();
  bool bLoad, bDelete, bClose;
  {
    const FullUnits units;
    const FullSheet sheet("lgdlg", bSave ? PortText("SAVE GAME") : PortText("LOAD GAME"));
    const char *const apTabs[] = {PortText("All Saves"), PortText("Campaign"), PortText("Skirmish")};
    const int nTab = FullTabs("lgtab", apTabs, 3, g_nLoadTab);
    if (nTab >= 0) {
      g_nLoadTab = nTab;
      g_nSave = bSave ? -1 : 0;
    }
    v = TabSaves();
    if (g_nSave >= static_cast<int>(v.size()))
      g_nSave = static_cast<int>(v.size()) - 1;
    const bool bPicked = g_nSave >= 0;
    const float W = FullWidth(), H = FullPanelHeight(), fList = 1238, fRow = 122;
    float fTop = 14;
    if (bSave) {
      Decl name = At("lgnamerow", 14, fTop, W - 28, 80);
      name.d.floating.zIndex = static_cast<int16_t>(FullZ(22));
      Open(name);
      {
        const FullUnits larger(1.5f);
        NameBox(!g_bDeleteSave && !g_bReplaceSave);
      }
      Close();
      fTop += 96;
    }
    const int nFit = SDL_max(1, static_cast<int>((H - fTop) / fRow)), nMost = SDL_max(0, static_cast<int>(v.size()) - nFit);
    static int s_nFirst, s_nSeen;
    Decl well = At("lgwell", 14, fTop, fList, H - fTop);
    well.d.floating.zIndex = static_cast<int16_t>(FullZ(21));
    well.d.clip.vertical = true;
    Open(well);
    s_nFirst += WheelRows(Id("lgwell"), 1);
    if (s_nSeen != g_nSave) {
      s_nSeen = g_nSave;
      if (g_nSave >= 0)
        s_nFirst = SDL_clamp(s_nFirst, g_nSave - nFit + 1, g_nSave);
    }
    s_nFirst = SDL_clamp(s_nFirst, 0, nMost);
    bool bRow = false;
    for (int k = s_nFirst; k < static_cast<int>(v.size()) && (k - s_nFirst) * fRow < H - fTop; ++k) {
      const Save &s = g_saves[v[k]];
      Decl row = Floating("lgrow", k, 0.0f, Sc((k - s_nFirst) * fRow), FullZ(22), CLAY_ATTACH_POINT_LEFT_TOP,
                          CLAY_ATTACH_POINT_LEFT_TOP);
      row.d.floating.clipTo = CLAY_CLIP_TO_ATTACHED_PARENT;
      const bool bHot = Over(row.d.id);
      if (RowPicked(row.d.id)) {
        Pick(k, v);
        s_nSeen = k;
        bRow = DoubleClicked(row.d.id);
      }
      const bool bOn = k == g_nSave;
      if (bOn)
        PadStart(row.d.id);
      row.d.layout.sizing.width = Fixed(Sc(fList));
      row.d.layout.sizing.height = Fixed(Sc(fRow - 6));
      row.d.layout.padding = Pad(Fs(28), Fs(26), 0, 0);
      row.d.layout.childGap = Gap(Fs(20));
      row.d.layout.childAlignment.y = CLAY_ALIGN_Y_CENTER;
      row.d.custom.customData = Custom(DrawFullRow, kScTab, 0.0f, (bOn ? 1 : 0) | (bHot ? 2 : 0));
      Open(row);
      const std::string date = FileDate(s.when);
      const float fDate = UiTextWidth(UI_FACE_TEXT, roundf(UiPx(Fs(25))), 0.0f, date.c_str()) / Sc(1) + 6;
      Decl t;
      t.d.layout.layoutDirection = CLAY_TOP_TO_BOTTOM;
      t.d.layout.childGap = Gap(Fs(4));
      Open(t);
      FullText(s.name, UI_FACE_BOLD, 34, fList - 80 - fDate, bOn || bHot ? kScInkHi : kLbInkInfo);
      FullText(SaveWhat(s), UI_FACE_TEXT, 25, fList - 80 - fDate, kScInkLabel);
      Close();
      Spacer();
      Text(Keep(date), UI_FACE_TEXT, Fs(25), 0.0f, kLbInkInfo);
      Close();
    }
    if (bSave)
      PadStart(Id("lgname"));
    if (v.empty()) {
      if (!bSave)
        PadStart(Id("lgtab", g_nLoadTab));
      Decl em;
      em.d.layout.layoutDirection = CLAY_TOP_TO_BOTTOM;
      em.d.layout.padding = Pad(Fs(24), Fs(24), Fs(30), 0);
      em.d.layout.childGap = Gap(Fs(12));
      Open(em);
      // {0} the profile's name
      Text(Keep(!g_saves.empty() ? std::string(PortText("No saves of this kind."))
                                 : PortTextF("{0} has no saved games yet.", {gLocalPlayerName})),
           UI_FACE_BOLD, Fs(32), 0.0f, kLbInkInfo);
      if (!bSave)
        Text(PortText("Save during a mission or a skirmish from the game's menu, with Save Game."), UI_FACE_TEXT, Fs(26), 0.0f,
             kLbInkDesc, -1, 1.3f);
      Close();
    }
    Close();
    if (bPicked) {
      const Save &s = g_saves[v[g_nSave]];
      static MapPicture s_pic;
      s_pic.nSlot = 46;
      const float fX = 14 + fList + 24, fW = W - fX - 18;
      Decl side = At("lgside", fX, fTop, fW, H - fTop - 10);
      side.d.floating.zIndex = static_cast<int16_t>(FullZ(21));
      side.d.layout.layoutDirection = CLAY_TOP_TO_BOTTOM;
      side.d.layout.childGap = Gap(Fs(8));
      Open(side);
      if (!s.map.empty() && MapPictureOpen(&s_pic, s.map) && s_pic.bMinimap)
        MapPreview("lgmap", &s_pic, s_pic.tileset, "", s_pic.w, s_pic.h, fW, fminf(fW, H - fTop - 190), FullZ(23), false, false,
                   NULL);
      Text(Keep(s.name), UI_FACE_BOLD, Fs(36), 0.0f, kScInkHi, -1, 1.15f);
      Text(Keep(SaveWhat(s) + kDot + FileDate(s.when)), UI_FACE_TEXT, Fs(26), 0.0f, kScInkLabel, -1, 1.25f);
      Close();
    }
    float fFoot = 14;
    bLoad = bSave ? FullFootButton("lgload", &fFoot, 388, PortText("Save"), 0, PAD_WEST, true, !g_name.empty())
                  : FullFootButton("lgload", &fFoot, 388, PortText("Load"), 'L', PAD_WEST, true, bPicked);
    bDelete = FullFootButton("lgdelete", &fFoot, 292, PortText("Delete"), bSave ? 0 : 'D', PAD_NORTH, false, bPicked);
    bClose = FullFootButton("lgclose", &fFoot, 292, PortText("Cancel"), bSave ? 0 : 'C', PAD_EAST);
    if (!g_loadNote.empty()) {
      Decl note = Floating(NULL, 0, Sc(fFoot + 8), Sc(H + 8), FullZ(22), CLAY_ATTACH_POINT_LEFT_TOP, CLAY_ATTACH_POINT_LEFT_TOP);
      note.d.layout.sizing.width = Fixed(Sc(480));
      note.d.layout.sizing.height = Fixed(Sc(72));
      note.d.layout.childAlignment.y = CLAY_ALIGN_Y_CENTER;
      Open(note);
      Text(Keep(g_loadNote), UI_FACE_BOLD, Fs(22), 0.0f, kScInkAccept, -1, 1.2f);
      Close();
    }
    bLoad |= bRow;
  }
  SavesAnswer(v, bLoad, bDelete, bClose);
}

}  // namespace

namespace FrontKit {

void LoadGameOpen(void)
{
  g_nMode = SAVES_MENU;
  ListSaves();
  g_bLoadUp = true;
  g_bLoaded = false;
  g_nLoadTab = 0;
  g_nSave = 0;
  g_bDeleteSave = g_bReplaceSave = false;
  g_nAsked = ASKED_NONE;
  g_loadNote.clear();
  FrontLog("load game: %u saves of %s\n", static_cast<unsigned>(g_saves.size()), gLocalPlayerName);
}

void GameSavesOpen(bool bSave)
{
  LoadGameOpen();
  g_nMode = bSave ? SAVES_GAME_SAVE : SAVES_GAME_LOAD;
  if (bSave) {
    g_nSave = -1;
    g_name = g_lastName;
  }
}

void GameSavesClose(void)
{
  g_bLoadUp = g_bDeleteSave = g_bReplaceSave = false;
  g_nAsked = ASKED_NONE;
}

bool GameSavesStep(void)
{
  const int nAsked = g_nAsked;
  g_nAsked = ASKED_NONE;
  if (nAsked == ASKED_LOAD) {
    if (PortGameLoad(g_asked.c_str())) {
      FrontLog("load game: %s, from the game menu\n", g_asked.c_str());
      g_bLoadUp = false;
      return true;
    }
    g_loadNote = PortText("That save could not be loaded.");
  } else if (nAsked == ASKED_SAVE || nAsked == ASKED_REPLACE) {
    switch (PortGameSave(g_asked.c_str(), nAsked == ASKED_REPLACE)) {
      case PORT_SAVE_DONE:
        FrontLog("save game: %s\n", g_asked.c_str());
        g_lastName = g_asked;
        g_bLoadUp = false;
        return true;
      case PORT_SAVE_THERE:
        g_bReplaceSave = true;
        break;
      case PORT_SAVE_FULL:
        g_loadNote = PortText("The profile has 128 saved games, the most it keeps. Delete one to save another.");
        break;
      case PORT_SAVE_BAD_NAME:
        g_loadNote = PortText("A file cannot be named that. Try another name.");
        break;
      case PORT_SAVE_NOT_REPLACED:
        g_loadNote = PortText("The save of that name could not be replaced.");
        break;
    }
  }
  return false;
}

bool LoadGameUp(void)
{
  return g_bLoadUp;
}

bool LoadGameStarted(void)
{
  return g_bLoaded;
}

void LoadGameDialog(void)
{
  if (!g_bLoadUp)
    return;
  if (FullMenus()) {
    SavesFull();
    return;
  }
  const bool bSave = g_nMode == SAVES_GAME_SAVE;
  const float lw = fminf(1545, UiWidth() / Sc(1) - 160), lh = fminf(925, UiHeight() / Sc(1) - 220);
  const bool bOut = DialogOpen("lgdlg", lw, lh, 150);
  DialogTitle(bSave ? PortText("SAVE GAME") : PortText("LOAD GAME"));
  Decl body;
  body.d.layout.sizing.width = Grow();
  body.d.layout.sizing.height = Grow();
  body.d.layout.childGap = Gap(Fs(24));
  Open(body);
  Decl tabs;
  tabs.d.layout.layoutDirection = CLAY_TOP_TO_BOTTOM;
  tabs.d.layout.sizing.width = Fixed(Sc(320));
  tabs.d.layout.childGap = Gap(Fs(12));
  Open(tabs);
  if (g_nTabStep != 0) {
    g_nLoadTab = TabStepped(g_nLoadTab, 3);
    g_nSave = g_nMode == SAVES_GAME_SAVE ? -1 : 0;
  }
  SaveTab(0, PortText("All Saves"));
  SaveTab(1, PortText("Campaign"));
  SaveTab(2, PortText("Skirmish"));
  Close();
  Decl well = Box("lgwell");
  well.d.layout.layoutDirection = CLAY_TOP_TO_BOTTOM;
  well.d.layout.sizing.width = Grow();
  well.d.layout.sizing.height = Grow();
  well.d.layout.padding = Pad(Fs(8), Fs(8), Fs(8), Fs(8));
  well.d.layout.childGap = Gap(Fs(4));
  well.d.clip.vertical = true;
  InnerBox(well);
  Open(well);
  const std::vector<int> v = TabSaves();
  if (g_nSave >= static_cast<int>(v.size()))
    g_nSave = static_cast<int>(v.size()) - 1;
  if (v.empty()) {
    PadStart(Id("lgtab", g_nLoadTab));
    Decl em;
    em.d.layout.layoutDirection = CLAY_TOP_TO_BOTTOM;
    em.d.layout.sizing.width = Grow();
    em.d.layout.sizing.height = Grow();
    em.d.layout.childAlignment.x = CLAY_ALIGN_X_CENTER;
    em.d.layout.childAlignment.y = CLAY_ALIGN_Y_CENTER;
    em.d.layout.childGap = Gap(Fs(10));
    Open(em);
    // {0} the profile's name
    Text(Keep(!g_saves.empty() ? std::string(PortText("No saves of this kind."))
                               : PortTextF("{0} has no saved games yet.", {gLocalPlayerName})),
         UI_FACE_BOLD, Fs(21), 0.0f, kLbInkInfo, -1, 0.0f, true);
    if (!bSave) {
      Decl line;
      line.d.layout.sizing.width = Fixed(Sc(560));
      Open(line);
      Text(PortText("Save during a mission or a skirmish with F10, Save Game. Saves belong to the profile that made "
                    "them, as the original kept them in save\\<ID>\\."),
           UI_FACE_TEXT, Fs(17), 0.0f, kLbInkDesc, -1, 1.45f, true);
      Close();
    }
    Close();
  }
  // the rows from the one picked back, so it shows; Save's name box takes a row's room
  const int nFit = static_cast<int>((lh - 75 - 120 - 16 - (bSave ? 76 : 0)) / 82);
  const int nFirst = g_nSave >= nFit ? g_nSave - nFit + 1 : 0;
  for (int k = nFirst; k < static_cast<int>(v.size()); ++k) {
    const Save &s = g_saves[v[k]];
    Decl row = Box("lgrow", k);
    const bool bOn = k == g_nSave;
    const bool bHot = Over(row.d.id);
    if (bOn)
      PadStart(row.d.id);
    if (RowPicked(row.d.id)) {
      Pick(k, v);
      if (DoubleClicked(row.d.id)) {
        if (bSave)
          SaveName();
        else
          LoadSave();
      }
    }
    row.d.layout.layoutDirection = CLAY_TOP_TO_BOTTOM;
    row.d.layout.sizing.width = Grow();
    row.d.layout.padding = Pad(Fs(16), Fs(16), Fs(12), Fs(12));
    row.d.layout.childGap = Gap(Fs(3));
    row.d.backgroundColor = Col(bOn || bHot ? kLbItemHi : kLbItem);
    row.d.border = Border(bOn ? kScButtonHi.rim : kNone, 1, 1, 1, 1);
    Radius(row, 3);
    Open(row);
    Text(Keep(s.name), UI_FACE_BOLD, Fs(19), 0.0f, bOn || bHot ? kScInkHi : kLbInkInfo);
    Text(Keep(SaveWhat(s)), UI_FACE_TEXT, Fs(15), 0.0f, kLbInkDesc);
    // {0} when the game was saved
    Text(Keep(PortTextF("Saved {0}", {FileDate(s.when)})), UI_FACE_TEXT, Fs(14), 0.0f, kScInkOff);
    Close();
  }
  Close();
  Close();
  if (bSave)
    NameBox(!g_bDeleteSave && !g_bReplaceSave);
  Decl foot;
  foot.d.layout.sizing.width = Grow();
  foot.d.layout.childGap = Gap(Fs(12));
  foot.d.layout.childAlignment.y = CLAY_ALIGN_Y_CENTER;
  Open(foot);
  const bool bPicked = g_nSave >= 0 && g_nSave < static_cast<int>(v.size());
  Decl lb = Box("lgload");
  lb.d.layout.sizing.width = Fixed(Sc(275));
  lb.d.layout.sizing.height = Fixed(Sc(52));
  const bool bLoad = bSave ? ScButton(lb, PortText("Save"), 0, true, !g_name.empty())
                           : ScButton(lb, PortText("Load"), 'L', true, !v.empty());
  Decl db = Box("lgdelete");
  db.d.layout.sizing.width = Fixed(Sc(200));
  db.d.layout.sizing.height = Fixed(Sc(52));
  const bool bDelete = ScButton(PadOn(db, PAD_NORTH), PortText("Delete"), bSave ? 0 : 'D', false, bPicked);
  Decl cb = Box("lgclose");
  cb.d.layout.sizing.width = Fixed(Sc(200));
  cb.d.layout.sizing.height = Fixed(Sc(52));
  const bool bClose =
      ScButton(PadOn(cb, PAD_EAST), g_nMode == SAVES_MENU ? PortText("Close") : PortText("Cancel"), bSave ? 0 : 'C', false);
  if (!g_loadNote.empty())
    Text(Keep(g_loadNote), UI_FACE_TEXT, Fs(15), 0.0f, kScInkAccept);
  Spacer();
  // {0} the profile's name
  Text(Keep(PortTextF("Saves of {0}", {gLocalPlayerName}) +
            (g_nMode == SAVES_MENU ? std::string() : std::string(kDot) + (gbIsExpansion ? "Brood War" : "StarCraft"))),
       UI_FACE_TEXT, Fs(15), 0.0f, kLbInkDesc);
  Close();
  Close();  // the dialog
  SavesAnswer(v, bLoad, bDelete, bClose || bOut);
}

// The dialog's keys. Save's are the name box's, so it has no letters: Enter saves and Escape goes
// back, as in 1.17's.
bool LoadGameKeys(void)
{
  if (!g_bLoadUp)
    return false;
  if (g_bDeleteSave || g_bReplaceSave) {
    if (Key(VK_ESCAPE))
      g_bDeleteSave = g_bReplaceSave = false;
    return true;
  }
  const std::vector<int> v = TabSaves();
  const int n = static_cast<int>(v.size());
  if (Key(VK_DOWN) && g_nSave + 1 < n)
    Pick(g_nSave + 1, v);
  else if (Key(VK_UP) && g_nSave > 0)
    Pick(g_nSave - 1, v);
  else if (g_nMode == SAVES_GAME_SAVE) {
    if (Key(VK_RETURN))
      SaveName();
    else if (Key(VK_ESCAPE))
      g_bLoadUp = false;
  } else if (Key('L') || Key(VK_RETURN))
    LoadSave();
  else if (Key('D') && n > 0)
    g_bDeleteSave = true;
  else if (Key('C') || Key(VK_ESCAPE))
    g_bLoadUp = false;
  return true;
}

}  // namespace FrontKit
