// port_front_mutators.h -- the skirmish set-up's Mutators tab, and the word on the mutators at
// the Game Options tab's foot (the mutators themselves are
// ../gameplay/port_mutators.h).
//
// The tab is a list of the mutators by group and, beside it, the briefing of one: what it does
// in a sentence, a still picture of Classic beside this game in the game's wireframes, its
// choices as chips, and what the choice does. Pointing at a row briefs it until the pointer
// leaves the list; pointing at a chip shows that choice in the picture and the line before it is
// taken. A choice harder than Classic is marked in a dark red where any other is Hyperion's gold.
#pragma once
#include <string>

#include "../gameplay/port_session.h"  // MutatorSet
#include "port_ui.h"                  // UiColor

namespace FrontKit {

struct MapPicture;

// What the tab reads from the set-up: the set, whether this player chooses it (a guest sees the
// host's), the map, the game's speed's name, and whether the map's own start units stand in for
// the start workers (Use Map Settings).
struct MutatorsSetUp {
  MutatorSet *pSet;
  bool bMine;
  const MapPicture *pMap;
  const char *pszMapTitle;
  const char *pszSpeed;
  bool bMapUnits;
};

// The tabs over the set-up's right column at x, y, w wide in SC2's units: Game Options (O),
// the game mode's own where one is named (M), and Mutators (U), which counts the mutators on,
// with what is on in a word at the strip's right. The tab clicked, 0 the options, 1 the mutators
// or 2 the mode, or -1. pszFirst and pszFirstTip name the first tab another way (the benchmark's
// options); pszMode is the mode's own name, NULL or "" for a set-up with no mode, with the mod it
// comes from in pszModeTag and the settings off the mode's own in nModeChanged, which its tab
// counts.
int MutatorsViewTabs(float x, float y, float w, int nView, const MutatorSet &m, const char *pszFirst = NULL,
                     const char *pszFirstTip = NULL, const char *pszMode = NULL, const char *pszModeTag = NULL,
                     int nModeChanged = 0);
// The Mutators tab's box at x, y, w by h; true when the set changed.
bool MutatorsTab(float x, float y, float w, float h, const MutatorsSetUp &s);
// The same on a device's second screen (port_frontdevice.h's LowPane), all of them at once, the one
// chosen with its choices as buttons: true when the set changed. The controller has it while
// LowFocused: LB and RB step the presets, LT and RT the chosen one's choices.
bool MutatorsLow(const MutatorsSetUp &s);
// The same on a device's screen near square, on a FullPanel w by h: larger rows and choices, and a
// smaller picture.
bool MutatorsSquare(float w, float h, const MutatorsSetUp &s);
// What is on, in a word: "None on", a preset's name, or how many.
std::string MutatorsWord(const MutatorSet &m);
// The Game Options tab's word on them, at the options' foot (laid out in the open box, as wide
// as it): which are on, and the way to them. True when its button asks for the Mutators tab.
bool MutatorsSummary(const MutatorsSetUp &s);
// The tab's keys while it is up: Up and Down through the list, Left and Right through the
// chosen one's choices. True when it took one; *pbChanged when the set changed.
bool MutatorsTabKeys(const MutatorsSetUp &s, bool *pbChanged);
// Brief the nAt-th in the list, in Up and Down's order (a check without a person).
void MutatorsTabBrief(int nAt);

// The tab's art for the menus' other pages, in a square: a unit's wireframe by its type, a command
// icon by its frame, or a resource's (minerals, gas, supply). False for one the sheet does not have.
enum { MENUS_ART_WIRE, MENUS_ART_ICON, MENUS_ART_RESOURCE };
bool MenusArt(int nWhat, int n, float x, float y, float fSide, UiColor c);

}  // namespace FrontKit
