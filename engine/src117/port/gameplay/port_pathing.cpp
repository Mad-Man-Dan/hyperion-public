// port_pathing.cpp -- the Pathing option (port_pathing.h).
#include <windows.h>
#include <stdlib.h>

#include "port_pathing.h"
#include "port_session.h"                // Session
#include "../platform/port_paths.h"      // PortCommandOptions
#include "../platform/port_settings.h"   // PortSettingString
#include "../../h/hxrules.h"             // HX_OPT_PATHING, g_hxRuleOptions, g_hxRulesGame
#include "../../h/CUnit.h"
#include "../../h/cells.h"               // CellsChosenThisGame
#include "../../h/sai_TownBuilder.h"     // GetAreaIndex
#include "../../h/SAI_Banker.h"          // GetRegion_xy
#include "../../h/CUnitBounds.h"         // g_dwRegionsWritten
#include <string.h>
#include <atomic>
#include "../../gen/globals117.h"        // gbMultiPlayerMode

namespace {

// a collision re-path's entries; its queue keeps classic's 150 to 250
const int REPATH_NODES = 100;

bool Repath(const CUnit *pUnit) {
  if (pUnit == NULL || !PathingHyperion())
    return false;
  const int nState = pUnit->bPathState;
  return nState == 0x13 || nState == 0x17 || nState == 0x18;
}

}  // namespace

namespace {
int g_nNet = -1;  // the room's choice, for a game over the network
}  // namespace

void PathingChoose(int nHyperion) {
  Session().nPathing = nHyperion;
}

void PathingChooseNet(int nHyperion) {
  g_nNet = nHyperion;
}

bool PathingChosenThisGame(void) {
  if (gbMultiPlayerMode != 0)
    return g_nNet == 1;  // the room's, the same on every seat
  if (Session().nPathing >= 0)
    return Session().nPathing == 1;
  // a campaign's mission plays as the campaign was made
  return RulesCampaignMission() == 0 && PathingByDefault(HxLimits());
}

bool PathingByDefault(bool bLarge) {
  const char *pszOption = PortCommandOptions()->szPathing;
  // "cells" is Hyperion's with its movement walk in cells (cells.h), "lanes" that with lanes
  if (pszOption[0] != 0)
    return lstrcmpiA(pszOption, "hyperion") == 0 || lstrcmpiA(pszOption, "cells") == 0 ||
           lstrcmpiA(pszOption, "lanes") == 0;
  const char *psz = getenv("HYPERION_PATHING");
  if (psz != NULL)
    return psz[0] == '1';
  // past classic's limits there is no classic game to match, and one thread falls behind
  if (bLarge)
    return true;
  if (RulesChosenClassic())
    return false;
  char sz[16];
  return PortSettingString("hyperion", "pathing", sz, sizeof sz) && lstrcmpiA(sz, "hyperion") == 0;
}

bool PathingHyperion(void) {
  return g_hxRulesGame && (g_hxRuleOptions & HX_OPT_PATHING) != 0;
}

bool PathingLanesChosenThisGame(void) {
  if (!PathingChosenThisGame())
    return false;
  const char *psz = getenv("HYPERION_LANES");
  if (psz != NULL)
    return psz[0] == '1';
  // --pathing says what a game has: "lanes" asks for them, "cells" for cells alone
  const char *pszOption = PortCommandOptions()->szPathing;
  if (pszOption[0] != 0)
    return lstrcmpiA(pszOption, "lanes") == 0;
  return CellsChosenThisGame();
}

bool PathingLanes(void) {
  return g_hxRulesGame && (g_hxRuleOptions & HX_OPT_LANES) != 0;
}

bool PathingCrowdsChosenThisGame(void) {
  if (!PathingChosenThisGame())
    return false;
  const char *psz = getenv("HYPERION_CROWDS");
  if (psz != NULL)
    return psz[0] == '1';
  return CellsChosenThisGame();
}

bool PathingCrowds(void) {
  return g_hxRulesGame && (g_hxRuleOptions & HX_OPT_CROWDS) != 0;
}

bool PathingLaneWay(int x0, int y0, int x1, int y1, int *pnX, int *pnY) {
  const int LANE_REACH = 1536;  // about two regions of open ground, classic's own reach
  const int nX = x1 - x0, nY = y1 - y0;
  const int nFar = abs(nX) > abs(nY) ? abs(nX) : abs(nY);
  if (nFar <= LANE_REACH || !PathingLaneClear(x0, y0, x1, y1, NULL, NULL))
    return false;
  *pnX = x0 + static_cast<int>(static_cast<long long>(nX) * LANE_REACH / nFar);
  *pnY = y0 + static_cast<int>(static_cast<long long>(nY) * LANE_REACH / nFar);
  return true;
}

