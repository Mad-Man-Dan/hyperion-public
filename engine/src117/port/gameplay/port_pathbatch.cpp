// The re-paths' local searches answered together after the movement walk (port_pathbatch.h).
#include "port_pathbatch.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <mutex>
#include <vector>

#include "port_pathing.h"                // PathingHyperion
#include "../loop/port_workers.h"        // PortWorkersFor, PortWorkersCount
#include "../../h/CUnit.h"
#include "../../h/choke.h"             // g_bAreaFixupsOpen
#include "../../h/poollimits.h"         // POOL_UNITS_STORE
#include "../../h/CSprite.h"
#include "../../h/point16.h"
#include "../../h/sai_PathFindArea.h"    // path_search_t, sub_491210, sub_4919B0
#include "../../h/sai_path.h"            // sai_path, sai_path_from_unit_path
#include "../../h/pos.h"                 // PosPack
#include "../../h/port_pathstats.h"      // g_pathStats
#include "../../gen/globals117.h"        // sgpResolveCollisionUnit_g, dword_69B578
#include "../../h/cellglobals.h"         // the two as a cell's walk sees them

BOOL LocalPathSearch(path_search_t *pSearch, int nRegion, point16_t pt);  // sai_PathFindLocal.cpp

struct PathAreaKept {
  mpoint_t ptStart, ptGoal;
  WORD nStartRegion, nGoalRegion;
  int bOk;
  BYTE b01C, bChainLen;
  short nNodes, nQueuePeak, nCursor, nRegionCount;
  short nRegions[50];  // the first nRegionCount, which are all the search writes
};

namespace {

struct area_last_t {
  PathAreaKept a[2];  // [0] the latest
  BYTE nKept;
};
std::vector<area_last_t> g_areaLast;  // by unit

const int AREAS_MOST = 2;  // a request's region searches kept

struct item_t {
  CUnit *pUnit;
  path_search_t search;  // the request, then its answer
  int nRegion;
  point16_t pt;
  PathFilter filter;
  CUnit *pResolveAt;  // sgpResolveCollisionUnit_g as the handler found it
  BOOL bOk;
  int nAreas;  // region searches kept, -1 when there were more
  PathAreaKept aAreas[AREAS_MOST];
};

const size_t ITEMS_MOST = 16384;  // a frame's requests past these search in the walk

std::vector<item_t> g_items;
bool g_bWalk;               // in the movement walk, where a re-path may wait
unsigned g_nWalk;           // the walks so far
// the request being made: the thread's own, as a cell's walk takes its units' on its thread
thread_local item_t g_taking;
thread_local bool g_bTaking, g_bTaken, g_bRefused;
// a cell's walk: the thread's requests of this walk, which join the batch at the walk's end
// (PathBatchCellJoin), and its last unit to wait
struct cell_items_t {
  std::vector<item_t> items;
  unsigned nWalk;
  const CUnit *pStood;
  unsigned nStoodWalk;
};
thread_local cell_items_t *t_pCellItems;
const item_t *g_pServe;     // the unit moving again, its answer ready
bool g_bServed;
int g_nAreaServed;          // its region searches answered so far

const bool g_bAreaCheck = getenv("HYPERION_PATH_AREA_CHECK") != NULL;
unsigned long g_nAreaChecked, g_nAreaDiffer;

// HYPERION_PATH_BATCH_LOG=1: where the local searches went, every 240 frames, to
// hyperion_path_batch.log
const bool g_bLog = getenv("HYPERION_PATH_BATCH_LOG") != NULL;
unsigned g_nWaited, g_nServed, g_nStale, g_nInWalk, g_nAfter, g_nFrames;
bool g_bAfter;

std::mutex g_ownsLock;
std::vector<PathLocalOwn *> g_owns;  // every thread's, for their counters

PathLocalOwn *OwnHere()
{
  static thread_local PathLocalOwn *t_pOwn;
  if (t_pOwn == NULL) {
    t_pOwn = PathLocalOwnNew();
    std::lock_guard<std::mutex> lock(g_ownsLock);
    g_owns.push_back(t_pOwn);
  }
  return t_pOwn;
}

void StatsGather()
{
  std::lock_guard<std::mutex> lock(g_ownsLock);
  for (PathLocalOwn *p : g_owns) {
    PathStats &s = PathLocalOwnStats(p);
    g_pathStats.nLocal += s.nLocal;
    g_pathStats.nLocalCapped += s.nLocalCapped;
    g_pathStats.nLocalShort += s.nLocalShort;
    g_pathStats.nLocalNodes += s.nLocalNodes;
    s = PathStats();
  }
}

bool SameRequest(const item_t &a, const path_search_t *pSearch, int nRegion, const point16_t &pt)
{
  return a.search.ptStart.x == pSearch->ptStart.x && a.search.ptStart.y == pSearch->ptStart.y &&
         a.search.ptGoal.x == pSearch->ptGoal.x && a.search.ptGoal.y == pSearch->ptGoal.y && a.nRegion == nRegion &&
         a.pt.x == pt.x && a.pt.y == pt.y && a.filter.pResolve == sgpResolveCollisionUnit_g &&
         a.filter.dwMovers == dword_69B578;
}

}  // namespace

