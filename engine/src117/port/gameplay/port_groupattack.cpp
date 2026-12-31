// port_groupattack.cpp -- the group attack (port_groupattack.h).
//
// A command makes a list of targets and every unit it is given to holds the list. The state is
// the lists in use and a record for each unit that holds one, in the order they came, and all
// of it is integer arithmetic on the game's state, so every machine chooses alike.
#include <windows.h>
#include <string.h>

#include <vector>

#include "port_groupattack.h"
#include "../platform/port_settings.h"   // PortSettingNumber
#include "../replays/port_snap.h"        // PORT_SNAP_KEEP
#include "../../h/hxrules.h"             // HX_OPT_GROUP_ATTACK
#include "../../h/poollimits.h"          // POOL_UNITS_STORE, g_pools
#include "../../h/typelimits.h"          // WEAPON_NONE
#include "../../h/selectlimits.h"        // SELECTION_WIDE
#include "../../h/CUnit.h"
#include "../../h/CSprite.h"
#include "../../h/COrder.h"
#include "../../h/damage.h"              // compute_damage_from_types
#include "../../h/net_cmds.h"            // select_get_first, select_target, netmgr_queue_cmd
#include "../../h/select.h"              // AllowedErr
#include "../../h/statbtn.h"             // OrderAllowed
#include "../../h/saveload.h"            // compress, decompress
#include "../gameplay/port_formations.h" // FormationsPlan
#include "../../gen/globals117.h"

