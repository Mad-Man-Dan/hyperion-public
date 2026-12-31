// port_formations.cpp -- formations (port_formations.h).
//
// Classic gives a group one point unless it is no more than 192 pixels across (256 for flyers
// alone), so a larger group queues along one path and piles up at the point. Here each unit of
// a point command gets a slot of a block centred on the point and facing the way from the
// group's centre to it: ranks across, wider than deep, the units with a short reach in front,
// the longer reach behind and those without a weapon at the back, each rank laid out by its
// units' sizes and dealt left to right by where the units stand across the way. The ground
// block is laid out on ground its units reach (DealGround); flyers make a block of their own
// over the same point, which CUnit::sub_49C5A0 clips to the map. Everything is integer
// arithmetic on the command's selection in its order, so every machine deals the same slots.
#include <windows.h>
#include <stdlib.h>
#include <string.h>

#include <algorithm>
#include <vector>

#include "port_formations.h"
#include "port_session.h"                // Session
#include "../platform/port_paths.h"      // PortCommandOptions
#include "../platform/port_settings.h"   // PortSettingString
#include "../../h/hxrules.h"             // HX_OPT_FORMATIONS, g_hxRuleOptions, g_hxRulesGame
#include "../../h/playerlimits.h"        // PlayerSlots, PLAYER_NEUTRAL
#include "../../h/typelimits.h"          // WEAPON_NONE
#include "../../h/rect16.h"
#include "../../h/CUnit.h"
#include "../../h/CSprite.h"
#include "../../h/CTarget.h"             // veclen
#include "../../h/net_cmds.h"            // PlayerData, select_get_first, select_get_next
#include "../../h/sai_PathCreate.h"      // ep_glob_t, a region's ground group
#include "../../h/SAI_Banker.h"          // GetRegion_xy
#include "../../h/CUnitPathUtil.h"       // sub_42ED50
#include "../../gen/globals117.h"        // gPlayerData, gbMultiPlayerMode, gulUnitTypeFlags, gUnitBoundBox
#include "../../h/poollimits.h"          // POOL_UNITS_STORE, g_pools
#include "../../h/saveload.h"            // compress, decompress
#include "../replays/port_snap.h"        // PORT_SNAP_KEEP_POOL
#include "../platform/port_globals117.h"  // oc_dwReplayFrame
#include "../../h/sai.h"                 // GetRegionPosition
#include "../../h/sai_PathFindArea.h"    // path_search_t, sub_491300
#include "port_pathing.h"                // PathingHyperion
#include "../../h/choke.h"                // g_bAreaFixupsOpen
#include "../../h/port_pathstats.h"       // g_pathStats

namespace {

// the players a game may have with formations still a choice
const int kChoiceMost = 8;
// pixels between two units of a rank, and between two ranks
const int kGap = 6;
// a reach up to this is the front ranks' (a zealot's 15, a zergling's 15, a firebat's 32)
const int kShortReach = 64;

struct Slot {
  const CUnit *pUnit;
  int x, y;
  bool bFinal;  // laid out on reachable ground, so classic's test of it is left out
};
std::vector<Slot> g_slots;  // the command's, sorted by unit

struct Member {
  CUnit *pUnit;
  int nRole;    // 0 short reach, 1 long, 2 no weapon
  int nSize;    // its larger side, pixels
  int nAcross;  // where it stands across the way, for the deal
  int nIndex;   // its place in the selection, the last tie
};

int Players() {
  int n = 0;
  for (int s = 0; s < PlayerSlots(); s++)
    if (s != PLAYER_NEUTRAL && (gPlayerData[s].nType == 1 || gPlayerData[s].nType == 2))
      n++;
  return n;
}

int g_nNet = -1;  // the room's choice, for a game over the network

bool Chosen() {
  if (gbMultiPlayerMode != 0)
    return g_nNet == 1;  // the room's, the same on every seat
  if (Session().nFormations >= 0)
    return Session().nFormations == 1;
  return FormationsByDefault();
}

}  // namespace

void FormationsChoose(int nOn) {
  Session().nFormations = nOn;
}