bool PathBatchDefer(CUnit *pUnit, const PathFilter &filter, bool bKilled)
{
  // a turret moves with its unit (CUnit::UpdateMovement), which stands for it
  const bool bCell = CellsWalking();
  if (!g_bWalk || !PathingHyperion() || (gulUnitTypeFlags[pUnit->wType] & 0x10) != 0 ||
      (!bCell && g_items.size() >= ITEMS_MOST))
    return false;
  // PathFollow and sai_path_waypoint as far as their first local search, the unit left as
  // it was: the handler's path given back first where it gives it back (bKilled), the
  // waypoint's flags, and the step through the path's regions
  sai_path *const pPath = pUnit->pPath;
  const BYTE bMoveFlags = pUnit->bMoveFlags;
  CUnit *const pResolve = sgpResolveCollisionUnit_g;
  const DWORD dwMovers = dword_69B578;
  if (bKilled)
    pUnit->pPath = NULL;
  const point16_t ptTarget = pUnit->moveTarget;
  if (!pUnit->sub_48EE40(static_cast<int>(PosPack(ptTarget.x, ptTarget.y))) && (pUnit->dwFlags & 0x100000)) {
    sgpResolveCollisionUnit_g = filter.pResolve;
    dword_69B578 = static_cast<DWORD>(filter.dwMovers);
    pUnit->bMoveFlags = static_cast<BYTE>((bMoveFlags & ~0x40) | 0x10);
    g_bTaking = true;
    g_bTaken = false;
    g_bRefused = false;
    g_taking.nAreas = 0;
    g_taking.pUnit = pUnit;
    g_taking.filter = filter;
    bool bFresh = pUnit->pPath == NULL;
    if (sai_path *p = pUnit->pPath) {
      if (p->c1F + 1 >= p->cRegionCount) {
        path_search_t req;
        ++p->c1F;
        sai_path_from_unit_path(pUnit, p, &req);
        --p->c1F;
        pUnit->pPath = NULL;
        bFresh = true;
        const int nCursor = req.nCursor;
        const int nCount = req.nRegionCount;
        if (nCursor + 1 < nCount && (req.bChainLen == nCount || nCursor + 4 < nCount)) {
          const BOOL bOk = sub_4919B0(&req);
          if ((!bOk || req.nRegionCount != 0) && *reinterpret_cast<short *>(&req.nPathCount) != 0 && bOk)
            bFresh = false;  // a path without a local search
        }
      }
    }
    if (bFresh && !g_bTaken && !g_bRefused) {
      path_search_t req;
      req.pUnit = pUnit;
      req.ptStart.x = pUnit->pSprite->wPosX;
      req.ptStart.y = pUnit->pSprite->wPosY;
      req.ptGoal = ptTarget;
      sub_491210(&req);
    }
    g_bTaking = false;
  }
  pUnit->pPath = pPath;
  pUnit->bMoveFlags = bMoveFlags;
  sgpResolveCollisionUnit_g = pResolve;
  dword_69B578 = dwMovers;
  if (!g_bTaken)
    return false;  // no local search: the handler goes on as it would
  g_bTaken = false;
  g_taking.pResolveAt = pResolve;
  if (bCell) {
    if (t_pCellItems == NULL)
      t_pCellItems = new cell_items_t();
    cell_items_t &c = *t_pCellItems;
    if (c.nWalk != g_nWalk) {
      c.items.clear();
      c.nWalk = g_nWalk;
    }
    c.items.push_back(g_taking);
    c.pStood = pUnit;
    c.nStoodWalk = g_nWalk;
    CellPathWaits(&c, static_cast<int>(c.items.size()) - 1);
    return true;
  }
  g_items.push_back(g_taking);
  ++g_nWaited;
  return true;
}

void PathBatchRefuse()
{
  g_bRefused = true;
}

void PathBatchCellJoin(void *pList, int nItem)
{
  g_items.push_back(static_cast<cell_items_t *>(pList)->items[nItem]);
  ++g_nWaited;
}