namespace {

const int kTargets = SELECTION_WIDE;  // the most units one box names
const int kLists = 512;               // the most lists at once; past it a box attack-moves
const int kHumans = 64;
const int kTriesMost = 4;             // targets a unit may fail to reach before it gives up

const int kOrderAttack = 0x08, kOrderAttackMove = 0x0E;
const DWORD kFlagBuilding = 0x1, kFlagWorker = 0x8, kFlagTurret = 0x10, kFlagSpells = 0x200000;

struct TargetList {
  int nHeld;    // the records that hold it, and one while its command is still arriving
  int nCount;
  int nX, nY;   // the box's centre
  DWORD adwUnit[kTargets];  // ids, 0 for one that is dead
  int anDealt[kTargets];    // the damage of one volley of all the units on it, in 256ths
};
TargetList g_lists[kLists];
PORT_SNAP_KEEP(g_lists);

struct Attacker {
  DWORD dwUnit;
  int nPlayer;
  int nList;    // one-based, 0 for none
  int nTarget;  // its place in the list
  int nShare;   // what this unit added to the target's anDealt
  int nTries;
  int nNext;    // the list a queued box gave it, one-based
  DWORD dwNextTarget;
};
Attacker g_attackers[POOL_UNITS_STORE];
PORT_SNAP_KEEP_POOL(g_attackers, g_pools.units);
int g_attackerOf[POOL_UNITS_STORE];  // a unit's record, one-based; checked against its id
PORT_SNAP_KEEP_POOL(g_attackerOf, g_pools.units);

struct Head {
  int nListsUsed;        // the lists past it are free
  int anOpen[kHumans];   // a player's command still arriving, one-based
};
Head g_head;
PORT_SNAP_KEEP(g_head);
bool g_bReindex;  // a save was read: g_attackerOf is to be made again

int g_nWanted = -1;

int IndexOf(const CUnit *p) {
  return static_cast<int>(p - CUnit::Head());
}

int ListMake() {
  for (int i = 0; i < kLists; i++)
    if (g_lists[i].nHeld == 0) {
      memset(&g_lists[i], 0, sizeof g_lists[i]);
      g_lists[i].nHeld = 1;
      if (g_head.nListsUsed <= i)
        g_head.nListsUsed = i + 1;
      return i + 1;
    }
  return 0;
}

void ListLetGo(int nList) {
  if (nList == 0 || --g_lists[nList - 1].nHeld > 0)
    return;
  memset(&g_lists[nList - 1], 0, sizeof g_lists[0]);
  while (g_head.nListsUsed > 0 && g_lists[g_head.nListsUsed - 1].nHeld == 0)
    g_head.nListsUsed--;
}

Attacker *RecordOf(const CUnit *pUnit) {
  const int nUnit = IndexOf(pUnit);
  if (nUnit < 0 || nUnit >= g_pools.units)
    return NULL;
  const int n = g_attackerOf[nUnit];
  if (n <= 0 || n > g_nGroupAttackers)
    return NULL;
  Attacker *a = &g_attackers[n - 1];
  return a->dwUnit == static_cast<DWORD>(const_cast<CUnit *>(pUnit)->GetUnitID()) ? a : NULL;
}

Attacker *RecordMake(CUnit *pUnit) {
  if (Attacker *a = RecordOf(pUnit))
    return a;
  if (g_nGroupAttackers >= g_pools.units)
    return NULL;
  Attacker *a = &g_attackers[g_nGroupAttackers++];
  memset(a, 0, sizeof *a);
  a->dwUnit = static_cast<DWORD>(pUnit->GetUnitID());
  a->nPlayer = pUnit->bPlayer;
  g_attackerOf[IndexOf(pUnit)] = g_nGroupAttackers;
  return a;
}

// The unit's list let go, a queued one kept.
void Leave(Attacker *a) {
  if (a->nList != 0) {
    g_lists[a->nList - 1].anDealt[a->nTarget] -= a->nShare;
    ListLetGo(a->nList);
  }
  a->nList = a->nTarget = a->nShare = a->nTries = 0;
}

void LeaveNext(Attacker *a) {
  ListLetGo(a->nNext);
  a->nNext = 0;
  a->dwNextTarget = 0;
}

// The record gone, the last one in its place.
void RecordDrop(int i) {
  Leave(&g_attackers[i]);
  LeaveNext(&g_attackers[i]);
  if (CUnit *pUnit = CUnit::FromIdAlive(g_attackers[i].dwUnit))
    g_attackerOf[IndexOf(pUnit)] = 0;
  const int nLast = --g_nGroupAttackers;
  if (i != nLast) {
    g_attackers[i] = g_attackers[nLast];
    if (CUnit *pMoved = CUnit::FromIdAlive(g_attackers[i].dwUnit))
      g_attackerOf[IndexOf(pMoved)] = i + 1;
  }
  memset(&g_attackers[nLast], 0, sizeof g_attackers[0]);
}

bool IsTurret(const CUnit *p) {
  return p != NULL && (gulUnitTypeFlags[p->wType] & kFlagTurret) != 0;
}

CUnit *Armed(CUnit *p) {
  return IsTurret(p->subunit) ? p->subunit : p;
}

bool IsCarrier(const CUnit *p) { return p->wType == 0x48 || p->wType == 0x52; }
bool IsReaver(const CUnit *p) { return p->wType == 0x53 || p->wType == 0x51; }

weapon_id_t WeaponFor(CUnit *pUnit, const CUnit *pTarget) {
  CUnit *pArmed = Armed(pUnit);
  return (pTarget->dwFlags & 4) != 0 ? gubUnitWeaponAir[pArmed->wType] : pArmed->GetWeaponGndEx();
}

// Whether a unit fights at all: a weapon, or what a carrier or a reaver sends out.
bool Fights(CUnit *p) {
  return IsCarrier(p) || IsReaver(p) || Armed(p)->CanAttack();
}

// The damage of one of the unit's volleys on the target, in 256ths, and what the same volley
// does where its kind of damage counts in full.
int Volley(CUnit *pUnit, CUnit *pTarget, int *pnFull) {
  int nFull, nType;
  if (IsCarrier(pUnit)) {
    nFull = 48;  // eight interceptors' 6
    nType = 3;
  } else if (IsReaver(pUnit)) {
    nFull = 100;
    nType = 3;
  } else {
    const weapon_id_t w = WeaponFor(pUnit, pTarget);
    if (!WeaponTypeValid(w)) {
      *pnFull = 1;
      return 0;
    }
    CUnit *pArmed = Armed(pUnit);
    nFull = pArmed->GetDisplayBaseDamage(w) + pArmed->GetDisplayBonusDamage(w);
    nType = wpn_wpnType_g[w];
  }
  if (nFull < 1)
    nFull = 1;
  *pnFull = nFull << 8;
  const int nHit = compute_damage_from_types(nFull << 8, static_cast<BYTE>(nType), gubUnitArmorClass_g[pTarget->wType]);
  return nHit < 0x80 ? 0x80 : nHit;
}

// What a target is worth beside the others: 0 what can fight back, 1 workers and the unarmed, 2
// buildings that cannot, eggs and larvae.
int Tier(CUnit *p) {
  const WORD w = p->wType;
  const DWORD dw = gulUnitTypeFlags[w];
  if (w == 0x23 || w == 0x24 || w == 0x3B || w == 0x61)
    return 2;
  if ((dw & kFlagBuilding) != 0)
    return w == 0x7D || p->CanAttack() ? 0 : 2;
  if ((dw & kFlagWorker) != 0)
    return 1;
  return Fights(p) || (dw & kFlagSpells) != 0 ? 0 : 1;
}

bool Enemy(int nPlayer, const CUnit *pTarget) {
  return pTarget->bPlayer != nPlayer && sgbAlliances_g[nPlayer][pTarget->bPlayer] == 0;
}

// The list's best target for the unit now, or -1: the lowest count of the pixels it has to walk,
// the damage its weapon loses on the target, and the units already enough to kill it.
int Pick(CUnit *pUnit, const TargetList &list, int nNot) {
  const bool bMoves = pUnit->CanMove() != 0;
  int nBest = -1;
  long long llBest = 0;
  for (int i = 0; i < list.nCount; i++) {
    if (i == nNot || list.adwUnit[i] == 0)
      continue;
    CUnit *t = CUnit::FromIdAlive(list.adwUnit[i]);
    if (t == NULL || t->pSprite == NULL || t == pUnit || !Enemy(pUnit->bPlayer, t) || !pUnit->CanTarget(t, 1) ||
        !pUnit->CanSeeUnit(t))
      continue;
    const bool bHangar = IsCarrier(pUnit) || IsReaver(pUnit);
    if (!bMoves && !bHangar && !pUnit->IsUnitInWeaponRange(t))
      continue;
    const int nRange = bHangar ? 256 : static_cast<int>(pUnit->GetWeaponRange(WeaponFor(pUnit, t)));
    int nWalk = static_cast<int>(pUnit->GetDistanceTo_CUnit(t)) - nRange;
    if (nWalk < 0)
      nWalk = 0;
    int nFull;
    const int nHit = Volley(pUnit, t, &nFull);
    long long ll = nWalk + (100 - static_cast<int>(static_cast<long long>(nHit) * 100 / nFull)) * 2;
    ll += 4000LL * Tier(t);
    if (!bHangar && bMoves && pUnit->sub_420B50(t))
      ll += 200;  // inside the weapon's least range
    // three volleys of the units already on it kill it: more would be wasted
    long long llLife = t->lHitPoints + (gbUnitHasShields[t->wType] ? static_cast<long long>(t->lShields) : 0);
    if (llLife < 1)
      llLife = 1;
    const long long llDealt = 3LL * list.anDealt[i];
    if (llDealt >= llLife) {
      const long long llOver = 128 * (llDealt / llLife);
      ll += llOver < 1024 ? llOver : 1024;
    } else if (llDealt > 0) {
      ll -= 48;
    }
    if (nBest < 0 || ll < llBest) {
      nBest = i;
      llBest = ll;
    }
  }
  return nBest;
}

// The target written in the record and its share in the list.
void Take(Attacker *a, CUnit *pUnit, int nTarget) {
  TargetList &list = g_lists[a->nList - 1];
  CUnit *t = CUnit::FromIdAlive(list.adwUnit[nTarget]);
  list.anDealt[a->nTarget] -= a->nShare;
  int nFull;
  a->nShare = Volley(pUnit, t, &nFull);
  a->nTarget = nTarget;
  list.anDealt[nTarget] += a->nShare;
}

order_id_t AttackOrder(const CUnit *p) {
  return gubUnitOrderAttackUnit[p->wType];
}

// The attack order, on the unit and its turret.
void Order(CUnit *pUnit, CUnit *pTarget, int nQueued) {
  pUnit->sub_42A880(nQueued, AttackOrder(pUnit), pTarget);
  if (IsTurret(pUnit->subunit))
    pUnit->subunit->sub_42A880(nQueued, AttackOrder(pUnit->subunit), pTarget);
  pUnit->bUnion93 |= 2;
}

// The next target. A unit still in its attack order takes it in place, which keeps the orders
// queued after it.
void Give(Attacker *a, CUnit *pUnit, int nTarget) {
  Take(a, pUnit, nTarget);
  CUnit *t = CUnit::FromIdAlive(g_lists[a->nList - 1].adwUnit[nTarget]);
  if (pUnit->bOrderId != AttackOrder(pUnit)) {
    Order(pUnit, t, 0);
    return;
  }
  pUnit->dwFlags &= ~0x8000000;  // a target given, as ManageQueuedOrders leaves an order
  pUnit->pOrderTarget = t;
  pUnit->bOrderState = 0;
  if (IsTurret(pUnit->subunit)) {
    CUnit *pTurret = pUnit->subunit;
    if (pTurret->bOrderId == AttackOrder(pTurret))
      pTurret->pOrderTarget = t;
    else
      pTurret->sub_42A880(0, AttackOrder(pTurret), t);
  }
}

// Doing nothing, or what a unit doing nothing starts by itself.
bool Idle(const CUnit *p) {
  const int n = p->bOrderId;
  if (n == gubUnitOrderGuard[p->wType] || n == 0x02 || n == 0x03 || n == 0x17 || n == 0xAF)
    return true;
  if ((p->dwFlags & 0x10) != 0 && n == 0x75)
    return true;  // burrowed
  return gubOrderAttack[n] != 0 && (p->dwFlags & 0x8000000) != 0;
}

// Whether the unit's queue holds an attack on pTarget, or on one that is gone.
bool QueueHolds(const CUnit *p, const CUnit *pTarget) {
  for (const COrder *o = p->pOrderQueueHead; o != NULL; o = o->pNext)
    if (o->bOrderId == AttackOrder(p) && (o->target.pUnit == pTarget || o->target.pUnit == NULL))
      return true;
  return false;
}

bool Attacking(const CUnit *p) {
  return p->bOrderId == AttackOrder(p) || gubOrderAttack[p->bOrderId] != 0;
}

// Lets go of the ids of dead units, so that a later unit in the slot is not taken for one.
void Bury(TargetList &list) {
  for (int i = 0; i < list.nCount; i++)
    if (list.adwUnit[i] != 0 && CUnit::FromIdAlive(list.adwUnit[i]) == NULL)
      list.adwUnit[i] = 0;
}

// A queued box's list becomes the unit's.
void Begin(Attacker *a, CUnit *pUnit) {
  Leave(a);
  a->nList = a->nNext;
  const DWORD dwFirst = a->dwNextTarget;
  a->nNext = 0;
  a->dwNextTarget = 0;
  const TargetList &list = g_lists[a->nList - 1];
  int n = -1;
  for (int i = 0; i < list.nCount && n < 0; i++)
    if (list.adwUnit[i] == dwFirst && dwFirst != 0 && CUnit::FromIdAlive(dwFirst) != NULL)
      n = i;
  // the one named when it was queued is only a place to start: the unit chooses again
  const int nPick = Pick(pUnit, list, -1);
  if (nPick >= 0)
    n = nPick;
  if (n < 0)
    Leave(a);
  else
    Give(a, pUnit, n);
}

// One attacker's frame; false when it has no list left.
bool Step(Attacker *a, CUnit *pUnit) {
  if (a->nList != 0) {
    TargetList &list = g_lists[a->nList - 1];
    CUnit *t = CUnit::FromIdAlive(list.adwUnit[a->nTarget]);
    const bool bGood = t != NULL && pUnit->CanTarget(t, 1);
    if (Attacking(pUnit) && (pUnit->dwFlags & 0x8000000) == 0 &&
        (pUnit->pOrderTarget == NULL || pUnit->pOrderTarget == t)) {
      if (bGood && pUnit->pOrderTarget == t && pUnit->CanSeeUnit(t))
        return true;
      const int n = Pick(pUnit, list, bGood && pUnit->pOrderTarget == t ? a->nTarget : -1);
      if (n >= 0) {
        a->nTries = 0;
        Give(a, pUnit, n);
        return true;
      }
      if (bGood && pUnit->pOrderTarget == t)
        return true;  // out of sight and nothing else left: chased as any target is
      Leave(a);
    } else if (QueueHolds(pUnit, t)) {
      return true;  // the order waits for the unit to finish a shot
    } else if (Idle(pUnit) && pUnit->pOrderQueueHead == NULL) {
      // its order ended by itself: a target dead, or one it cannot reach
      if (bGood)
        a->nTries++;
      const int n = a->nTries < kTriesMost ? Pick(pUnit, list, bGood ? a->nTarget : -1) : -1;
      if (n >= 0) {
        Give(a, pUnit, n);
        return true;
      }
      Leave(a);
    } else {
      Leave(a);
    }
  }
  if (a->nNext != 0) {
    CUnit *t = CUnit::FromIdAlive(a->dwNextTarget);
    if (pUnit->bOrderId == AttackOrder(pUnit) && (pUnit->dwFlags & 0x8000000) == 0 &&
        (pUnit->pOrderTarget == t || pUnit->pOrderTarget == NULL))
      Begin(a, pUnit);
    else if (Idle(pUnit) && pUnit->pOrderQueueHead == NULL)
      Begin(a, pUnit);
    else if (!QueueHolds(pUnit, t))
      LeaveNext(a);  // another order took the queue's place
  }
  return a->nList != 0 || a->nNext != 0;
}

void Reindex() {
  g_bReindex = false;
  memset(g_attackerOf, 0, sizeof g_attackerOf);
  for (int i = 0; i < g_nGroupAttackers; i++)
    if (CUnit *pUnit = CUnit::FromIdAlive(g_attackers[i].dwUnit))
      g_attackerOf[IndexOf(pUnit)] = i + 1;
}

// The units in the selection that may be ordered to attack.
bool Orderable(CUnit *p) {
  return p->pSprite != NULL && p->bPlayer == g_ActiveNationID && p->GetRClickAction() != 0 && p->bOrderId != 0x7D;
}

void AttackMove(CUnit *pUnit, const TargetList &list, int nQueued) {
  SelectOnlySet(pUnit);
  select_target(list.nX, list.nY, NULL, 0xE4, static_cast<order_id_t>(kOrderAttackMove), nQueued);
  SelectOnlySet(NULL);
}

// The command whole: the list to every unit of the selection that has a target in it, and the
// rest, who cannot fight or cannot reach any, attack-move to the middle. Workers stay at their
// work unless nothing but workers is selected.
void Carry(int nList, int nQueued) {
  TargetList &list = g_lists[nList - 1];
  std::vector<CUnit *> units;
  bool bArmy = false;
  for (CUnit *p = select_get_first(); p != NULL; p = select_get_next()) {
    if (!Orderable(p))
      continue;
    units.push_back(p);
    bArmy = bArmy || ((gulUnitTypeFlags[p->wType] & kFlagWorker) == 0 && Fights(p));
  }
  if (nQueued == 0)
    FormationsPlan(list.nX, list.nY, 0);  // no group's pace is kept
  std::vector<CUnit *> rest;
  bool bAny = false;
  for (CUnit *p : units) {
    if (bArmy && (gulUnitTypeFlags[p->wType] & kFlagWorker) != 0)
      continue;
    const int n = Fights(p) && AttackOrder(p) != 0x17 ? Pick(p, list, -1) : -1;
    if (n < 0) {
      rest.push_back(p);
      continue;
    }
    if (OrderAllowed(kOrderAttack, g_ActiveNationID, p) != 1) {
      AllowedErr(get_allowed_err());
      continue;
    }
    Attacker *a = RecordMake(p);
    if (a == NULL)
      continue;
    bAny = true;
    CUnit *t = CUnit::FromIdAlive(list.adwUnit[n]);
    LeaveNext(a);
    list.nHeld++;
    if (nQueued != 0) {
      a->nNext = nList;
      a->dwNextTarget = list.adwUnit[n];
    } else {
      Leave(a);
      a->nList = nList;
      a->nTarget = n;
      Take(a, p, n);
    }
    Order(p, t, nQueued);
  }
  if (!bAny) {  // together, as one attack-move
    select_target(list.nX, list.nY, NULL, 0xE4, static_cast<order_id_t>(kOrderAttackMove), nQueued);
    return;
  }
  for (CUnit *p : rest)
    if (p->CanMove())
      AttackMove(p, list, nQueued);
}

}  // namespace