void FormationsChooseNet(int nOn) {
  g_nNet = nOn;
}

bool FormationsByDefault(void) {
  const char *pszOption = PortCommandOptions()->szFormations;
  if (pszOption[0] != 0)
    return lstrcmpiA(pszOption, "on") == 0;
  const char *psz = getenv("HYPERION_FORMATIONS");
  if (psz != NULL)
    return psz[0] == '1';
  char sz[16];
  return PortSettingString("hyperion", "formations", sz, sizeof sz) && lstrcmpiA(sz, "on") == 0;
}

namespace {

bool Movable(const CUnit *p) {
  if (p->pSprite == NULL)
    return false;
  const WORD w = p->wType;
  if ((gulUnitTypeFlags[w] & 1) != 0 && (p->dwFlags & 4) == 0)
    return false;  // a building, unless lifted
  return w != 0x23 && w != 0x24 && w != 0x61 && w != 0x3B;  // larva, egg, lurker egg, cocoon
}

int RoleOf(CUnit *p) {
  CUnit *pArmed = p->subunit != NULL ? p->subunit : p;
  const weapon_id_t w = pArmed->GetWeaponGndEx();
  if (w == WEAPON_NONE)
    return 2;
  return pArmed->GetWeaponRange(w) <= static_cast<DWORD>(kShortReach) ? 0 : 1;
}

int SizeOf(const CUnit *p) {
  const rect16_t &b = gUnitBoundBox[p->wType];
  const int w = b.left + 1 + b.right, h = b.top + 1 + b.bottom;
  return w > h ? w : h;
}

int Isqrt(int n) {
  int r = 0;
  while ((r + 1) * (r + 1) <= n)
    r++;
  return r;
}

// The ground block's slots: a lattice spaced by the largest unit, laid out round (nX, nY) on
// the ground the largest unit can stand on in the ground group of the group's first unit (the
// regions a walk reaches from where it stands), the ideal block's places first and then the nearest others, so a block
// meeting a cliff or a wall reshapes round it instead of crowding one point. A slot so found
// is taken as it is (FormationsSlot): classic's own test of a point accepts only the clicked
// region and its neighbours.
void DealGround(std::vector<Member> &m, int nX, int nY, int nDx, int nDy) {
  const int n = static_cast<int>(m.size());
  int nCols = Isqrt(2 * n);
  if (nCols * nCols < 2 * n)
    nCols++;
  if (nCols > n)
    nCols = n;
  const int nRanks = (n + nCols - 1) / nCols;
  int nBig = 0, nBigType = m[0].pUnit->wType;
  for (const Member &u : m)
    if (u.nSize > nBig) {
      nBig = u.nSize;
      nBigType = u.pUnit->wType;
    }
  const int nStep = nBig + kGap;
  const int nAx = -nDy, nAy = nDx;
  for (Member &u : m) {
    const int x = u.pUnit->pSprite->wPosX, y = u.pUnit->pSprite->wPosY;
    u.nAcross = (x * nAx + y * nAy) / 256;
  }
  const ep_region_t *pRegions = reinterpret_cast<const ep_glob_t *>(epGlob)->aRegions;
  const CSprite *pFirst = m[0].pUnit->pSprite;  // m is in selection order here
  const WORD wGroup = pRegions[GetRegion_xy(pFirst->wPosX, pFirst->wPosY)].wGroup;
  // places in half steps from the centre, across (a2) and ahead (d2), the ideal block's parity
  struct Place {
    int a2, d2, x, y;
  };
  std::vector<Place> places;
  const int nAcrossMost = 2 * nCols, nAheadMost = 2 * nRanks + 2;
  for (int d2 = -(nRanks - 1) - 2 * nAheadMost; d2 <= (nRanks - 1) + 2 * nAheadMost; d2 += 2)
    for (int a2 = -(nCols - 1) - 2 * nAcrossMost; a2 <= (nCols - 1) + 2 * nAcrossMost; a2 += 2) {
      const int x = nX + (nAx * a2 * nStep + nDx * d2 * nStep) / 512;
      const int y = nY + (nAy * a2 * nStep + nDy * d2 * nStep) / 512;
      if (x < 0 || y < 0 || x >= 0x7FFF || y >= 0x7FFF)
        continue;
      places.push_back({a2, d2, x, y});
    }
  // nearest the centre first, the front before the back, left before right
  std::stable_sort(places.begin(), places.end(), [](const Place &a, const Place &b) {
    const int ca = a.a2 * a.a2 + a.d2 * a.d2, cb = b.a2 * b.a2 + b.d2 * b.d2;
    if (ca != cb)
      return ca < cb;
    return a.d2 != b.d2 ? a.d2 > b.d2 : a.a2 < b.a2;
  });
  std::vector<Place> chosen;
  for (const Place &p : places) {
    if (static_cast<int>(chosen.size()) == n)
      break;
    if (sub_42ED50(nBigType, PosS(p.x), PosS(p.y)) && pRegions[GetRegion_xy(p.x, p.y)].wGroup == wGroup)
      chosen.push_back(p);
  }
  if (chosen.empty())
    return;  // nowhere: classic's points
  // the front places to the short reach, each row of places left to right by where its units stand
  std::stable_sort(chosen.begin(), chosen.end(),
                   [](const Place &a, const Place &b) { return a.d2 != b.d2 ? a.d2 > b.d2 : a.a2 < b.a2; });
  std::stable_sort(m.begin(), m.end(), [](const Member &a, const Member &b) {
    return a.nRole != b.nRole ? a.nRole < b.nRole : a.nIndex < b.nIndex;
  });
  const int nPlaced = (std::min)(n, static_cast<int>(chosen.size()));
  for (int i = 0; i < nPlaced;) {
    int j = i;
    while (j < nPlaced && chosen[j].d2 == chosen[i].d2)
      ++j;
    std::stable_sort(m.begin() + i, m.begin() + j, [](const Member &a, const Member &b) {
      return a.nAcross != b.nAcross ? a.nAcross < b.nAcross : a.nIndex < b.nIndex;
    });
    for (int k = i; k < j; ++k)
      g_slots.push_back({m[k].pUnit, chosen[k].x, chosen[k].y, true});
    i = j;
  }
}

// The flyers' block, centred on (nX, nY), its front facing (nDx, nDy) / 256.
void Deal(std::vector<Member> &m, int nX, int nY, int nDx, int nDy) {
  const int n = static_cast<int>(m.size());
  int nCols = Isqrt(2 * n);
  if (nCols * nCols < 2 * n)
    nCols++;
  if (nCols > n)
    nCols = n;
  // across: the way turned a quarter to the right
  const int nAx = -nDy, nAy = nDx;
  for (Member &u : m) {
    const int x = u.pUnit->pSprite->wPosX, y = u.pUnit->pSprite->wPosY;
    u.nAcross = (x * nAx + y * nAy) / 256;
  }
  std::stable_sort(m.begin(), m.end(), [](const Member &a, const Member &b) {
    return a.nRole != b.nRole ? a.nRole < b.nRole : a.nIndex < b.nIndex;
  });
  // each rank's depth, front first
  const int nRanks = (n + nCols - 1) / nCols;
  std::vector<int> depth(nRanks, 0);
  for (int i = 0; i < n; i++)
    depth[i / nCols] = (std::max)(depth[i / nCols], m[i].nSize);
  int nTotal = 0;
  for (int d : depth)
    nTotal += d + kGap;
  nTotal -= kGap;
  int nFront = nTotal / 2;  // the front rank's front, ahead of the point
  for (int r = 0; r < nRanks; r++) {
    const int nFirst = r * nCols, nLast = (std::min)(n, nFirst + nCols);
    std::stable_sort(m.begin() + nFirst, m.begin() + nLast, [](const Member &a, const Member &b) {
      return a.nAcross != b.nAcross ? a.nAcross < b.nAcross : a.nIndex < b.nIndex;
    });
    int nWidth = 0;
    for (int i = nFirst; i < nLast; i++)
      nWidth += m[i].nSize + kGap;
    nWidth -= kGap;
    const int nAhead = nFront - depth[r] / 2;
    int nLeft = -nWidth / 2;
    for (int i = nFirst; i < nLast; i++) {
      const int nAt = nLeft + m[i].nSize / 2;
      g_slots.push_back(
          {m[i].pUnit, nX + (nAx * nAt + nDx * nAhead) / 256, nY + (nAy * nAt + nDy * nAhead) / 256, false});
      nLeft += m[i].nSize + kGap;
    }
    nFront -= depth[r] + kGap;
  }
}

}  // namespace