int PathBatchAtSearch(path_search_t *pSearch, int nRegion, const point16_t &pt, int *pbOk)
{
  if (g_bTaking) {
    if (pSearch->pUnit != g_taking.pUnit)
      return 0;
    g_taking.search = *pSearch;
    g_taking.nRegion = nRegion;
    g_taking.pt = pt;
    g_bTaken = true;
    return 1;
  }
  if (g_pServe != NULL && !g_bServed && pSearch->pUnit == g_pServe->pUnit) {
    g_bServed = true;
    if (SameRequest(*g_pServe, pSearch, nRegion, pt)) {
      *pSearch = g_pServe->search;
      *pbOk = g_pServe->bOk;
      ++g_nServed;
      return 2;
    }
    ++g_nStale;
  }
  if (CellsWalking())
    return 0;
  if (g_bWalk)
    ++g_nInWalk;
  else if (g_bAfter)
    ++g_nAfter;
  return 0;
}

const PathAreaKept *PathBatchAreaKept(const path_search_t *pSearch)
{
  if (g_pServe == NULL || pSearch->pUnit != g_pServe->pUnit || g_nAreaServed >= g_pServe->nAreas)
    return NULL;
  const PathAreaKept &k = g_pServe->aAreas[g_nAreaServed];
  if (k.ptStart.x != pSearch->ptStart.x || k.ptStart.y != pSearch->ptStart.y || k.ptGoal.x != pSearch->ptGoal.x ||
      k.ptGoal.y != pSearch->ptGoal.y || k.nStartRegion != pSearch->nStartRegion ||
      k.nGoalRegion != pSearch->nGoalRegion) {
    g_nAreaServed = AREAS_MOST;  // its searches go another way: none after it is used
    return NULL;
  }
  ++g_nAreaServed;
  return &k;
}

bool PathBatchAreaCheck()
{
  return g_bAreaCheck;
}

int PathBatchAreaUse(const PathAreaKept *pKept, path_search_t *pSearch)
{
  pSearch->b01C = pKept->b01C;
  pSearch->nNodes = pKept->nNodes;
  pSearch->nQueuePeak = pKept->nQueuePeak;
  memcpy(pSearch->nRegions, pKept->nRegions, pKept->nRegionCount * sizeof(short));
  pSearch->bChainLen = pKept->bChainLen;
  pSearch->nRegionCount = pKept->nRegionCount;
  pSearch->nCursor = pKept->nCursor;
  return pKept->bOk;
}

namespace {

bool AreaSame(const PathAreaKept &k, const path_search_t *pSearch)
{
  return k.ptStart.x == pSearch->ptStart.x && k.ptStart.y == pSearch->ptStart.y && k.ptGoal.x == pSearch->ptGoal.x &&
         k.ptGoal.y == pSearch->ptGoal.y && k.nStartRegion == pSearch->nStartRegion &&
         k.nGoalRegion == pSearch->nGoalRegion;
}

area_last_t *AreaLastOf(const CUnit *pUnit)
{
  if (pUnit == NULL || pUnit < CUnit::Head() || pUnit >= CUnit::Head() + POOL_UNITS_STORE)
    return NULL;
  if (g_areaLast.empty())
    g_areaLast.resize(POOL_UNITS_STORE);
  return &g_areaLast[pUnit - CUnit::Head()];
}
}  // namespace

void PathAreaGameStart()
{
  for (area_last_t &l : g_areaLast)
    l.nKept = 0;
}

const PathAreaKept *PathAreaLast(const path_search_t *pSearch)
{
  if (g_bAreaFixupsOpen)
    return NULL;
  area_last_t *l = AreaLastOf(pSearch->pUnit);
  if (l == NULL)
    return NULL;
  for (int i = 0; i < l->nKept; ++i)
    if (AreaSame(l->a[i], pSearch))
      return &l->a[i];
  return NULL;
}

void PathAreaLastKeep(const path_search_t *pSearch, int bOk)
{
  if (g_bAreaFixupsOpen)
    return;
  area_last_t *l = AreaLastOf(pSearch->pUnit);
  if (l == NULL)
    return;
  int i = 0;
  while (i < l->nKept && !AreaSame(l->a[i], pSearch))
    ++i;
  if (i == l->nKept && l->nKept < 2)
    ++l->nKept;
  if (i >= l->nKept)
    i = l->nKept - 1;
  for (; i > 0; --i)  // the latest first
    l->a[i] = l->a[i - 1];
  PathAreaKept &k = l->a[0];
  k.ptStart = pSearch->ptStart;
  k.ptGoal = pSearch->ptGoal;
  k.nStartRegion = pSearch->nStartRegion;
  k.nGoalRegion = pSearch->nGoalRegion;
  k.bOk = bOk;
  k.b01C = pSearch->b01C;
  k.bChainLen = pSearch->bChainLen;
  k.nNodes = pSearch->nNodes;
  k.nQueuePeak = pSearch->nQueuePeak;
  k.nCursor = pSearch->nCursor;
  k.nRegionCount = pSearch->nRegionCount;
  memcpy(k.nRegions, pSearch->nRegions, k.nRegionCount * sizeof(short));
}

