// port_touchdraw.h -- what the touch HUD's parts show (port_touchdraw.cpp), drawn over their plates in
// a game and in Settings' picture of the layout: the orders, the kinds chosen, the control groups,
// the action buttons. The rest is the HUD design's own slots.
#ifndef PORT_TOUCHDRAW_H
#define PORT_TOUCHDRAW_H

#include <string>
#include <vector>
#include "port_touchlay.h"
#include "../front/port_ui.h"
#include "../hud/port_hudstate.h"

// What can be tapped: a tile's code is its kind and its number.
enum { TOUCH_TILE_BUTTON = 1, TOUCH_TILE_ORDER, TOUCH_TILE_KIND, TOUCH_TILE_GROUP, TOUCH_TILE_TURN, TOUCH_TILE_CLEAR, TOUCH_TILE_YES };
inline int PortTouchTile(int nKind, int n) { return nKind << 8 | n; }

struct PortTouchPicture {
  const PortTouchLayout *pLayout = nullptr;
  PortTouchScreen screen;
  float x = 0, y = 0, kx = 1, ky = 1;  // the screen's pixels to the list's
  const PortHudState *pState = nullptr;
  std::vector<PortHudKindLife> kinds;  // the kinds chosen, the one whose orders are shown
  int nKind = 0;
  bool bPlates = false;  // no design draws the plates: each button and group has a plain one
  bool bLate = false;    // the groups 6 to 0, not 1 to 5
  int nDown = 0;         // the tile a finger is on
  int nLit = 0;          // the button that is on, by its place in the layout, -1 for none
  int nTool = -1;        // the lit tool
  bool bOwn = true;      // units of the player's own are chosen
  bool bAll = false;     // Settings': each part shows, with its name where it has nothing in it
  std::string prompt;    // what a touch does
  // the menus' art (front/port_front_mutators.h, MenusArt), where the game's is not loaded
  bool (*pfnArt)(int nWhat, int n, float x, float y, float fSide, UiColor c) = nullptr;
};
void PortTouchPaint(const PortTouchPicture &p);
// Clear or Cancel, which comes and goes beside the buttons.
void PortTouchPaintWord(const PortTouchPicture &p, const PortTouchBox &b, const char *psz, bool bLit, bool bDown);
// A building being placed: Yes and Cancel under it, bFits when it can be built there; and the box that
// shows the ground a finger covers, in the screen's pixels. The box's picture is PortPresentLens's: Lens
// gives where, w and h the picture's size, on a side of the finger (0 above it) where there is room.
void PortTouchPaintAsk(const PortTouchPicture &p, const PortTouchBox &b, bool bYes, bool bFits, bool bDown);
struct PortTouchLens {
  PortTouchBox at, picture;
  int nSide = 0;
};
PortTouchLens PortTouchLensAt(const PortTouchScreen &s, float fFingerX, float fFingerY);
void PortTouchPaintLens(const PortTouchPicture &p, const PortTouchLens &l, float fFingerX, float fFingerY, const char *psz, bool bFits);
// What a grey button needs, in a box over it, or beside it near the screen's top: the button's box and
// the screen's size in the list's pixels, m of them to a millimetre.
void PortTouchPaintNeeds(const PortTouchBox &b, float fWidth, float fHeight, float m, const std::string &title, const std::vector<std::string> &lines);
// Which group a tile of the groups' part is, 0 to 9.
int PortTouchGroupOf(const PortTouchPart &p, int nCell, bool bLate);

#endif