bool FormationsChosenThisGame(void) {
  return Players() > kChoiceMost || Chosen();
}

// each unit's pace, its group's top speed, 0 for none
int g_unitPace[POOL_UNITS_STORE];
PORT_SNAP_KEEP_POOL(g_unitPace, g_pools.units);
bool g_bFormationsPace;

// each formed unit's place in its group: the group's pacer (its slowest unit, one-based, 0 for
// none), the frame of the command, the unit's slot and its distance from it then. A paced unit
// whose way to its slot trails the pacer's by more than PACE_BEHIND takes its own speed until
// it is back.
struct PaceRec {
  int nPacer, nFrame, nSlot, nFrom;
};
PaceRec g_unitPaceRec[POOL_UNITS_STORE];
PORT_SNAP_KEEP_POOL(g_unitPaceRec, g_pools.units);

namespace {

bool PacedOrder(int nOrder) {
  return nOrder == 0x06 || nOrder == 0x08 || nOrder == 0x0E || nOrder == 0x98;
}

int UnitIndexOf(const CUnit *p) {
  return static_cast<int>(p - CUnit::Head());
}

const int PACE_BEHIND = 48;  // pixels of its way a unit may trail its pacer by and keep the pace

int SlotDistance(const CUnit *pUnit, int nSlot) {
  return veclen(static_cast<short>(nSlot & 0xFFFF) - pUnit->pSprite->wPosX, 0,
                static_cast<short>(nSlot >> 16) - pUnit->pSprite->wPosY, 0);
}

// the group's slowest top speed, given to its faster units, and each unit's place in the group
void Pace(const std::vector<Member> &m) {
  int nPace = 0;
  const CUnit *pPacer = NULL;
  for (const Member &u : m) {
    const int n = u.pUnit->lTopSpeed;
    if (n > 0 && (nPace == 0 || n < nPace)) {
      nPace = n;
      pPacer = u.pUnit;
    }
  }
  if (nPace == 0)
    return;
  for (const Member &u : m) {
    if (u.pUnit->lTopSpeed > nPace) {
      g_unitPace[UnitIndexOf(u.pUnit)] = nPace;
      g_bFormationsPace = true;
    }
    for (const Slot &s : g_slots)
      if (s.pUnit == u.pUnit) {
        PaceRec &r = g_unitPaceRec[UnitIndexOf(u.pUnit)];
        r.nPacer = UnitIndexOf(pPacer) + 1;
        r.nFrame = static_cast<int>(oc_dwReplayFrame);
        r.nSlot = (s.x & 0xFFFF) | (s.y << 16);
        r.nFrom = SlotDistance(u.pUnit, r.nSlot);
        break;
      }
  }
}

// Whether the unit's way to its slot trails its pacer's, the pacer still marching with it.
bool PaceBehind(const CUnit *pUnit) {
  const PaceRec &r = g_unitPaceRec[UnitIndexOf(pUnit)];
  if (r.nPacer <= 0 || r.nPacer > g_pools.units)
    return false;
  const CUnit *pPacer = CUnit::Head() + (r.nPacer - 1);
  const PaceRec &rp = g_unitPaceRec[r.nPacer - 1];
  if (pPacer == pUnit || rp.nPacer != r.nPacer || rp.nFrame != r.nFrame || pPacer->pSprite == NULL ||
      !PacedOrder(pPacer->bOrderId))
    return false;
  const int nMine = r.nFrom - SlotDistance(pUnit, r.nSlot);
  const int nPacers = rp.nFrom - SlotDistance(pPacer, rp.nSlot);
  return nMine + PACE_BEHIND < nPacers;
}

}  // namespace