int g_nGroupAttackers;
PORT_SNAP_KEEP(g_nGroupAttackers);

bool GroupAttackWanted(void) {
  if (g_nWanted < 0) {
    double d = 0.0;
    PortSettingNumber("hyperion", "groupAttack", &d);
    g_nWanted = d != 0.0 ? 1 : 0;
  }
  return g_nWanted == 1;
}

void GroupAttackWantedSet(bool bOn) {
  g_nWanted = bOn ? 1 : 0;
}

static bool g_bPress;

void GroupAttackPress(void) {
  g_bPress = true;
}

bool GroupAttackDraws(void) {
  const bool bPress = g_bPress;
  g_bPress = false;
  return bPress || GroupAttackWanted();
}

bool GroupAttackOn(void) {
  return g_hxRulesGame && (g_hxRuleOptions & HX_OPT_GROUP_ATTACK) != 0;
}

void GroupAttackGameBegin(void) {
  memset(g_lists, 0, g_head.nListsUsed * sizeof g_lists[0]);
  memset(g_attackers, 0, g_nGroupAttackers * sizeof g_attackers[0]);
  memset(g_attackerOf, 0, sizeof g_attackerOf);
  memset(&g_head, 0, sizeof g_head);
  g_nGroupAttackers = 0;
  g_bReindex = false;
}

