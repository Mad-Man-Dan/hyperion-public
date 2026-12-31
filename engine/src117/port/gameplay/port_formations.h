// port_formations.h -- formations: a group sent to a point marches there
// in ranks and stands in a block at it, in place of every unit taking the same point.
//
// A game has them when its rules options carry HX_OPT_FORMATIONS: every new game by Hyperion's
// rules of more than 8 players, and a smaller one whose launch chose them (--formations on, the
// "formations" setting, HYPERION_FORMATIONS=1). The replay and the save hold the option, so a game plays
// back as it was played; a classic game never has them.
#pragma once


class CUnit;

// RulesForGame, for a new game: whether it is to have formations, and so Hyperion's rules.
bool FormationsChosenThisGame(void);
// The default a set-up starts from: --formations, HYPERION_FORMATIONS or the "formations" setting.
bool FormationsByDefault(void);
// A set-up's choice for the next single-player game of 8 or fewer players (1 on, 0 off), and a
// room's for its game over the network, the same on every seat (-1 clears it).
void FormationsChoose(int nOn);
void FormationsChooseNet(int nOn);
// Whether the game being played has them.
bool FormationsOn(void);
// After select_form_calc_offset, for a command of nOrder given to the selection at (nX, nY):
// each unit's slot of the block, for FormationsSlot, when the order is a move, an attack-move
// or a patrol (a right click on the ground is a move). Any other order, and a game without
// formations, keeps classic's points.
void FormationsPlan(int nX, int nY, int nOrder);
// In CUnit::sub_49C5A0: this unit's slot of the command being given, or false for none, which
// leaves classic's point. *pbFinal says the slot was laid out on ground the unit reaches, and
// needs no step back toward the point.
bool FormationsSlot(const CUnit *pUnit, int *pnX, int *pnY, bool *pbFinal);

class CFlingy;

// The pace: a formed group walks at its slowest unit's top speed. FormationsPlan holds each
// faster unit of the block to it while the unit's order is still the command's (a move, an
// attack-move or a patrol); arriving, fighting or another order frees it, and a later command
// to it sets it again or clears it. CFlingy::SetSpeed and ForceSpeed ask FormationsPaced when
// g_bFormationsPace says a unit of the game has had one.
extern bool g_bFormationsPace;
int FormationsPaced(const CFlingy *pFlingy, int nSpeed);
// A unit made has none (CUnit::sub_425710).
void FormationsUnitMade(int nUnit);
// The game's start, from RulesForGame: no paces, no flag.
void FormationsGameBegin(void);
// The state check's and the Hyperion save's (HXST): each unit's pace, NULL when the game has
// no formations.
const int *FormationsPaceTable(void);
// The same for each unit's place in its group (four ints a unit), NULL when the game has none.
const int *FormationsPaceRecords(void);
int FormationsSave(void *pFile);
// A formed group's one route, in a game with HX_OPT_FORMATION_WAY: after FormationsPlan, for a
// command to a point that is not queued (bMake), a region search from the ground block's
// middle unit to the point (again from its end past 50 regions), and from the point to each
// slot's region off it. While a unit's order is the command's and its move target its slot,
// its own region search from a region of the route (FormationsAreaChain, in sub_491300) is
// answered by the route from there to its slot's region, so the block walks one way and
// searches once. The routes and each unit's are game state: hashed (FormationsWayState), kept
// by snapshots, saved.
void FormationsRoute(bool bMake);
struct path_search_t;
bool FormationsAreaChain(path_search_t *pSearch);
const void *FormationsWayState(int nPart, size_t *pnBytes);
int FormationsLoad(void *pFile);