// The routes, in a ring: a unit's counts while its route's serial is its own.
const int WAY_CHAIN = 200;  // regions, from four searches of 50
const int WAY_TAIL = 8;
const int WAYS = 128;
struct Way {
  int nSerial;  // 0 none
  int nChain;
  short aChain[WAY_CHAIN];  // the regions from the block's middle unit to the point
};
struct WayRing {
  int nNext, nSerial;
  Way a[WAYS];
};
WayRing g_wayRing;
PORT_SNAP_KEEP(g_wayRing);

// a unit's route: its ring entry and serial, and the regions from the point's to its slot's
// when its slot's region is not on the route
struct UnitWay {
  int nWay, nSerial;
  short nTail;
  short aTail[WAY_TAIL];
};
UnitWay g_unitWay[POOL_UNITS_STORE];
PORT_SNAP_KEEP_POOL(g_unitWay, g_pools.units);
bool g_bRouting;             // FormationsRoute's own searches, which no route answers

namespace {

// the last plan's ground block, for its route
struct Plan {
  std::vector<Member> ground;
  int nX, nY;
} g_plan;

bool WayOn() {
  return FormationsOn() && PathingHyperion() && (g_hxRuleOptions & HX_OPT_FORMATION_WAY) != 0;
}

// a region search for the unit from one point to another, as sub_491210 opens it; the chain
// in pReq, false when there is none
bool RegionSearch(CUnit *pUnit, int nFromX, int nFromY, int nToX, int nToY, path_search_t *pReq) {
  memset(pReq, 0, sizeof *pReq);
  pReq->pUnit = pUnit;
  pReq->ptStart.x = nFromX;
  pReq->ptStart.y = nFromY;
  pReq->ptGoal.x = nToX;
  pReq->ptGoal.y = nToY;
  pReq->nStartRegion = GetRegion_xy(nFromX, nFromY);
  pReq->nGoalRegion = GetRegion_xy(nToX, nToY);
  pReq->ptCur = pReq->ptGoal;
  pReq->rcBound.left = static_cast<short>(-gUnitBoundBox[pUnit->wType].left);
  pReq->rcBound.top = static_cast<short>(-gUnitBoundBox[pUnit->wType].top);
  pReq->rcBound.right = gUnitBoundBox[pUnit->wType].right;
  pReq->rcBound.bottom = gUnitBoundBox[pUnit->wType].bottom;
  if (pReq->nStartRegion == pReq->nGoalRegion) {
    pReq->nRegions[0] = static_cast<short>(pReq->nStartRegion);
    pReq->nRegionCount = 1;
    pReq->bChainLen = 1;
    return true;
  }
  return sub_491300(pReq) && pReq->nRegionCount > 0 && pReq->b01E == 0;
}

int ChainIndex(const short *a, int n, int nRegion) {
  for (int i = 0; i < n; i++)
    if (a[i] == nRegion)
      return i;
  return -1;
}

}  // namespace