void send_net_cmd_GroupAttack(int nCount, CUnit **ppUnits, int nX, int nY, int nQueued) {
  if (nCount > kTargets)
    nCount = kTargets;
  for (int nAt = 0; nAt < nCount;) {
    net_cmd_grouptarget_t cmd;
    const int n = nCount - nAt < SELECT_CHUNK_UNITS ? nCount - nAt : SELECT_CHUNK_UNITS;
    cmd.bOpcode = NET_CMD_GROUP_ATTACK;
    cmd.bCount = static_cast<BYTE>(n);
    cmd.bOp = static_cast<BYTE>((nQueued != 0 ? 1 : 0) | (nAt != 0 ? SELECT_CHUNK_NEXT : 0) |
                                (nAt + n < nCount ? SELECT_CHUNK_MORE : 0));
    cmd.wX = static_cast<WORD>(nX);
    cmd.wY = static_cast<WORD>(nY);
    for (int i = 0; i < n; i++)
      cmd.dwUnits[i] = static_cast<DWORD>(ppUnits[nAt + i]->GetUnitID());
    netmgr_queue_cmd(&cmd, n * 4 + NET_CMD_GROUP_ATTACK_HEAD);
    nAt += n;
  }
}

void recv_net_cmd_GroupAttack(const net_cmd_grouptarget_t *pCmd) {
  const int nHuman = static_cast<int>(g_ActiveHumanID);
  if (!GroupAttackOn() || pCmd->bCount > SELECT_CHUNK_UNITS || nHuman < 0 || nHuman >= kHumans ||
      pCmd->wX >= gwMapPixWidth || pCmd->wY >= gwMapPixHeight)
    return;
  if (g_bReindex)
    Reindex();
  int &nOpen = g_head.anOpen[nHuman];
  const bool bFirst = (pCmd->bOp & SELECT_CHUNK_NEXT) == 0;
  if (bFirst) {
    ListLetGo(nOpen);
    nOpen = ListMake();
    if (nOpen != 0) {
      g_lists[nOpen - 1].nX = pCmd->wX;
      g_lists[nOpen - 1].nY = pCmd->wY;
    }
  }
  const bool bLast = (pCmd->bOp & SELECT_CHUNK_MORE) == 0;
  if (nOpen == 0) {  // no list is free
    if (bLast)
      select_target(pCmd->wX, pCmd->wY, NULL, 0xE4, static_cast<order_id_t>(kOrderAttackMove), pCmd->bOp & 1);
    return;
  }
  TargetList &list = g_lists[nOpen - 1];
  for (int i = 0; i < pCmd->bCount && list.nCount < kTargets; i++) {
    const CUnit *t = CUnit::FromIdAlive(pCmd->dwUnits[i]);
    if (t == NULL || t->pSprite == NULL || !Enemy(g_ActiveNationID, t))
      continue;
    bool bIn = false;
    for (int j = 0; j < list.nCount && !bIn; j++)
      bIn = list.adwUnit[j] == pCmd->dwUnits[i];
    if (!bIn)
      list.adwUnit[list.nCount++] = pCmd->dwUnits[i];
  }
  if (!bLast)
    return;
  Carry(nOpen, pCmd->bOp & 1);
  ListLetGo(nOpen);
  nOpen = 0;
}

