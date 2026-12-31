// port_frontdevice.h -- the menus on a device (port_frontdevice.cpp): where they are drawn larger
// than a desk's (MenuZoom) a screen's panel runs from edge to edge, its buttons in a bar at the
// foot; and a second screen, when the device has one, shows more of what the first is at. Both are
// one layout: the second screen's part is laid out in LowPane, far below the first's.
#ifndef PORT_FRONTDEVICE_H
#define PORT_FRONTDEVICE_H

#include "port_frontkit.h"
#include "port_frontlobby.h"  // PullHigh

namespace FrontKit {

// Whether the menus fill a device's screen. A desk's never do.
bool FullMenus(void);

// The units of a device's screens until the end of its scope, fTimes them: 1080 to the screen's
// height, at Sc.
struct FullUnits {
  explicit FullUnits(float fTimes = 1.0f);
  ~FullUnits();
  float fWas;
};
float FullWidth(void);   // the screen's, in the units as they are now
float FullHeight(void);

// The bar's height and the foot's, and a screen's panel between the bar and the screen's foot, the
// foot in it: left open, its parts put in it by At. In FullUnits.
const float FULL_BAR = 80, FULL_FOOT = 88;
void FullPanelOpen(const char *pszId);
float FullPanelHeight(void);  // without the foot
bool FullSquare(void);        // whether the screen is near square, as an opened folding phone's is
// The same over everything, with its title in the bar's place, until its scope's end.
struct FullSheet {
  FullSheet(const char *pszId, const char *pszTitle);
  ~FullSheet();
};
// Tabs at the right of its title, which the shoulder buttons step: the one chosen, or -1.
int FullTabs(const char *pszId, const char *const *ppNames, int n, int nAt);
int FullZ(int n);  // a part's place over the others, over a sheet's when one is open
// A button of the foot fWidth units wide, *pfX where it begins and then where the next does.
bool FullFootButton(const char *pszId, float *pfX, float fWidth, const char *pszLabel, char cKey, int nPad,
                    bool bGold = false, bool bEnabled = true);
// A smaller button at x, y in the panel; a setting's name, set smaller where it is wider than w; and a
// door to more, with the controller's button that opens it, its title and what is chosen behind it.
bool FullMini(const char *pszId, float x, float y, float w, float h, const char *pszLabel, char cKey, bool bEnabled = true,
              bool bOn = false);
void FullName(const char *psz, float x, float y, float w, float h, float fSize = 30, UiColor c = kScInkLabel);
bool FullDoor(const char *pszId, float x, float y, float w, float h, int nPad, const char *pszTitle, const std::string &say,
              bool bLit = false);
// A pulldown at x, y in the panel, w wide and h high: pick draws it as wide as it is told, in units that
// make it so.
template <class PICK> void FullPick(PICK pick, float x, float y, float w, float h)
{
  Decl d = Floating(NULL, 0, Sc(x), Sc(y), FullZ(21), CLAY_ATTACH_POINT_LEFT_TOP, CLAY_ATTACH_POINT_LEFT_TOP);
  Open(d);
  {
    const float fTimes = 1.8f;
    const FullUnits units(fTimes);
    const PullHigh high(h / fTimes);
    pick(w / fTimes);
  }
  Close();
}
// A list's row: n 1 the chosen one, 2 under the pointer.
void DrawFullRow(float x, float y, float w, float h, void *pCtx);
// A list of two-line rows, w by h at x, y in the panel: n of them, fRow units apart, each as row says.
// The one picked is lit, and brought into view when it changes; gives the one pressed or come to, or
// -1, and *pbTwice when it was pressed as the one lit is, by A or a second press.
struct FullRow {
  std::string tag, name, under;   // the tag before the name, "" for none
  std::string right, rightUnder;  // at the row's end
  UiColor tagInk = kScInkButton, rightInk = kScInkButton;
  const char *pszSay = NULL;      // what A does to it
};
struct FullListAt {
  int nFirst = 0, nSeen = -1;
};
int FullList(const char *pszId, const char *pszRow, float x, float y, float w, float h, float fRow, int n, int nPick,
             FullListAt *pAt, bool *pbTwice, FullRow (*pfnRow)(int));
// Tabs at the top left of a panel: the one chosen, or -1.
int FullPageTabs(const char *pszId, float x, float y, const char *const *ppNames, int n, int nAt);
// The box at a list's right that says all of the one picked, its text scrolled when it is more than
// fits: FullSideBody opens the text, FullSideEnd ends it, and what follows stands under it until the
// box is closed.
void FullSideBody(const char *pszId, float x, float y, float w, float h, float fScroll);
void FullSideEnd(const char *pszId, float *pfScroll);
// What the box and the second screen are written with: a small heading, a paragraph, whether it can be
// used and why, with an edge of the ink's colour, and a fact after its name.
void FullHead(const char *psz);
void FullPara(const std::string &s, UiColor c = kScInkLabel);
void FullState(const std::string &head, const std::string &line, UiColor ink);
void FullFact(const char *pszName, const std::string &value, UiColor c = kLbInkInfo);
// A page that is not there yet, in the middle of the panel: its title and why.
void FullNotYet(float y, float h, const char *psz);
// A button of the box's, in its layout.
bool FullSmall(const char *pszId, float w, float h, const char *pszLabel, char cKey, bool bEnabled = true);
// Text on one line w units wide at most, smaller where it must be and then cut.
void FullText(const std::string &s, UiFace face, float fSize, float w, UiColor c, float fSpacingEm = 0.0f);

// The second screen: whether the menus have it, its units until LowPane's end, and its size in them.
bool LowShown(void);
float LowWidth(void);
float LowHeight(void);
// The controller goes to it, or back up; it has the buttons then as a dialog has (PadLayer).
bool LowFocused(void);
void LowFocus(bool bOn);
// What the second screen shows, for a frame: one of these, laid out last, with its title when it has
// one, in LowWidth by LowHeight units. A finger presses what is in it as the pointer does above.
struct LowPane {
  explicit LowPane(const char *pszTitle = NULL);
  ~LowPane();
  float fWas;
  PadLeave *pLeave;
};
// Whether a second screen's part is being laid out, and whether the finger is on an element of it.
bool LowNow(void);
bool LowOver(Clay_ElementId id);
bool LowClicked(Clay_ElementId id);
bool LowAny(void);  // a finger has come down since the last frame
void LowTouch(int nKind, float x, float y);  // PORT_LOW_DOWN and the rest, in the screen's pixels
void LowFrameEnd(void);
// A place on it far below the first screen, in pixels; and its units, for what is drawn there.
bool LowPlace(float y);
float LowZoom(void);
// Before the frame's layout, and once it is drawn: the second screen's part handed on. bOn false
// gives the screen back.
void LowBegin(void);
void LowEnd(bool bOn = true);

// A button of the second screen as a large tile, its label in capitals in the middle.
bool LowTile(const char *pszId, int nIndex, float w, float h, const char *pszLabel, bool bEnabled = true);

}  // namespace FrontKit

#endif