void PathBatchAreaKeep(const path_search_t *pSearch, int bOk, const PathAreaKept *pKept)
{
  if (pKept != NULL) {  // the check's search: the same as the one kept?
    const bool bSame = pKept->bOk == bOk && pKept->b01C == pSearch->b01C && pKept->nNodes == pSearch->nNodes &&
                       pKept->nQueuePeak == pSearch->nQueuePeak && pKept->bChainLen == pSearch->bChainLen &&
                       pKept->nRegionCount == pSearch->nRegionCount && pKept->nCursor == pSearch->nCursor &&
                       memcmp(pKept->nRegions, pSearch->nRegions, pKept->nRegionCount * sizeof(short)) == 0;
    ++g_nAreaChecked;
    if (!bSame)
      ++g_nAreaDiffer;
    if (!bSame || (g_nAreaChecked & 0xFFFF) == 0)
      if (FILE *f = fopen("hyperion_path_area_check.log", "a")) {
        fprintf(f, "%lu region searches checked, %lu differ\n", g_nAreaChecked, g_nAreaDiffer);
        fclose(f);
      }
    return;
  }
  if (!g_bTaking || pSearch->pUnit != g_taking.pUnit || g_taking.nAreas < 0)
    return;
  if (g_taking.nAreas == AREAS_MOST) {
    g_taking.nAreas = -1;
    return;
  }
  PathAreaKept &k = g_taking.aAreas[g_taking.nAreas++];
  k.ptStart = pSearch->ptStart;
  k.ptGoal = pSearch->ptGoal;
  k.nStartRegion = pSearch->nStartRegion;
  k.nGoalRegion = pSearch->nGoalRegion;
  k.bOk = bOk;
  k.b01C = pSearch->b01C;
  k.bChainLen = pSearch->bChainLen;
  k.nNodes = pSearch->nNodes;
  k.nQueuePeak = pSearch->nQueuePeak;
  k.nCursor = pSearch->nCursor;
  k.nRegionCount = pSearch->nRegionCount;
  memcpy(k.nRegions, pSearch->nRegions, k.nRegionCount * sizeof(short));
}

bool PathBatchStood(const CUnit *pUnit)
{
  if (CellsWalking())
    return t_pCellItems != NULL && t_pCellItems->pStood == pUnit && t_pCellItems->nStoodWalk == g_nWalk;
  return g_bWalk && !g_items.empty() && g_items.back().pUnit == pUnit;
}

void PathBatchWalkBegin()
{
  g_items.clear();
  g_bWalk = PathingHyperion();
  ++g_nWalk;
  // each unit's last region searches, which the cells' threads read and keep
  if (g_areaLast.empty())
    g_areaLast.resize(POOL_UNITS_STORE);
}

int PathBatchAnswer()
{
  g_bWalk = false;
  g_bAfter = true;
  const int n = static_cast<int>(g_items.size());
  if (n == 0)
    return 0;
  // a part of a few requests at a time, each thread in a storage of its own; the counters
  // of the other threads' searches are added to the game's after
  const int nPart = 8;
  const int nParts = (n + nPart - 1) / nPart;
  PortWorkersFor(nParts, [nPart, n](int k) {
    PathLocalOwn *pOwn = OwnHere();
    PathLocalOwnUse(pOwn);
    for (int i = k * nPart; i < n && i < (k + 1) * nPart; ++i) {
      item_t &it = g_items[i];
      PathFilterUse(&it.filter);
      it.bOk = LocalPathSearch(&it.search, it.nRegion, it.pt);
      PathFilterUse(NULL);
    }
    PathLocalOwnUse(NULL);
  });
  StatsGather();
  return n;
}

CUnit *PathBatchUnit(int i)
{
  g_pServe = &g_items[i];
  g_bServed = false;
  g_nAreaServed = 0;
  // the handler finds the resolver's unit as it stood: a unit with no path searches with the
  // one an earlier unit of the walk left there
  sgpResolveCollisionUnit_g = g_items[i].pResolveAt;
  return g_items[i].pUnit;
}

void PathBatchDone()
{
  g_pServe = NULL;
  g_items.clear();
  g_bAfter = false;
  if (g_bLog && ++g_nFrames % 240 == 0)
    if (FILE *f = fopen("hyperion_path_batch.log", "a")) {
      fprintf(f, "%u frames: %u waited, %u answered, %u stale; %u searched in the walk, %u after it; %u region "
              "searches, %u answered by a route\n", g_nFrames, g_nWaited, g_nServed, g_nStale, g_nInWalk, g_nAfter,
              g_pathStats.nArea, g_pathStats.nAreaRoute);
      fclose(f);
    }
}