void GroupAttackCommand(const unsigned char *pCmd, int nLeft) {
  if (g_nGroupAttackers == 0)
    return;
  int nQueuedAt, nOrder = 0;
  switch (pCmd[0]) {
  case 0x14: nQueuedAt = 9; break;   // RightClick
  case 0x94: nQueuedAt = 11; break;
  case 0x15: nQueuedAt = 10; break;  // Action
  case 0x95: nQueuedAt = 12; break;
  case 0x96: nQueuedAt = 13; break;
  case 0x1B: case 0x1C: nQueuedAt = 0; break;  // a carrier's Stop, a reaver's
  // Stop, Return, SwitchTankMode, SiegeMode, HoldPosition, Burrow
  case 0x1A: case 0x1E: case 0x25: case 0x26: case 0x2B: case 0x2C: nQueuedAt = 1; break;
  default: return;
  }
  if (nQueuedAt >= nLeft || (nQueuedAt != 0 && pCmd[nQueuedAt] != 0))
    return;
  if (pCmd[0] == 0x15 || pCmd[0] == 0x95)
    nOrder = pCmd[nQueuedAt - 1];
  else if (pCmd[0] == 0x96)
    nOrder = pCmd[11] | pCmd[12] << 8;
  // a spell is one caster's, whose own order ends it (Step)
  if (nOrder != 0 && OrderTypeValid(nOrder) && order_techType[nOrder] != 0x2C)
    return;
  if (g_bReindex)
    Reindex();
  for (CUnit *p = select_get_first(); p != NULL; p = select_get_next())
    if (Attacker *a = RecordOf(p))
      RecordDrop(static_cast<int>(a - g_attackers));
}