static bool LaneClear(int x0, int y0, int x1, int y1, short *pRegions, int *pnRegions) {
  const int nRight = gwMapWidth * 32, nBottom = gwMapHeight * 32;
  const int nX = x1 - x0, nY = y1 - y0;
  const int nFar = abs(nX) > abs(nY) ? abs(nX) : abs(nY);
  if (nFar == 0 || x0 < 0 || y0 < 0 || x0 >= nRight || y0 >= nBottom)
    return false;
  const WORD wArea = GetAreaIndex(GetRegion_xy(x0, y0));
  // the two sides: across the walk, 12 pixels along its longer axis' other one
  const int nSideX = -nY * 12 / nFar, nSideY = nX * 12 / nFar;
  // the walk's first LANE_NEAR pixels along its longer axis every 16 with the sides, which is
  // past where its waypoint is set; the rest every 32, each tile it crosses along that axis,
  // the middle alone. A whole walk at the near part's steps was 13 ms of a frame of 80,000 units.
  const int LANE_NEAR = 2048;
  int nRegions = 0;
  WORD wLast = 0xFFFF;
  for (int nAt = 0;;) {
    const int x = x0 + static_cast<int>(static_cast<long long>(nX) * nAt / nFar);
    const int y = y0 + static_cast<int>(static_cast<long long>(nY) * nAt / nFar);
    const int nSides = nAt <= LANE_NEAR ? 1 : 0;
    for (int k = -nSides; k <= nSides; ++k) {
      const int px = x + nSideX * k, py = y + nSideY * k;
      if (px < 0 || py < 0 || px >= nRight || py >= nBottom)
        return false;
      const WORD wRegion = GetRegion_xy(px, py);
      if (GetAreaIndex(wRegion) != wArea)
        return false;
      if (k == 0 && wRegion != wLast) {
        if (pRegions != NULL && nRegions < 50)
          pRegions[nRegions] = static_cast<short>(wRegion);
        ++nRegions;
        wLast = wRegion;
      }
    }
    if (nAt == nFar)
      break;
    nAt += nAt < LANE_NEAR ? 16 : 32;
    if (nAt > nFar)
      nAt = nFar;
  }
  if (pnRegions != NULL)
    *pnRegions = nRegions;
  return true;
}

// The walks asked of, kept in a table by their two points. A path's request asks of the same
// walk four times: for its regions (LaneChain) and its waypoint (PathingLaneWay) as the request
// is made, on a cell's thread, and both again when its unit moves with the answer; a unit that
// stands asks again the next frame. The answer is the regions' map's alone, which
// g_dwRegionsWritten counts the writes of. An entry is held while read or written; a thread
// that finds it held makes the answer itself.
namespace {
struct LaneKept {
  std::atomic<bool> bHeld;
  bool bHave, bClear;
  unsigned dwWritten;
  int x0, y0, x1, y1, nRegions;
  short aRegions[50];
};
const unsigned LANE_KEPT = 1u << 15;  // 4 MB
LaneKept s_laneKept[LANE_KEPT];
}  // namespace

bool PathingLaneClear(int x0, int y0, int x1, int y1, short *pRegions, int *pnRegions) {
  unsigned h = static_cast<unsigned>(x0) * 73856093u ^ static_cast<unsigned>(y0) * 19349663u ^
               static_cast<unsigned>(x1) * 83492791u ^ static_cast<unsigned>(y1) * 2654435761u;
  LaneKept &k = s_laneKept[(h ^ h >> 15) & (LANE_KEPT - 1)];
  const unsigned dwWritten = g_dwRegionsWritten;
  short aRegions[50];
  int nRegions = 0;
  bool bClear = false, bHave = false;
  if (!k.bHeld.exchange(true, std::memory_order_acquire)) {
    if (k.bHave && k.dwWritten == dwWritten && k.x0 == x0 && k.y0 == y0 && k.x1 == x1 && k.y1 == y1) {
      bHave = true;
      bClear = k.bClear;
      nRegions = k.nRegions;
      if (bClear && pRegions != NULL)
        memcpy(aRegions, k.aRegions, (nRegions < 50 ? nRegions : 50) * sizeof(short));
    }
    k.bHeld.store(false, std::memory_order_release);
  }
  if (!bHave) {
    bClear = LaneClear(x0, y0, x1, y1, aRegions, &nRegions);
    if (!k.bHeld.exchange(true, std::memory_order_acquire)) {
      k.bHave = true;
      k.bClear = bClear;
      k.dwWritten = dwWritten;
      k.x0 = x0;
      k.y0 = y0;
      k.x1 = x1;
      k.y1 = y1;
      k.nRegions = bClear ? nRegions : 0;
      if (bClear)
        memcpy(k.aRegions, aRegions, (nRegions < 50 ? nRegions : 50) * sizeof(short));
      k.bHeld.store(false, std::memory_order_release);
    }
  }
  if (!bClear)
    return false;
  if (pRegions != NULL)
    memcpy(pRegions, aRegions, (nRegions < 50 ? nRegions : 50) * sizeof(short));
  if (pnRegions != NULL)
    *pnRegions = nRegions;
  return true;
}

int PathingLocalNodes(const CUnit *pUnit, int nMap) {
  return Repath(pUnit) && nMap > REPATH_NODES ? REPATH_NODES : nMap;
}

int PathingLocalQueue(const CUnit *pUnit, int nMap) {
  const int nQueue = REPATH_NODES * 3 / 5;
  return Repath(pUnit) && nMap > nQueue ? nQueue : nMap;
}