void FormationsRoute(bool bMake) {
  if (!WayOn() || !bMake || g_plan.ground.size() < 2)
    return;
  const std::vector<Member> &m = g_plan.ground;
  // the block's middle unit: the nearest the members' mean, the first of a tie
  long long llX = 0, llY = 0;
  for (const Member &u : m) {
    llX += u.pUnit->pSprite->wPosX;
    llY += u.pUnit->pSprite->wPosY;
  }
  const int nMx = static_cast<int>(llX / static_cast<long long>(m.size()));
  const int nMy = static_cast<int>(llY / static_cast<long long>(m.size()));
  const Member *pMid = &m[0];
  int nBest = -1;
  for (const Member &u : m) {
    const int d = veclen(u.pUnit->pSprite->wPosX, nMx, u.pUnit->pSprite->wPosY, nMy);
    if (nBest < 0 || d < nBest) {
      nBest = d;
      pMid = &u;
    }
  }
  CUnit *pMidUnit = pMid->pUnit;
  g_bRouting = true;
  struct Done {
    ~Done() { g_bRouting = false; }
  } done;
  const int nGx = PosS(g_plan.nX), nGy = PosS(g_plan.nY);
  // the route: a search from the middle unit to the point, and again from the last region of
  // one that ran past its 50
  Way w;
  memset(&w, 0, sizeof w);
  int nFromX = pMidUnit->pSprite->wPosX, nFromY = pMidUnit->pSprite->wPosY;
  for (int nSearch = 0; nSearch < WAY_CHAIN / 50; nSearch++) {
    path_search_t req;
    if (!RegionSearch(pMidUnit, nFromX, nFromY, nGx, nGy, &req))
      break;
    for (int i = w.nChain > 0 ? 1 : 0; i < req.nRegionCount && w.nChain < WAY_CHAIN; i++)
      w.aChain[w.nChain++] = req.nRegions[i];
    if (req.bChainLen <= req.nRegionCount)
      break;
    point16_t pt;
    GetRegionPosition(static_cast<WORD>(w.aChain[w.nChain - 1]), &pt);
    nFromX = pt.x;
    nFromY = pt.y;
  }
  if (w.nChain < 2 || w.aChain[w.nChain - 1] != GetRegion_xy(nGx, nGy))
    return;  // one region, no way or not all of it: each unit searches its own
  if (++g_wayRing.nSerial <= 0)
    g_wayRing.nSerial = 1;
  w.nSerial = g_wayRing.nSerial;
  const int nWay = g_wayRing.nNext;
  g_wayRing.nNext = (nWay + 1) % WAYS;
  g_wayRing.a[nWay] = w;
  // each unit's tail, from the point's region to its slot's, one search for each region
  std::vector<std::pair<int, UnitWay>> tails;
  for (const Member &u : m) {
    int sx, sy;
    bool bFinal;
    if (!FormationsSlot(u.pUnit, &sx, &sy, &bFinal))
      continue;
    UnitWay uw = UnitWay();
    uw.nWay = nWay;
    uw.nSerial = w.nSerial;
    const int nSlotRegion = GetRegion_xy(PosS(sx), PosS(sy));
    if (ChainIndex(w.aChain, w.nChain, nSlotRegion) < 0) {
      const UnitWay *pKnown = NULL;
      for (const auto &k : tails)
        if (k.first == nSlotRegion)
          pKnown = &k.second;
      if (pKnown != NULL) {
        uw.nTail = pKnown->nTail;
        memcpy(uw.aTail, pKnown->aTail, sizeof uw.aTail);
      } else {
        path_search_t req;
        if (RegionSearch(pMidUnit, nGx, nGy, PosS(sx), PosS(sy), &req) && req.bChainLen == req.nRegionCount &&
            req.nRegionCount - 1 <= WAY_TAIL)
          for (int i = 1; i < req.nRegionCount; i++)
            uw.aTail[uw.nTail++] = req.nRegions[i];
        tails.push_back({nSlotRegion, uw});
      }
    }
    g_unitWay[UnitIndexOf(u.pUnit)] = uw;
  }
}

