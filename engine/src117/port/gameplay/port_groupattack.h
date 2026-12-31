// port_groupattack.h -- the group attack: a box dragged with the right
// button, and the selected units attack what was in it and nothing else while any of it lives.
//
// A game has it when its rules options carry HX_OPT_GROUP_ATTACK, which every new game by
// Hyperion's rules records; whether the player's mouse draws the box is the "groupAttack"
// setting (usel.cpp). The command names the enemies and not the box, so every machine attacks
// the same ones. Each unit takes the target that suits it, and the next when that one dies.
#pragma once

#include <stddef.h>

class CUnit;
struct net_cmd_grouptarget_t;

// The "groupAttack" setting, off unless set; a new single-player game with it on plays by
// Hyperion's rules.
bool GroupAttackWanted(void);
void GroupAttackWantedSet(bool bOn);
// The next press of the right button draws the box whatever the setting says: a finger's
// (port_touch.cpp). And, for that press, whether it draws one.
void GroupAttackPress(void);
bool GroupAttackDraws(void);
// Whether the game being played has it.
bool GroupAttackOn(void);
// The game's start, from RulesForGame: nobody has targets.
void GroupAttackGameBegin(void);

// Sends the selection at the units given, up to 255, (nX, nY) the box's centre.
void send_net_cmd_GroupAttack(int nCount, CUnit **ppUnits, int nX, int nY, int nQueued);
void recv_net_cmd_GroupAttack(const net_cmd_grouptarget_t *pCmd);
// Before a command is carried out: one that orders the selection about, not queued, ends its
// units' group attack.
void GroupAttackCommand(const unsigned char *pCmd, int nLeft);
// Each game frame before the units move: a unit whose target is gone is given its next.
void GroupAttackFrame(void);
// In CUnit::sub_420770: the unit's target is gone and GroupAttackFrame gives it the next, so
// its attack order waits a frame. Reads only, as the units may be walked on several threads.
extern int g_nGroupAttackers;
bool GroupAttackHolds(const CUnit *pUnit);

// The state's parts for the state check, NULL past the last or when there is none; and the
// Hyperion save's (HXST).
const void *GroupAttackState(int nPart, size_t *pnBytes);
int GroupAttackSave(void *pFile);
int GroupAttackLoad(void *pFile);
