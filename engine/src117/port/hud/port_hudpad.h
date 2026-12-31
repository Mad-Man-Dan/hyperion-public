// port_hudpad.h -- what a controller (port_pad.cpp) asks of the HUD and the units, past the presses
// the HUD's own buttons make (port_hudstate.h).
#pragma once

#include <string>
#include <vector>
#include "../front/port_ui.h"  // UiColor
#include "port_hudstate.h"

// The command card's buttons alone; whether it shows a builder's
// page of buildings, which its last button leaves; the place of the button with a string, or -1;
// a button's text without its colours, its first line.
void PortHudCard(PortHudButton aCard[9]);
bool PortHudCardIsPage(void);
int PortHudCardPlace(unsigned int nStr);
std::string PortHudPlain(const char *psz);
// A unit type's name without its race ("Marine"), and a button's own short name: the unit's it makes.
std::string PortHudUnitName(int nType);
std::string PortHudCardName(const PortHudButton &b);
// What a grey button cannot do yet for want of: its name, and classic's reason line by line. False for
// one that can be pressed, or that has none.
bool PortHudNeeds(const PortHudButton &b, std::string *pTitle, std::vector<std::string> *pLines);
// Whether the player's own units, which can be ordered about, are selected; nothing selected; the
// view at the player's town hall, the next one each time.
bool PortHudOwnUnits(void);
void PortHudSelectNone(void);
// Whether a unit is of the player's army, as the army button counts it.
bool PortHudIsArmy(CUnit *pUnit);
// The units a player lost and killed, and what they cost (port_hudstats.cpp).
void PortHudLosses(int nPlayer, int *pnLost, int *pnLostWorth, int *pnKilled, int *pnKilledWorth);
bool PortHudLookAtBase(void);
// At a point of the window: the unit nearest to it that the player sees, buildings left out, within
// fReach pixels; and the player's units there added to a sweep's, bStart its first, with bAdd to
// the selection.
bool PortHudUnitNear(float fX, float fY, float fReach, float *pfX, float *pfY);
void PortHudSweep(float fX, float fY, float fReach, bool bStart, bool bAdd);
// What a finger at a point of the window means, within fReach pixels: one of the player's own units
// or buildings, another's or a resource, or nothing; where its middle is; and whether the selected
// are sent into it rather than it being selected: workers into the gas building, and units into a
// bunker or a transport with room for one of them.
enum { PORT_HUD_NOBODY, PORT_HUD_OWN, PORT_HUD_OTHER };
struct PortHudTarget {
  int nWho = PORT_HUD_NOBODY;
  bool bInto = false;
  float fX = 0, fY = 0;
  unsigned nId = 0;
};
// A place of the map, in its pixels, in the window's.
void PortHudFromMap(float fMapX, float fMapY, float *pfX, float *pfY);
PortHudTarget PortHudTouched(float fX, float fY, float fReach);
// The unit with an id selected as a click does, alone or with all of its type on the screen.
void PortHudSelectId(unsigned nId, bool bAllOfType);
// Whether what is selected of the player's own goes where it is sent: units, and a building that has
// lifted off. A building that stands would take the place for its rally point.
bool PortHudCanGo(void);
// Where the command card's button at a place is drawn, in the game's pixels: left, top, right,
// bottom (port_hudinput.cpp).
bool PortHudCardRect(int nPlace, float out[4]);
// A command's icon, cmdicons.grp's by its number, in a square, through the console's colours
// (port_hudstats.cpp).
bool PortHudIcon(int nIcon, float x, float y, float fSide, UiColor c);
// A cost's icon as the tooltip has it, game\icons.grp's: 0 minerals, 1 gas, 2 supply, 3 energy, and
// whose race's. A row of a button's prices without its supply, centred on x, y, its figures fSize
// high and no wider than fMost: c, or cShort for what the player has too little of. False for a
// button with no price.
bool PortHudCostIcon(int nCost, int nRace, float x, float y, float fSide, float fAlpha);
bool PortHudPriced(const PortHudButton &b);
void PortHudPrices(const PortHudButton &b, float x, float y, float fSize, float fMost, UiColor c, UiColor cShort);
// A colour of the design worn now, by its palette's name, or 0xRRGGBB where it has none (port_hud.cpp).
UiColor PortHudDress(const char *pszName, unsigned nElse);