bool FormationsAreaChain(path_search_t *pSearch) {
  if (g_bRouting || g_bAreaFixupsOpen || !WayOn())
    return false;
  const CUnit *pUnit = pSearch->pUnit;
  const int n = pUnit != NULL ? UnitIndexOf(pUnit) : -1;
  if (n < 0 || n >= g_pools.units)
    return false;
  UnitWay &u = g_unitWay[n];
  if (u.nSerial == 0)
    return false;
  const Way &w = g_wayRing.a[u.nWay];
  const PaceRec &r = g_unitPaceRec[n];
  const int nTarget =
      (static_cast<int>(pUnit->moveTarget.x) & 0xFFFF) | (static_cast<int>(pUnit->moveTarget.y) << 16);
  if (w.nSerial != u.nSerial || !PacedOrder(pUnit->bOrderId) || r.nSlot != nTarget) {
    u = UnitWay();  // another order, or the route overwritten: the unit's own searches
    return false;
  }
  if (pSearch->ptStart.x != static_cast<int>(pUnit->pSprite->wPosX) ||
      pSearch->ptStart.y != static_cast<int>(pUnit->pSprite->wPosY) ||
      pSearch->ptGoal.x != static_cast<int>(pUnit->moveTarget.x) ||
      pSearch->ptGoal.y != static_cast<int>(pUnit->moveTarget.y))
    return false;  // a search of another kind for the unit
  // the regions to the slot's: from the unit's region on the route, or beside it, where the
  // search's first step would take it (its region's neighbours in its area); then on the route,
  // or the route to the point and the slot's tail
  short a[WAY_CHAIN + WAY_TAIL + 1];
  int nLen = 0;
  int i = ChainIndex(w.aChain, w.nChain, pSearch->nStartRegion);
  if (i < 0) {
    const ep_region_t &rgn = reinterpret_cast<const ep_glob_t *>(epGlob)->aRegions[pSearch->nStartRegion];
    for (int k = 0; k < rgn.bPathFirst; k++) {
      const int nAt = ChainIndex(w.aChain, w.nChain, rgn.pPaths[k]);
      if (nAt > i)
        i = nAt;
    }
    if (i < 0)
      return false;  // off the route: its own search
    a[nLen++] = static_cast<short>(pSearch->nStartRegion);
  }
  const int j = ChainIndex(w.aChain, w.nChain, pSearch->nGoalRegion);
  if (j >= i) {
    for (int k = i; k <= j; k++)
      a[nLen++] = w.aChain[k];
  } else if (u.nTail > 0 && u.aTail[u.nTail - 1] == pSearch->nGoalRegion) {
    for (int k = i; k < w.nChain; k++)
      a[nLen++] = w.aChain[k];
    for (int k = 0; k < u.nTail; k++)
      a[nLen++] = u.aTail[k];
  } else {
    return false;
  }
  const int nKept = nLen < 50 ? nLen : 50;
  memcpy(pSearch->nRegions, a, nKept * sizeof(short));
  pSearch->nRegionCount = static_cast<short>(nKept);
  pSearch->bChainLen = static_cast<BYTE>(nLen < 255 ? nLen : 255);
  pSearch->nCursor = -1;
  pSearch->b01C = 0;
  pSearch->nNodes = 0;
  pSearch->nQueuePeak = 0;
  ++g_pathStats.nAreaRoute;
  return true;
}