void GroupAttackFrame(void) {
  if (g_nGroupAttackers == 0)
    return;
  if (g_bReindex)
    Reindex();
  for (int i = 0; i < g_head.nListsUsed; i++)
    if (g_lists[i].nHeld != 0)
      Bury(g_lists[i]);
  for (int i = 0; i < g_nGroupAttackers;) {
    Attacker *a = &g_attackers[i];
    CUnit *pUnit = CUnit::FromIdAlive(a->dwUnit);
    if (pUnit == NULL || pUnit->pSprite == NULL || pUnit->bPlayer != a->nPlayer || !Step(a, pUnit))
      RecordDrop(i);
    else
      ++i;
  }
}

bool GroupAttackHolds(const CUnit *pUnit) {
  const Attacker *a = RecordOf(pUnit);
  return a != NULL && a->nList != 0;
}

const void *GroupAttackState(int nPart, size_t *pnBytes) {
  // a game nobody has group attacked in hashes as one without the option does
  if (!GroupAttackOn() || (g_nGroupAttackers == 0 && g_head.nListsUsed == 0))
    return NULL;
  switch (nPart) {
  case 0:
    *pnBytes = sizeof g_nGroupAttackers;
    return &g_nGroupAttackers;
  case 1:
    *pnBytes = sizeof g_head;
    return &g_head;
  case 2:
    *pnBytes = static_cast<size_t>(g_nGroupAttackers) * sizeof(Attacker);
    return g_attackers;
  case 3:
    *pnBytes = static_cast<size_t>(g_head.nListsUsed) * sizeof(TargetList);
    return g_lists;
  }
  return NULL;
}

