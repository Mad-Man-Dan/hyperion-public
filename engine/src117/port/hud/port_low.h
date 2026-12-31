// port_low.h -- what a device's second screen shows during a game (port_low.cpp): the orders, the map,
// the army, the buildings and the income, in one of three layouts, under the player's thumbs, while
// the upper screen keeps the battle. Its plates are HUD designs (engine/huds/low-*.json, made by
// tools/hud/export_low.mjs) and what stands in them is drawn over them. Presentation only: a touch
// ends in the handler a click on the console or a key calls.
#ifndef PORT_LOW_H
#define PORT_LOW_H

// The layouts: one page at a time; the map and the orders with a strip that changes; one large
// window and three small ones, which trade places.
enum { LOW_PAGES, LOW_CONSOLE, LOW_TRADE, LOW_VIEWS };

struct PortLowOptions {
  bool bOn = true;
  int nView = LOW_CONSOLE;
  bool bWheel = false;   // the orders round a wheel, or three by three
  int nFollow = -1;      // the orders come up as units are chosen: 0 no, 1 yes, -1 as the layout has it
};
const PortLowOptions &PortLowNow(void);
void PortLowSet(const PortLowOptions &o);
// Worn at once and not saved: Settings over a game, until Accept or Cancel.
void PortLowTry(const PortLowOptions &o);
bool PortLowFollows(const PortLowOptions &o);

// Whether a game wears it: there is a second screen, it is on, the GPU draws and the game is played,
// not watched. The upper screen then wears low-top.json, whatever design is chosen (port_hud.cpp).
bool PortLowInUse(void);
// The menus' own part of their layout for it (front/port_frontdevice.h), shown instead while they
// give one: NULL when they are gone. A touch then goes to them (PortFrontLowTouch).
struct UiPrim;
void PortLowMenus(const UiPrim *pPrims, int nPrims);
// For the plates' bindings: the page that is up (low.page) and whether the map is not below (low.map).
int PortLowPage(void);
bool PortLowMapAbove(void);
// The next page, or with -1 the one before: a controller's button.
void PortLowTurn(int nStep);

// The game's side: a game begins, and after each of its frames.
void PortLowGameReset(void);
void PortLowGameFrame(void);

// The window's side: a step each time it is pumped, and what the steps post.
enum { PORT_LOW_MSG = 0x8000 + 0x349 };
void PortLowStep(void);
void PortLowMsg(void *hWnd, unsigned long long wParam, long long lParam);

#endif
