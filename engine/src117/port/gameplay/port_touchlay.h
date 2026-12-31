// port_touchlay.h -- a HUD in parts for play by touch (port_touchlay.cpp): the minimap, the orders,
// the chosen units and the rest, each a plate of its own that can be moved, sized, shaped and left
// out, with the action buttons among them. A place is in millimetres from the nearest edge, so a
// layout keeps its size on any screen; one is kept for a screen near square and one for a wide one.
#ifndef PORT_TOUCHLAY_H
#define PORT_TOUCHLAY_H

#include <string>
#include <vector>

struct PortJson;

enum {
  TOUCH_PART_MAP, TOUCH_PART_CARD, TOUCH_PART_KINDS, TOUCH_PART_PORTRAIT, TOUCH_PART_GROUPS, TOUCH_PART_RESOURCES,
  TOUCH_PART_CLOCK, TOUCH_PART_PROMPT, TOUCH_PART_BUTTON, TOUCH_PARTS
};
enum { TOUCH_WORKS_TAP, TOUCH_WORKS_HELD, TOUCH_WORKS_STAYS, TOUCH_WORKS };
enum { TOUCH_FRAME_FULL, TOUCH_FRAME_THIN, TOUCH_FRAME_NONE, TOUCH_FRAMES };
enum { TOUCH_READY_STANDARD, TOUCH_READY_PODS, TOUCH_READY_FEW, TOUCH_READYS };

// The screen a layout is on: its pixels, a millimetre's, and what its left and right edges lose to a
// camera or a rounded corner.
struct PortTouchScreen {
  float w = 0, h = 0, m = 1, l = 0, r = 0;
  bool Square(void) const { return h > w * 0.7f; }
};
struct PortTouchBox {
  float x = 0, y = 0, w = 0, h = 0;
  bool Has(float px, float py) const { return px >= x && py >= y && px < x + w && py < y + h; }
};

struct PortTouchPart {
  int nKind = 0;
  float s = 1;         // one cell, or the short side
  int nShape = 0;      // of the kind's shapes
  int nAx = 0, nAy = 0;  // the edge it is measured from: 0 left or top, 1 the middle, 2 right or bottom
  float dx = 0, dy = 0;  // its middle from there
  float fOpacity = 1;
  bool bOff = false;
  bool bChosen = false;  // shown while units are chosen, not always
  bool bBare = false;    // the resources or the clock without a plate
  int nAct = 0;          // a button's: what it does (port_touchset.h) and how
  int nWorks = TOUCH_WORKS_TAP;
  bool bTool = false;    // one of the tool buttons, there for that way to play alone
  bool bAway = false;    // off while the tool buttons are there
  bool operator==(const PortTouchPart &o) const;
};
struct PortTouchLayout {
  std::vector<PortTouchPart> parts;
  int nReady = TOUCH_READY_STANDARD;  // the ready-made one it began as
  int nFrame = TOUCH_FRAME_THIN;
  bool bOwn = false;                  // changed since
  bool operator==(const PortTouchLayout &o) const { return nReady == o.nReady && nFrame == o.nFrame && bOwn == o.bOwn && parts == o.parts; }
};

struct PortTouchKind {
  const char *pszId, *pszName;
  float s, fLeast, fMost;
  int aShapes[5][2];  // columns by rows
  int nShapes, nCells;
};
extern const PortTouchKind kPortTouchKinds[TOUCH_PARTS];

PortTouchLayout PortTouchReady(int nReady, const PortTouchScreen &s, int nFrame = TOUCH_FRAME_THIN);
// The tool buttons put in free room and Attack and Box away, or all as it was.
void PortTouchTools(PortTouchLayout *p, const PortTouchScreen &s, bool bOn);
void PortTouchMirror(PortTouchLayout *p);

// Where a part stands, in the screen's pixels: its plate, a cell of it, and the key beside five groups.
PortTouchBox PortTouchPlate(const PortTouchLayout &l, const PortTouchPart &p, const PortTouchScreen &s);
int PortTouchCells(const PortTouchPart &p);
PortTouchBox PortTouchCell(const PortTouchLayout &l, const PortTouchPart &p, const PortTouchScreen &s, int nCell);
bool PortTouchTurns(const PortTouchPart &p);
PortTouchBox PortTouchTurn(const PortTouchLayout &l, const PortTouchPart &p, const PortTouchScreen &s);
// The size of what is in it, in millimetres.
void PortTouchInner(const PortTouchPart &p, float *pfW, float *pfH);
// The part's middle put at a pixel, and the parts it covers, by their places in the layout.
void PortTouchStand(PortTouchPart *p, const PortTouchScreen &s, float fX, float fY);
std::vector<int> PortTouchCovers(const PortTouchLayout &l, int nPart, const PortTouchScreen &s);
// Free room for a box of that size, nearest to a point.
bool PortTouchRoom(const PortTouchLayout &l, const PortTouchScreen &s, float w, float h, float fX, float fY, PortTouchBox *pOut);

std::string PortTouchPartName(const PortTouchPart &p);
std::string PortTouchButtonName(int nAct);  // short, for its face

// The layout as a HUD design's file (docs/hud-format.md), its plates the Mech design's own parts built
// at its sizes.
std::string PortTouchHudText(const PortTouchLayout &l, const PortTouchScreen &s);

std::string PortTouchLayoutJson(const PortTouchLayout &l);
bool PortTouchLayoutRead(const PortJson &j, PortTouchLayout *p);

#endif