int GroupAttackSave(void *pFile) {
  return compress(&g_nGroupAttackers, sizeof g_nGroupAttackers, pFile) && compress(&g_head, sizeof g_head, pFile) &&
         (g_nGroupAttackers == 0 ||
          compress(g_attackers, g_nGroupAttackers * static_cast<int>(sizeof(Attacker)), pFile)) &&
         (g_head.nListsUsed == 0 ||
          compress(g_lists, g_head.nListsUsed * static_cast<int>(sizeof(TargetList)), pFile));
}

int GroupAttackLoad(void *pFile) {
  GroupAttackGameBegin();
  int n = 0;
  Head head;
  if (!decompress(&n, sizeof n, pFile) || !decompress(&head, sizeof head, pFile) || n < 0 || n > g_pools.units ||
      head.nListsUsed < 0 || head.nListsUsed > kLists)
    return 0;
  if ((n != 0 && !decompress(g_attackers, n * static_cast<int>(sizeof(Attacker)), pFile)) ||
      (head.nListsUsed != 0 &&
       !decompress(g_lists, head.nListsUsed * static_cast<int>(sizeof(TargetList)), pFile)))
    return 0;
  // a damaged file's places in the lists would be written through
  for (int i = 0; i < n; i++) {
    const Attacker &a = g_attackers[i];
    if (a.nList < 0 || a.nList > head.nListsUsed || a.nNext < 0 || a.nNext > head.nListsUsed || a.nTarget < 0 ||
        a.nTarget >= kTargets)
      return 0;
  }
  for (int i = 0; i < head.nListsUsed; i++)
    if (g_lists[i].nCount < 0 || g_lists[i].nCount > kTargets)
      return 0;
  for (int i = 0; i < kHumans; i++)
    if (head.anOpen[i] < 0 || head.anOpen[i] > head.nListsUsed)
      return 0;
  g_head = head;
  g_nGroupAttackers = n;
  g_bReindex = true;
  return 1;
}