const void *FormationsWayState(int nPart, size_t *pnBytes) {
  if (!WayOn())
    return NULL;
  if (nPart == 0) {
    *pnBytes = sizeof g_wayRing;
    return &g_wayRing;
  }
  *pnBytes = static_cast<size_t>(g_pools.units) * sizeof(UnitWay);
  return g_unitWay;
}

int FormationsPaced(const CFlingy *pFlingy, int nSpeed) {
  const uintptr_t a = reinterpret_cast<uintptr_t>(pFlingy), b = reinterpret_cast<uintptr_t>(CUnit::Head());
  if (a < b || a >= b + static_cast<uintptr_t>(g_pools.units) * sizeof(CUnit))
    return nSpeed;  // a bullet or a flingy of another pool
  const CUnit *pUnit = reinterpret_cast<const CUnit *>(pFlingy);
  const int nPace = g_unitPace[UnitIndexOf(pUnit)];
  return nPace != 0 && nSpeed > nPace && PacedOrder(pUnit->bOrderId) && !PaceBehind(pUnit) ? nPace : nSpeed;
}

void FormationsUnitMade(int nUnit) {
  if (nUnit >= 0 && nUnit < g_pools.units) {
    g_unitPace[nUnit] = 0;
    g_unitPaceRec[nUnit] = PaceRec();
    g_unitWay[nUnit] = UnitWay();
  }
}

void FormationsGameBegin(void) {
  memset(g_unitPace, 0, sizeof g_unitPace);
  memset(g_unitPaceRec, 0, sizeof g_unitPaceRec);
  memset(g_unitWay, 0, sizeof g_unitWay);
  memset(&g_wayRing, 0, sizeof g_wayRing);
  g_bFormationsPace = false;
}

const int *FormationsPaceTable(void) {
  return FormationsOn() ? g_unitPace : NULL;
}

const int *FormationsPaceRecords(void) {
  return FormationsOn() ? &g_unitPaceRec[0].nPacer : NULL;
}

