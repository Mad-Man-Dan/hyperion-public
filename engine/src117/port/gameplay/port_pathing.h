// port_pathing.h -- the Pathing option: Classic, classic's pathfinder, or Hyperion, a pathfinder
// of Hyperion's own for large games (docs/overhaul/README.md, "Paths").
//
// A game has Hyperion's when its rules options carry HX_OPT_PATHING: a new game whose set-up or
// room chose it, or, with no choice made, by default. The default is classic's, and Hyperion's in a
// game past classic's limits (more than 8 players, or a map past 256 tiles a side), which needs it to
// step its units on every core, and in every new game by Hyperion's rules where the "pathing" setting
// says hyperion. A campaign's mission has classic's; --pathing and HYPERION_PATHING go before the
// setting. The replay and the save hold the option, so a game plays back as it was played; a classic
// game never has it.
#pragma once

// RulesForGame, for a new game: whether it is to have Hyperion's pathing, and so Hyperion's rules.
bool PathingChosenThisGame(void);
// The default: --pathing, HYPERION_PATHING, else Hyperion's for a game past classic's limits (bLarge),
// and for a smaller one by Hyperion's rules where the "pathing" setting says hyperion.
bool PathingByDefault(bool bLarge);
// A set-up's choice for the next single-player game (1 Hyperion's, 0 classic's), and a room's
// for its game over the network, the same on every seat (-1 clears it).
void PathingChoose(int nHyperion);
void PathingChooseNet(int nHyperion);
// Whether the game being played has it.
bool PathingHyperion(void);

// Lanes (HX_OPT_LANES). Classic walks a unit to the middle of the region two on along its
// way, then to the middle two further, until its target is three regions off. Over open
// ground the regions are a grid, a way across it is steps straight and steps diagonal in any
// order, and each unit's search orders them its own way: of two units side by side one walks
// down while the other walks across it, and each stops for the other. Across a map of 1,024
// tiles an army of 1,250 walked at 55 to 70% of its units' speed, a sixth of them standing at
// any time, where its flyers kept theirs. With lanes a unit whose target lies in a straight
// line over the ground of its own area walks that line: its way is the regions the line
// crosses (sub_491210) and its waypoint a point of the line further on (LocalPathAdvance), so
// units with targets side by side walk side by side. Where the line is not clear, or the
// target nearer than a waypoint is set, the unit walks as classic does. The waypoint is not
// the target itself: a unit stopped by another on its way to its target takes that as having
// arrived, and with the target for a waypoint a third of an army gave its order up on the way.
// RulesForGame, for a new game: as HYPERION_LANES says (1 or 0) in any game with Hyperion's
// pathing; else as --pathing says, "lanes" for cells with lanes and "cells" for cells alone;
// else a game that walks in cells has them.
bool PathingLanesChosenThisGame(void);
// Crowds (HX_OPT_CROWDS). A unit that finds itself standing on another looks for a free place
// beside it and steps there; when the other is moving off, or no place is free, it stays, and
// classic then starts its walk to its target again: a search over the regions and one round
// the units by it, for a path the next frame's step drops because the unit still stands on
// another. In an army packed solid one such unit sets off those round it, and of 90,000 units
// 11,000 searched every frame for a path none of them walked. With crowds the unit that stays
// waits where it is and looks again the next frame, as classic's does, without the path.
// RulesForGame, for a new game: as HYPERION_CROWDS says (1 or 0) in any game with Hyperion's
// pathing; else a game that walks in cells has it.
bool PathingCrowdsChosenThisGame(void);
// Whether the game being played has it.
bool PathingCrowds(void);
// Whether the game being played has them.
bool PathingLanes(void);
// Whether a straight walk from (x0, y0) to (x1, y1) is clear: every 16 pixels of its first
// 2,048, and 12 pixels to either side there, and every 32 of the rest, is ground of the area
// the walk starts in. With pRegions, the
// regions it crosses in order, the first 50 of them, and *pnRegions how many there are. It
// reads the map's regions alone, which no walk changes.
bool PathingLaneClear(int x0, int y0, int x1, int y1, short *pRegions, int *pnRegions);
// A unit's waypoint on a clear straight walk from (x0, y0) to its target (x1, y1): the point
// of the walk 1,536 pixels on along its longer axis. False where the walk is not clear or the
// target is nearer than that.
bool PathingLaneWay(int x0, int y0, int x1, int y1, int *pnX, int *pnY);

class CUnit;

// LocalPathSearch's budget for pUnit's local search, of entries and of the queue, given the map's
// (g_epLocalNodes, g_epLocalQueue). With Hyperion's pathing a search for a way round a
// collision (the path states 0x13, 0x17 and 0x18) gets a small one: it needs a way round the
// unit in front, and the search already ends on its best step when the budget runs out, from
// which the unit's next waypoint searches again. Classic's pathing keeps the map's.
int PathingLocalNodes(const CUnit *pUnit, int nMap);
int PathingLocalQueue(const CUnit *pUnit, int nMap);
