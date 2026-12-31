// port_pad.h -- a controller in a game and in the menus (port_pad.cpp): what each button and stick
// does, as the player sets it, and the window's pointer moved and pressed by it.
#ifndef PORT_PAD_H
#define PORT_PAD_H

#include <string>
#include <vector>

// The buttons by where they are, whatever is printed on them, then the sticks.
enum {
  PAD_SOUTH, PAD_EAST, PAD_WEST, PAD_NORTH, PAD_UP, PAD_DOWN, PAD_LEFT, PAD_RIGHT, PAD_LB, PAD_RB, PAD_LT, PAD_RT,
  PAD_L3, PAD_R3, PAD_SELECT, PAD_START, PAD_BUTTONS
};
enum { PAD_LS, PAD_RS, PAD_STICKS };
enum { PAD_PRESS, PAD_HOLD, PAD_TWICE, PAD_HOWS };
enum { PAD_STICK_NONE, PAD_STICK_POINTER, PAD_STICK_AIM, PAD_STICK_MAP, PAD_STICK_USES };
enum { PAD_SCHEME_ONEJOB, PAD_SCHEME_PANEL, PAD_SCHEME_MOUSE, PAD_SCHEMES };

// What a button can do. The groups go 1 to 9, then 0.
enum {
  PAD_ACT_NONE,
  PAD_ACT_CHOOSE,
  PAD_ACT_ADDONE,
  PAD_ACT_TYPE,
  PAD_ACT_BOX,
  PAD_ACT_SWEEP,
  PAD_ACT_ARMY,
  PAD_ACT_SCREEN,
  PAD_ACT_IDLE,
  PAD_ACT_KIND,
  PAD_ACT_CLEAR,
  PAD_ACT_ORDER,
  PAD_ACT_MOVE,
  PAD_ACT_ATTACK,
  PAD_ACT_ATTACKBOX,
  PAD_ACT_WHEEL,
  PAD_ACT_STOP,
  PAD_ACT_STAND,
  PAD_ACT_PATROL,
  PAD_ACT_ABILITY,
  PAD_ACT_QUEUE,
  PAD_ACT_CARDPREV,
  PAD_ACT_CARDNEXT,
  PAD_ACT_CARDUP,
  PAD_ACT_CARDDOWN,
  PAD_ACT_CARDGIVE,
  PAD_ACT_CANCEL,
  PAD_ACT_CLOSER,
  PAD_ACT_FURTHER,
  PAD_ACT_LOOK,
  PAD_ACT_BASE,
  PAD_ACT_ALERT,
  PAD_ACT_GROUP,
  PAD_ACT_SET = PAD_ACT_GROUP + 10,
  PAD_ACT_MENU = PAD_ACT_SET + 10,
  PAD_ACT_HELP,
  PAD_ACT_TERRAIN,
  PAD_ACT_VIEW,
  PAD_ACT_LOWNEXT,  // the lower screen's pages (hud/port_low.h)
  PAD_ACT_LOWPREV,
  PAD_ACT_CHAT,
  PAD_ACTS
};

struct PortPadRule {
  int nButton, nHow;
  int nWith;  // another button held with it, or -1
  int nAct;
  bool operator==(const PortPadRule &o) const {
    return nButton == o.nButton && nHow == o.nHow && nWith == o.nWith && nAct == o.nAct;
  }
};

enum { PAD_FEEL_HOLD, PAD_FEEL_TWICE, PAD_FEEL_MAP, PAD_FEEL_POINTER, PAD_FEEL_DEAD, PAD_FEEL_PULL, PAD_FEELS };
enum { PAD_NAMES_AUTO, PAD_NAMES_XBOX, PAD_NAMES_NINTENDO, PAD_NAMES_PLAYSTATION, PAD_NAMES };

struct PortPadScheme {
  int nReady = PAD_SCHEME_ONEJOB;  // the ready-made one it began as
  std::vector<PortPadRule> rules;
  int anStick[PAD_STICKS] = {PAD_STICK_POINTER, PAD_STICK_MAP};
  float afFeel[PAD_FEELS];
  int nNames = PAD_NAMES_AUTO;
  bool operator==(const PortPadScheme &o) const;
  bool operator!=(const PortPadScheme &o) const { return !(*this == o); }
};

// What the buttons do in the menus, each by the letter on it, so the A is the A on any controller;
// off, a controller there only points and clicks. Kept beside the scheme and not in it.
enum {
  PAD_MENU_PRESS, PAD_MENU_BACK, PAD_MENU_MAIN, PAD_MENU_SECOND, PAD_MENU_TABBEFORE, PAD_MENU_TABAFTER,
  PAD_MENU_PAGEBEFORE, PAD_MENU_PAGEAFTER, PAD_MENU_PROFILE, PAD_MENU_MENU, PAD_MENUS
};
struct PortPadMenus {
  bool bOn = true;
  int anButton[PAD_MENUS] = {PAD_SOUTH, PAD_EAST, PAD_WEST, PAD_NORTH, PAD_LB, PAD_RB, PAD_LT, PAD_RT, PAD_SELECT, PAD_START};
  bool operator==(const PortPadMenus &o) const;
};
const PortPadMenus &PortPadMenusNow(void);
void PortPadMenusSet(const PortPadMenus &m);
// The menus know each of the ten by the button it begins on: the one that has its work now.
int PortPadMenuButton(int nButton);