int FormationsSave(void *pFile) {
  return compress(g_unitPace, g_pools.units * static_cast<int>(sizeof(int)), pFile) &&
         compress(g_unitPaceRec, g_pools.units * static_cast<int>(sizeof(PaceRec)), pFile) &&
         (!WayOn() || (compress(&g_wayRing, static_cast<int>(sizeof g_wayRing), pFile) &&
                       compress(g_unitWay, g_pools.units * static_cast<int>(sizeof(UnitWay)), pFile)));
}

int FormationsLoad(void *pFile) {
  memset(g_unitPace, 0, sizeof g_unitPace);
  memset(g_unitPaceRec, 0, sizeof g_unitPaceRec);
  memset(g_unitWay, 0, sizeof g_unitWay);
  memset(&g_wayRing, 0, sizeof g_wayRing);
  g_bFormationsPace = true;
  return decompress(g_unitPace, g_pools.units * static_cast<int>(sizeof(int)), pFile) &&
         decompress(g_unitPaceRec, g_pools.units * static_cast<int>(sizeof(PaceRec)), pFile) &&
         (!WayOn() || (decompress(&g_wayRing, static_cast<int>(sizeof g_wayRing), pFile) &&
                       decompress(g_unitWay, g_pools.units * static_cast<int>(sizeof(UnitWay)), pFile)));
}

bool FormationsOn(void) {
  return g_hxRulesGame && (g_hxRuleOptions & HX_OPT_FORMATIONS) != 0;
}

void FormationsPlan(int nX, int nY, int nOrder) {
  g_slots.clear();
  g_plan.ground.clear();
  if (!FormationsOn())
    return;
  // every command clears its units' paces and routes, and a formed one sets them again
  for (CUnit *p = select_get_first(); p != NULL; p = select_get_next()) {
    g_unitPace[UnitIndexOf(p)] = 0;
    g_unitPaceRec[UnitIndexOf(p)] = PaceRec();
    g_unitWay[UnitIndexOf(p)] = UnitWay();
  }
  // a move, an attack on the ground (an attack-move for most), an attack-move, a patrol
  if (!PacedOrder(nOrder))
    return;
  std::vector<Member> ground, air;
  long long llX = 0, llY = 0;
  int nIndex = 0;
  for (CUnit *p = select_get_first(); p != NULL; p = select_get_next(), nIndex++) {
    if (!Movable(p))
      continue;
    Member u = {p, RoleOf(p), SizeOf(p), 0, nIndex};
    ((p->bPathingFlags & 1) != 0 ? ground : air).push_back(u);
    llX += p->pSprite->wPosX;
    llY += p->pSprite->wPosY;
  }
  const int n = static_cast<int>(ground.size() + air.size());
  if (n < 2)
    return;
  int nDx = nX - static_cast<int>(llX / n), nDy = nY - static_cast<int>(llY / n);
  const int nLen = veclen(nDx, 0, nDy, 0);
  if (nLen < 32) {
    nDx = 0;  // a point among the units: the block faces up the map
    nDy = -256;
  } else {
    nDx = nDx * 256 / nLen;
    nDy = nDy * 256 / nLen;
  }
  g_plan.ground.clear();
  if (ground.size() >= 2) {
    DealGround(ground, nX, nY, nDx, nDy);
    Pace(ground);
    g_plan.ground = ground;
    g_plan.nX = nX;
    g_plan.nY = nY;
  }
  if (air.size() >= 2) {
    Deal(air, nX, nY, nDx, nDy);
    Pace(air);
  }
  std::sort(g_slots.begin(), g_slots.end(), [](const Slot &a, const Slot &b) { return a.pUnit < b.pUnit; });
}

bool FormationsSlot(const CUnit *pUnit, int *pnX, int *pnY, bool *pbFinal) {
  if (g_slots.empty())
    return false;
  auto it = std::lower_bound(g_slots.begin(), g_slots.end(), pUnit,
                             [](const Slot &a, const CUnit *p) { return a.pUnit < p; });
  if (it == g_slots.end() || it->pUnit != pUnit)
    return false;
  *pnX = it->x;
  *pnY = it->y;
  *pbFinal = it->bFinal;
  return true;
}
