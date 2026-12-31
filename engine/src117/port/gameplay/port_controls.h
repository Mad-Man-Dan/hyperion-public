// port_controls.h -- the controls of a game as the player sets them: which key does what, the
// command card's keys and the map on W A S D (port_controls.cpp).
#ifndef PORT_CONTROLS_H
#define PORT_CONTROLS_H

#include <map>
#include <string>
#include <vector>

// What a key can do. The groups' ten go 1 to 9, then 0.
enum {
  PORT_ACT_UP,  // the map
  PORT_ACT_LEFT,
  PORT_ACT_DOWN,
  PORT_ACT_RIGHT,
  PORT_ACT_LOOK,   // at the selected units
  PORT_ACT_ALERT,  // at the last alert
  PORT_ACT_CLOSER,
  PORT_ACT_FURTHER,
  PORT_ACT_ZOOM_RESET,
  PORT_ACT_ZOOM_FIT,
  PORT_ACT_FOLLOW,
  PORT_ACT_TV,
  PORT_ACT_ARMY,  // selecting
  PORT_ACT_SCREEN,
  PORT_ACT_IDLE,
  PORT_ACT_KIND,
  PORT_ACT_GROUP,
  PORT_ACT_SET = PORT_ACT_GROUP + 10,
  PORT_ACT_ADD = PORT_ACT_SET + 10,
  PORT_ACT_CENTRE = PORT_ACT_ADD + 10,
  PORT_ACT_CHAT = PORT_ACT_CENTRE + 10,  // the rest
  PORT_ACT_MENU,
  PORT_ACT_HELP,
  PORT_ACT_TERRAIN,
  PORT_ACT_VIEW,
  PORT_ACT_ART,
  PORT_ACT_DEBUG,
  PORT_ACT_OPTIONS,
  PORT_ACT_SAVE,
  PORT_ACT_LOAD,
  PORT_ACT_MESSAGES,
  PORT_ACT_QUIT_MISSION,
  PORT_ACT_QUIT,
  PORT_ACT_MUSIC,
  PORT_ACT_SOUND,
  PORT_ACT_FASTER,
  PORT_ACT_SLOWER,
  PORT_ACT_PLACE,
  PORT_ACT_PLACE_SET = PORT_ACT_PLACE + 3,
  PORT_ACTS = PORT_ACT_PLACE_SET + 3
};

// The command card's keys: each command's letter in the game's language, or by a button's place,
// Q W E / A S D / Z X C or R T Y / F G H / V B N, which leaves W A S D to the map.
enum { PORT_CARD_LETTERS, PORT_CARD_GRID, PORT_CARD_RIGHT };

enum { PORT_SCHEME_CLASSIC, PORT_SCHEME_GRID, PORT_SCHEME_WASD, PORT_SCHEMES };

// A scheme. A key is a virtual key with PORT_KEY_CTRL, _SHIFT and _ALT or'ed in (port_keys.h),
// and one action at most has it.
struct PortControls {
  int nScheme = PORT_SCHEME_CLASSIC;  // the ready-made one it began as
  int nLayout = PORT_CARD_LETTERS;
  bool bFast = false;  // Shift moves the map faster
  std::vector<unsigned> keys[PORT_ACTS];
  std::map<unsigned, char> card;  // a command's own key, lower case, by its stat_txt string
  bool operator==(const PortControls &o) const;
  bool operator!=(const PortControls &o) const { return !(*this == o); }
};

PortControls PortControlsReady(int nScheme);
const PortControls &PortControlsNow(void);
// Read from the player's profile; set, which saves it there and is used at once.
void PortControlsLoad(void);
void PortControlsSet(const PortControls &c);

// The action that has a key, or -1.
int PortControlsOf(const PortControls &c, unsigned nKey);
// An action's name and what it does, in the menus' language, and whether Settings shows it.
std::string PortActName(int nAct);
std::string PortActAbout(int nAct);
bool PortActShown(int nAct);
// Whether W, A, S and D move the map; set, *pLost gets the actions that lost one of them.
bool PortControlsWasd(const PortControls &c);
void PortControlsWasdSet(PortControls *p, bool bOn, std::vector<int> *pLost);
// The layout in use: the grid gives way to R T Y while keys of its own move the map.
int PortControlsLayout(const PortControls &c);

// Every unit's command card as it stands, for the keys' clashes and for Settings.
struct PortCardButton {
  int nSlot;       // 1 to 9
  unsigned nStr;   // its stat_txt string
  char cOwn;       // the key the string has
  int nCommand;    // PortCommands: strings that are one command to a player
};
struct PortCard {
  int nId;
  std::vector<PortCardButton> buttons;
};
struct PortCommand {
  std::string name;
  std::vector<unsigned> strs;
};
const std::vector<PortCard> &PortCards(void);
const std::vector<PortCommand> &PortCommands(void);
void PortCardsRead(void);
std::string PortStatText(unsigned nStr);

// A scheme's keys on the cards: a command whose letter moves the map gets another, one no other
// command has on any card with it. bReplay for a replay's card, which goes by the letters.
struct PortCardKeys {
  int nLayout = PORT_CARD_LETTERS;
  std::map<unsigned, char> own, moved;
  void Make(const PortControls &c, bool bReplay);
  char Key(unsigned nStr, int nSlot, char cOwn) const;
};
const PortCardKeys &PortCardKeysNow(void);
// A letter for a command that none of its cards has given to another, or 0.
char PortCardFreeKey(const PortControls &c, const PortCardKeys &keys, int nCommand);

// A window message of a game, before classic's own keys: true when one of the player's keys took
// it, with the character it types. bFree: no message is being typed and no dialog is open.
bool PortControlsMsg(void *hWnd, unsigned uMsg, unsigned long long wParam, long long lParam, bool bFree);
// An action done as its key does it, for a controller's buttons (port_pad.cpp).
void PortControlsDo(void *hWnd, int nAct);
// Which way the player's own keys move the map, by the keys down now; and whether faster.
void PortControlsScroll(int *pnX, int *pnY);
bool PortControlsFast(void);
// A key's name in the menus' language: "Ctrl+Tab".
std::string PortKeyName(unsigned nKey);

#endif