PortPadScheme PortPadReady(int nScheme);
const PortPadScheme &PortPadNow(void);
// Read from the player's profile; set, which saves it there and is used at once.
void PortPadLoad(void);
void PortPadSet(const PortPadScheme &s);
// The one the buttons go by. With a lower screen in use one of them turns its page: Select, where the
// player has given the pages no button, which lists the controls while it is held. Without one, bOn
// false, Select's press lists them again.
const PortPadScheme &PortPadWorn(void);
PortPadScheme PortPadTurning(const PortPadScheme &s, bool bOn = true);
// The rule for a button pressed one way with another held (-1 none), or -1.
int PortPadRuleOf(const PortPadScheme &s, int nButton, int nHow, int nWith);

// An action's name and what it does, in the menus' language.
std::string PortPadActName(int nAct);
std::string PortPadActAbout(int nAct);
// An action as the player's file has it, and the action for one, -1 for none.
// How an action goes: at once, at a place, from one to another, or on while held.
enum { PAD_KIND_NOW, PAD_KIND_POINT, PAD_KIND_DRAG, PAD_KIND_HELD };
int PortPadActKind(int nAct);
std::string PortPadActId(int nAct);
int PortPadActBy(const std::string &id);
// A button's name as the controller has it: "A", "Cross", "Left stick click".
std::string PortPadButtonName(const PortPadScheme &s, int nButton);
// Whose names those are, by the setting or the controller: PAD_NAMES_XBOX or one after it.
int PortPadMake(void);
// The place a button stands at on the controller: PAD_SOUTH the bottom one, and so on.
int PortPadPlace(const PortPadScheme &s, int nButton);
// The button whose letter it has, for its picture: PAD_SOUTH the A on any controller.
int PortPadLetter(int nButton);
// A feel's range and step.
struct PortPadFeel {
  const char *pszId;
  float fLeast, fMost, fStep, fDefault;
};
extern const PortPadFeel kPortPadFeels[PAD_FEELS];

// Whether a controller is connected, and its own name ("" for none).
bool PortPadConnected(void);
std::string PortPadDevice(void);
// The buttons down now, a bit each, for Settings to show the row of the one pressed.
unsigned PortPadButtonsDown(void);

// The window's side (port_winmsg.cpp): SDL's controller events, a step each time the window is
// pumped, bRest when the game's frame is not running on another thread, and the messages the
// steps post, done in their order with the rest.
union SDL_Event;
enum { PORT_PAD_MSG = 0x8000 + 0x348 };
// An action done at a point of the window, for what is not a controller (port_touch.cpp).
enum { PAD_POST_DO, PAD_POST_BEGIN, PAD_POST_END };  // at once, or what goes on from one to the other
void PortPadPost(int nAct, float fX, float fY, int nWhen = PAD_POST_DO);
// The wheel of orders by a finger: opened where it is held, the order it slides to, and its letting go.
// With none under it the wheel stays, and the next finger picks one or, beside them, closes it.
enum { PAD_RING_OPEN, PAD_RING_AIM, PAD_RING_END };
void PortPadRingTouch(int nWhat, float fX, float fY);
void PortPadEvent(const SDL_Event &e);
void PortPadStep(bool bRest);
void PortPadMsg(void *hWnd, unsigned long long wParam, long long lParam);
// Whether a stick or button is in use, so a wait for the window's messages stays short.
bool PortPadBusy(void);

// The map's movement by a stick since the last call, in map pixels; fZoom a screen pixel's. False
// when no stick moves it.
bool PortPadPan(double fZoom, int *pnX, int *pnY);

// What the overlay shows (port_padview.cpp).
struct PortPadView {
  bool bRing = false;      // the wheel of orders is open
  float fRingX = 0, fRingY = 0;  // in the window's pixels
  int nPick = -1;          // the card's place under the stick
  int nGive = -1;          // the button that gives it
  bool bTouch = false;     // a finger has the wheel
  bool bHelp = false;
  int nLight = -1;         // the card's place lit, -1 none
  bool bSweep = false;
  float fX = 0, fY = 0;    // the pointer
  std::string say;
  unsigned long long nSayUntil = 0;
};
const PortPadView &PortPadShown(void);
void PortPadLightKeep(void);
#define PORT_PAD_RING 0.15f   // the wheel's middle to its orders, of the window's height
#define PORT_PAD_RING_ROOM 0.26f  // how near an edge its middle comes
#define PORT_PAD_SWEEP 0.03f  // a sweep's reach, of the window's height
// The wheel's places: the card's place at each direction, -1 none, and how many are round it (8,
// up first and on to the right, or 9 when the card is full). aCard takes the card it shows.
struct PortHudButton;
int PortPadRing(int anPlace[9], PortHudButton aCard[9]);

#endif
