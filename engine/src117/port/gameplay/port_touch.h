// port_touch.h -- a game played with fingers on the main screen (port_touch.cpp): a tap selects a
// unit or sends the ones selected, a drag moves the map, two fingers move and zoom it, and a few
// buttons beside the HUD do what a tap cannot. What a finger does on the HUD, in a dialog or in a
// menu stays the mouse's, which SDL makes of it.
#ifndef PORT_TOUCH_H
#define PORT_TOUCH_H

#include <string>
#include "port_touchlay.h"

union SDL_Event;

// SDL's finger events, and the mouse events it makes of them (port_winmsg.cpp). True: taken, and the
// mouse is not to have it.
bool PortTouchEvent(const SDL_Event &e);
// A step each time the window is pumped, bRest when the game's frame is not running on another
// thread; the gestures are carried out then.
void PortTouchStep(bool bRest);
// What a tap on one of the player's units posts: the unit's id, and 1 for all of its type.
enum { PORT_TOUCH_MSG = 0x8000 + 0x34A };
// Or an order of the card by its place, and a kind of the units chosen: its orders shown, or it alone.
// Or the building being placed built there, its first tile at a point of the window in wParam.
enum { PORT_TOUCH_ORDER = 2, PORT_TOUCH_KIND, PORT_TOUCH_KIND_ONLY, PORT_TOUCH_PLACE };
void PortTouchMsg(unsigned long long wParam, long long lParam);
// Whether the player's last word was a finger's: no pointer is drawn and the screen's edge does not
// scroll. A mouse's button or a controller ends it.
bool PortTouchOn(void);
void PortTouchOff(void);
// Whether the mouse's button, down or last down, is a finger; and how far a finger may slip and still
// tap, in the window's pixels.
bool PortTouchMouse(void);
float PortTouchSlop(void);
// The screen as a layout is laid on it; whether a game is played by touch on a device now, when its HUD
// is the player's touch layout; and that layout as a HUD design's file, written again as it changes.
PortTouchScreen PortTouchScreenNow(void);
bool PortTouchHudOn(void);
// The way a finger on the map is giving, a rally point's or a patrol's (port_ways.h), and where to in
// the window's pixels; PORT_WAY_NONE for none.
int PortTouchCarries(float *pfX, float *pfY);
std::string PortTouchHudFile(void);
// A design's text put in the data folder's cache under a name; the file's path, empty when it fails.
std::string PortTouchHudWrite(const char *pszName, const std::string &text);
// Whether a finger is down on the map or its buttons, or was a moment ago.
bool PortTouchBusy(void);

#endif
