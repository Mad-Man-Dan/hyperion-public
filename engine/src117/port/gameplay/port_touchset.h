// port_touchset.h -- what fingers do in a game, as the player sets it (port_touchset.cpp): one of
// four ways to play, what each touch does in it, and how it feels. Kept in the player's profile.
#ifndef PORT_TOUCHSET_H
#define PORT_TOUCHSET_H

#include <string>
#include <vector>
#include "port_touchlay.h"

struct PortJson;

enum { TOUCH_WAY_PAN, TOUCH_WAY_BOX, TOUCH_WAY_WHEEL, TOUCH_WAY_TOOLS, TOUCH_WAYS };
// With tool buttons, the one that is lit says what a finger does.
enum { TOUCH_TOOL_CHOOSE, TOUCH_TOOL_MOVE, TOUCH_TOOL_ATTACK, TOUCH_TOOL_LOOK, TOUCH_TOOLS };
// The touches: the first five in every way but the tools', which has its own for each tool.
enum {
  TOUCH_TAP, TOUCH_TWICE, TOUCH_HOLD, TOUCH_DRAG, TOUCH_TWO,
  TOUCH_CHOOSE_TAP, TOUCH_CHOOSE_TWICE, TOUCH_CHOOSE_DRAG, TOUCH_MOVE_TAP, TOUCH_MOVE_DRAG, TOUCH_ATTACK_TAP,
  TOUCH_ATTACK_DRAG, TOUCH_LOOK_DRAG, TOUCH_ROWS
};
// What a touch does: a controller's actions (port_pad.h) and three of its own.
enum { TOUCH_ACT_AUTO = 200, TOUCH_ACT_PAN, TOUCH_ACT_PANZOOM, TOUCH_ACT_TOOL };  // and the tools, one after another

enum { TOUCH_FEEL_HOLD, TOUCH_FEEL_TWICE, TOUCH_FEEL_MAP, TOUCH_FEEL_REACH, TOUCH_FEEL_SLIP, TOUCH_FEEL_ABOVE, TOUCH_FEELS };
struct PortTouchFeel {
  const char *pszId;
  float fLeast, fMost, fStep, fDefault;  // seconds, a factor for the map, millimetres
};
extern const PortTouchFeel kPortTouchFeels[TOUCH_FEELS];

struct PortTouchSet {
  int nWay = TOUCH_WAY_PAN;
  int anDoes[TOUCH_ROWS];
  float afFeel[TOUCH_FEELS];
  bool bAsk = true;   // a building waits for a yes where it is dropped
  bool bBuzz = true;  // the device buzzes as an order is given
  PortTouchSet();
  bool operator==(const PortTouchSet &o) const;
  bool operator!=(const PortTouchSet &o) const { return !(*this == o); }
};

// A way's own touches put in place of the set's; whether they are as the way has them.
void PortTouchWay(PortTouchSet *p, int nWay);
bool PortTouchIsWay(const PortTouchSet &s);
// The touches a way has, in the order Settings lists them, and what each can be set to.
std::vector<int> PortTouchRows(int nWay);
std::vector<int> PortTouchChoices(int nRow);
std::string PortTouchRowName(int nRow);
std::string PortTouchActName(int nAct);
std::string PortTouchActAbout(int nAct);
std::string PortTouchActId(int nAct);        // as the player's file has it
int PortTouchActBy(const std::string &id);  // and the action for one, -1 for none

const PortTouchSet &PortTouchNow(void);
void PortTouchLoad(void);
void PortTouchSave(const PortTouchSet &s);
// The layout for a screen: the player's own for one of its shape, or the ready-made one; and the
// player's, by shape, with the screens it has been on, the last of each shape (w 0 for none).
const PortTouchLayout &PortTouchLayoutNow(const PortTouchScreen &s);
void PortTouchLayoutSave(bool bSquare, const PortTouchLayout &l);
PortTouchScreen PortTouchScreenOf(bool bSquare);
void PortTouchScreenSeen(const PortTouchScreen &s);
unsigned PortTouchChanges(void);  // changes with either
// Setups the player has saved: a name, and the controls and layouts as text, which is also a code
// another player can add. Reading one checks it, so a made-up code changes nothing.
struct PortTouchSetup {
  std::string name, text;
  bool operator==(const PortTouchSetup &o) const { return name == o.name && text == o.text; }
};
const std::vector<PortTouchSetup> &PortTouchSetups(void);
void PortTouchSetupsSave(const std::vector<PortTouchSetup> &v);
std::string PortTouchCode(const PortTouchSetup &s);
bool PortTouchFromCode(const std::string &code, PortTouchSetup *p);
std::string PortTouchJson(const PortTouchSet &s);
bool PortTouchRead(const PortJson &j, PortTouchSet *p);

#endif
