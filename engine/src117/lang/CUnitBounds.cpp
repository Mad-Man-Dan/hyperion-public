// CUnitBounds.cpp -- unit collision bounds tracking lists: the two position-sort
// orderings, the six primitives that open, close and shift a slot in them, and
// the CUnit members that enter, move and take a unit out of them. Bodies are in
// oracle address order.

#include "oc_data.h"  // Hyperion: OC_VA
#include <string.h>                 // memmove -- the tracking shifts
#include <stdio.h>                  // Hyperion: HYPERION_FINDER_CHECK's log
#include <stdlib.h>                 // Hyperion: getenv
#include <limits.h>                 // Hyperion: INT_MAX
#include <algorithm>                // Hyperion: std::sort
#include <atomic>                   // Hyperion: the largest edge, written from the cells
#include <chrono>                   // Hyperion: how long a death's helper watches
#include <condition_variable>       // Hyperion: and what it sleeps on
#include <mutex>
#include <thread>
#include <vector>                   // Hyperion: FinderGridEdgesSet
#include <emmintrin.h>               // Hyperion: FinderDeletePair's pass

#include "../h/CUnitBounds.h"
#include "../h/CSprite.h"
#include "../h/collide.h"
#include "../h/point16.h"
#include "../h/rect16.h"
#include "../h/CUnit.h"
#include "../gen/globals117.h"
#include "../h/finderidx.h"  // Hyperion: FinderIdx
#include "../h/poollimits.h"
#include "../h/cells.h"      // Hyperion: CellsWalking
#include "../h/findclass.h"  // Hyperion: the classes' units by where they are
#include "../port/loop/port_workers.h"  // Hyperion: FinderCellsSort's passes

// The globals this TU reaches, each dual-spelled under its own #ifdef rather
// than one guard over the block. CUnit__nSorted is the live entry count and is
// reset with the two arrays; their entry type lives in CUnitBounds.h, next to the
// six tracking functions that take one.
#ifndef OC_DLL_MODE
extern pos_sort_ent_t g_pos_sort_x[POOL_FINDER_STORE];
#endif
#ifdef OC_DLL_MODE
#define g_pos_sort_x (reinterpret_cast<pos_sort_ent_t *>(OC_VA(0x5C99B8u)))
#endif
#ifndef OC_DLL_MODE
extern pos_sort_ent_t g_pos_sort_y[POOL_FINDER_STORE];
#endif
#ifdef OC_DLL_MODE
#define g_pos_sort_y (reinterpret_cast<pos_sort_ent_t *>(OC_VA(0x5D03F8u)))
#endif
#ifndef OC_DLL_MODE
extern rect16_t gUnitBoundBox[228] OC_UNALIGNED;
#endif
#ifdef OC_DLL_MODE
#define gUnitBoundBox (reinterpret_cast<rect16_t *>(OC_VA(0x522C38u)))
#endif
#ifdef OC_DLL_MODE
#define CUnit__nSorted (*reinterpret_cast<DWORD *>(OC_VA(0x5C99B0u)))
#else
extern DWORD CUnit__nSorted;
#endif

// CUnit +0x13C/+0x140/+0x144/+0x148, the four DWORD indices into those arrays,
// reached by offset because CUnit.h still spells the range `_unmapped_138[0x18]`
// (the derivation is recorded on that placeholder). Same spelling as
// collide.cpp so the two TUs read the field the same way.
// Hyperion: through finderidx.h's table
#define UNIT_BOUND_LEFT(u)   FinderIdx(u, 0)
#define UNIT_BOUND_RIGHT(u)  FinderIdx(u, 1)
#define UNIT_BOUND_TOP(u)    FinderIdx(u, 2)
#define UNIT_BOUND_BOTTOM(u) FinderIdx(u, 3)

// Hyperion: the orderings' sides (CUnitBounds.h)
finder_side_t g_finder_side_x[POOL_FINDER_STORE];
finder_side_t g_finder_side_y[POOL_FINDER_STORE];
bool g_bFinderSideCheck = getenv("HYPERION_FINDER_CHECK") != NULL;

// the grid (FinderGridRect): each unit's extent, layer and square, by one-based id, and each
// square's first unit. A unit is filed by its top left corner, so a query reaches back by the
// widest and tallest unit of a layer: units up to 48 pixels a side in squares of 64, the
// larger ones (buildings, the largest flyers) in squares of 128, so a crowd's queries are not
// grown by a building's width. Every query filters its units exactly, so which squares it
// walks changes how fast it is, never its answer.
enum { FINDER_SMALL_MOST = 48 };
struct finder_layer_t {
  int nShift, nSide;
  int *pGrid;
  // each square's owners, folded to 64 bits (slot p as bit p & 63): every owner of its units
  // is in it, and an owner that has left may stay until the square's next unit leaves
  unsigned long long *pOwners;
  int nMostW, nMostH;  // the widest and tallest unit filed in it since the map began
};
struct finder_cell_t {
  int nLeft, nRight, nTop, nBottom;
  int nCell;  // its square + 1, 0 none
  int nPrev, nNext;
  int nLayer;
  int nOwner;  // its owner when it was filed, or since SetPlayer
};
static finder_cell_t g_finderUnit[POOL_UNITS_STORE + 1];
// Each unit's next in its square and its owner again, 8 bytes a unit: a walk that passes most
// of a square's units over by their owner follows these and reads the record of a unit it keeps.
struct finder_link_t {
  int nNext, nOwner;
};
static finder_link_t g_finderLink[POOL_UNITS_STORE + 1];
static inline void FinderLinkSet(int nId)
{
  g_finderLink[nId].nNext = g_finderUnit[nId].nNext;
  g_finderLink[nId].nOwner = g_finderUnit[nId].nOwner;
}
static int g_finderGridSmall[512 * 512];
static int g_finderGridLarge[256 * 256];
static unsigned long long g_finderOwnersSmall[512 * 512];
static unsigned long long g_finderOwnersLarge[256 * 256];
static finder_layer_t g_finderLayer[2] = {{6, 512, g_finderGridSmall, g_finderOwnersSmall, 0, 0},
                                          {7, 256, g_finderGridLarge, g_finderOwnersLarge, 0, 0}};

// the fold FinderOwnersOf gives, which SurveyTargets also spells out
static inline unsigned long long FinderOwnerBit(int nOwner)
{
  return 1ull << (nOwner & 63);
}
static std::atomic<int> g_nFinderMostAbs;  // the largest magnitude of an edge since the map began

static int FinderGridSquare(const finder_layer_t &l, int n)
{
  n >>= l.nShift;
  return n < 0 ? 0 : n >= l.nSide ? l.nSide - 1 : n;
}

static void FinderGridTake(int nId)
{
  finder_cell_t &u = g_finderUnit[nId];
  if (u.nCell == 0)
    return;
  if (u.nPrev != 0) {
    g_finderUnit[u.nPrev].nNext = u.nNext;
    FinderLinkSet(u.nPrev);
  } else {
    g_finderLayer[u.nLayer].pGrid[u.nCell - 1] = u.nNext;
  }
  if (u.nNext != 0)
    g_finderUnit[u.nNext].nPrev = u.nPrev;
  // the square's owners from the units left in it
  finder_layer_t &l = g_finderLayer[u.nLayer];
  unsigned long long q = 0;
  for (int n = l.pGrid[u.nCell - 1]; n != 0; n = g_finderLink[n].nNext)
    q |= FinderOwnerBit(g_finderLink[n].nOwner);
  l.pOwners[u.nCell - 1] = q;
  u.nCell = u.nPrev = u.nNext = 0;
  FinderLinkSet(nId);
}

static void FinderGridPut(int nId, int nLeft, int nRight, int nTop, int nBottom)
{
  finder_cell_t &u = g_finderUnit[nId];
  u.nLeft = nLeft;
  u.nRight = nRight;
  u.nTop = nTop;
  u.nBottom = nBottom;
  const int nLayer = nRight - nLeft <= FINDER_SMALL_MOST && nBottom - nTop <= FINDER_SMALL_MOST ? 0 : 1;
  finder_layer_t &l = g_finderLayer[nLayer];
  // a unit moving keeps its size, so no cell's walk writes these
  if (nRight - nLeft > l.nMostW)
    l.nMostW = nRight - nLeft;
  if (nBottom - nTop > l.nMostH)
    l.nMostH = nBottom - nTop;
  const int anEdge[4] = {nLeft, nRight, nTop, nBottom};
  for (int k = 0; k < 4; ++k) {
    const int nAbs = anEdge[k] < 0 ? -anEdge[k] : anEdge[k];
    // the greatest whichever thread's cell writes it last
    for (int nMost = g_nFinderMostAbs.load(std::memory_order_relaxed);
         nAbs > nMost && !g_nFinderMostAbs.compare_exchange_weak(nMost, nAbs, std::memory_order_relaxed);) {
    }
  }
  const int nCell = FinderGridSquare(l, nTop) * l.nSide + FinderGridSquare(l, nLeft) + 1;
  const int nOwner = CUnit::Head()[nId - 1].bPlayer;
  if (u.nCell == nCell && u.nLayer == nLayer) {
    if (u.nOwner != nOwner) {
      u.nOwner = nOwner;
      FinderLinkSet(nId);
      l.pOwners[nCell - 1] |= FinderOwnerBit(nOwner);
    }
    return;
  }
  FinderGridTake(nId);
  u.nCell = nCell;
  u.nLayer = nLayer;
  u.nOwner = nOwner;
  l.pOwners[nCell - 1] |= FinderOwnerBit(nOwner);
  u.nPrev = 0;
  u.nNext = l.pGrid[nCell - 1];
  if (u.nNext != 0)
    g_finderUnit[u.nNext].nPrev = nId;
  l.pGrid[nCell - 1] = nId;
  FinderLinkSet(nId);
  // a class's cells are whole squares of either layer, so a unit that keeps its square keeps its cell
  FindClassFiled(nId - 1, nLeft, nTop);
}

bool FinderGridCorner(int nId, int *pnLeft, int *pnTop)
{
  const finder_cell_t &u = g_finderUnit[nId];
  if (u.nCell == 0)
    return false;
  *pnLeft = u.nLeft;
  *pnTop = u.nTop;
  return true;
}

static void FinderGridClear()
{
  memset(g_finderGridSmall, 0, sizeof g_finderGridSmall);
  memset(g_finderGridLarge, 0, sizeof g_finderGridLarge);
  memset(g_finderOwnersSmall, 0, sizeof g_finderOwnersSmall);
  memset(g_finderOwnersLarge, 0, sizeof g_finderOwnersLarge);
  memset(g_finderUnit, 0, sizeof g_finderUnit);
  memset(g_finderLink, 0, sizeof g_finderLink);
  for (finder_layer_t &l : g_finderLayer)
    l.nMostW = l.nMostH = 0;
  g_nFinderMostAbs = 0;
  FindClassDirty();  // the classes' cells are made again from the grid when next wanted
}

int FinderMostAbs()
{
  return g_nFinderMostAbs.load(std::memory_order_relaxed);
}

// The squares of a layer FinderGridEdges walks for a query, false for none.
static bool FinderEdgesSquares(const finder_layer_t &l, int bY, int bHigh, int nFrom, int nTo, int nOtherLo,
                               int nOtherHi, int *pcx0, int *pcx1, int *pcy0, int *pcy1)
{
  int nLeft0, nLeft1, nTop0, nTop1;
  if (bY) {
    nTop0 = bHigh ? nFrom - l.nMostH : nFrom;
    nTop1 = nTo;
    nLeft0 = nOtherLo - l.nMostW;
    nLeft1 = nOtherHi;
  } else {
    nLeft0 = bHigh ? nFrom - l.nMostW : nFrom;
    nLeft1 = nTo;
    nTop0 = nOtherLo - l.nMostH;
    nTop1 = nOtherHi;
  }
  if (nLeft0 > nLeft1 || nTop0 > nTop1)
    return false;
  *pcx0 = FinderGridSquare(l, nLeft0);
  *pcx1 = FinderGridSquare(l, nLeft1);
  *pcy0 = FinderGridSquare(l, nTop0);
  *pcy1 = FinderGridSquare(l, nTop1);
  return true;
}

static int FinderEdgeIndex(int nId, int bY, int bHigh)
{
  CUnit *pUnit = CUnit::Head() + (nId - 1);
  return bY ? (bHigh ? UNIT_BOUND_BOTTOM(pUnit) : UNIT_BOUND_TOP(pUnit))
            : (bHigh ? UNIT_BOUND_RIGHT(pUnit) : UNIT_BOUND_LEFT(pUnit));
}

static int FinderEdgeOf(const finder_cell_t &u, int bY, int bHigh)
{
  return bY ? (bHigh ? u.nBottom : u.nTop) : (bHigh ? u.nRight : u.nLeft);
}

int FinderGridEdges(int bY, int bHigh, int nFrom, int nTo, int nOtherLo, int nOtherHi, int *pOut)
{
  int n = 0;
  for (const finder_layer_t &l : g_finderLayer) {
    int cx0, cx1, cy0, cy1;
    if (!FinderEdgesSquares(l, bY, bHigh, nFrom, nTo, nOtherLo, nOtherHi, &cx0, &cx1, &cy0, &cy1))
      continue;
    for (int cy = cy0; cy <= cy1; ++cy)
      for (int cx = cx0; cx <= cx1; ++cx)
        for (int nId = l.pGrid[cy * l.nSide + cx]; nId != 0; nId = g_finderUnit[nId].nNext) {
          const int nEdge = FinderEdgeOf(g_finderUnit[nId], bY, bHigh);
          if (nEdge < nFrom || nEdge > nTo)
            continue;
          pOut[n++] = FinderEdgeIndex(nId, bY, bHigh);
        }
  }
  std::sort(pOut, pOut + n);
  return n;
}

void FinderGridEdgesSet(const finder_edges_t *pQuery, int nQueries, int *const *ppOut, int *pnOut)
{
  enum { MOST = 8 };
  if (nQueries > MOST) {
    for (int q = 0; q < nQueries; ++q) {
      const finder_edges_t &e = pQuery[q];
      pnOut[q] = FinderGridEdges(e.bY, e.bHigh, e.nFrom, e.nTo, e.nOtherLo, e.nOtherHi, ppOut[q]);
    }
    return;
  }
  for (int q = 0; q < nQueries; ++q)
    pnOut[q] = 0;
  for (const finder_layer_t &l : g_finderLayer) {
    int acx0[MOST], acx1[MOST], acy0[MOST], acy1[MOST];
    bool abAny[MOST];
    int ux0 = l.nSide, ux1 = -1, uy0 = l.nSide, uy1 = -1;
    for (int q = 0; q < nQueries; ++q) {
      const finder_edges_t &e = pQuery[q];
      abAny[q] = FinderEdgesSquares(l, e.bY, e.bHigh, e.nFrom, e.nTo, e.nOtherLo, e.nOtherHi, &acx0[q], &acx1[q],
                                    &acy0[q], &acy1[q]);
      if (!abAny[q])
        continue;
      ux0 = (std::min)(ux0, acx0[q]);
      ux1 = (std::max)(ux1, acx1[q]);
      uy0 = (std::min)(uy0, acy0[q]);
      uy1 = (std::max)(uy1, acy1[q]);
    }
    // each unit of the squares once, tested against every query: a unit is filed in one
    // square, so a query's entries from its own squares are FinderGridEdges' set for it
    for (int cy = uy0; cy <= uy1; ++cy)
      for (int cx = ux0; cx <= ux1; ++cx)
        for (int nId = l.pGrid[cy * l.nSide + cx]; nId != 0; nId = g_finderUnit[nId].nNext) {
          const finder_cell_t &u = g_finderUnit[nId];
          for (int q = 0; q < nQueries; ++q) {
            if (!abAny[q] || cx < acx0[q] || cx > acx1[q] || cy < acy0[q] || cy > acy1[q])
              continue;
            const finder_edges_t &e = pQuery[q];
            const int nEdge = FinderEdgeOf(u, e.bY, e.bHigh);
            if (nEdge < e.nFrom || nEdge > e.nTo)
              continue;
            ppOut[q][pnOut[q]++] = FinderEdgeIndex(nId, e.bY, e.bHigh);
          }
        }
  }
  for (int q = 0; q < nQueries; ++q)
    std::sort(ppOut[q], ppOut[q] + pnOut[q]);
}

int FinderGridEntries(int nX0, int nX1, int nY0, int nY1, finder_kept_t *pOut)
{
  int n = 0;
  for (const finder_layer_t &l : g_finderLayer) {
    // an entry in a span has its coordinate between the span's first and last, the orderings
    // being in order, so the unit's top left corner is within the layer's widest and tallest
    const int nLeft0 = g_pos_sort_x[nX0].nCoord - l.nMostW, nLeft1 = g_pos_sort_x[nX1 - 1].nCoord;
    const int nTop0 = g_pos_sort_y[nY0].nCoord - l.nMostH, nTop1 = g_pos_sort_y[nY1 - 1].nCoord;
    const int cx0 = FinderGridSquare(l, nLeft0), cx1 = FinderGridSquare(l, nLeft1);
    const int cy0 = FinderGridSquare(l, nTop0), cy1 = FinderGridSquare(l, nTop1);
    for (int cy = cy0; cy <= cy1; ++cy)
      for (int cx = cx0; cx <= cx1; ++cx)
        for (int nId = l.pGrid[cy * l.nSide + cx]; nId != 0; nId = g_finderUnit[nId].nNext) {
          CUnit *pUnit = CUnit::Head() + (nId - 1);
          const int nL = UNIT_BOUND_LEFT(pUnit), nR = UNIT_BOUND_RIGHT(pUnit);
          const bool bL = nL >= nX0 && nL < nX1, bR = nR >= nX0 && nR < nX1;
          if (!bL && !bR)
            continue;
          const int nT = UNIT_BOUND_TOP(pUnit), nB = UNIT_BOUND_BOTTOM(pUnit);
          if (!(nT >= nY0 && nT < nY1) && !(nB >= nY0 && nB < nY1))
            continue;
          pOut[n].nKey = bL && bR ? (nL < nR ? nL : nR) : bL ? nL : nR;
          pOut[n].nId = nId;
          ++n;
        }
  }
  return n;
}

int FinderGridRect(int nLeft, int nTop, int nRight, int nBottom, finder_kept_t *pOut,
                   const finder_owners_t *pOwners)
{
  int n = 0;
  for (const finder_layer_t &l : g_finderLayer) {
    const int cx0 = FinderGridSquare(l, nLeft - l.nMostW), cx1 = FinderGridSquare(l, nRight - 1);
    const int cy0 = FinderGridSquare(l, nTop - l.nMostH), cy1 = FinderGridSquare(l, nBottom - 1);
    for (int cy = cy0; cy <= cy1; ++cy)
      for (int cx = cx0; cx <= cx1; ++cx) {
        if (pOwners != NULL && !(l.pOwners[cy * l.nSide + cx] & pOwners->qFold))
          continue;
        for (int nId = l.pGrid[cy * l.nSide + cx]; nId != 0; nId = g_finderLink[nId].nNext) {
          if (pOwners != NULL && (pOwners->nOnly >= 0 ? g_finderLink[nId].nOwner != pOwners->nOnly
                                                      : !pOwners->abKeep[g_finderLink[nId].nOwner & 255]))
            continue;
          const finder_cell_t &u = g_finderUnit[nId];
          const bool bLeft = u.nLeft >= nLeft && u.nLeft < nRight;
          const bool bRight = u.nRight >= nLeft && u.nRight < nRight;
          if ((!bLeft && !bRight) || u.nBottom < nTop || u.nTop >= nBottom)
            continue;
          CUnit *pUnit = CUnit::Head() + (nId - 1);
          if (pOwners != NULL && pOwners->dwFlags != 0 && !(pUnit->dwFlags & pOwners->dwFlags))
            continue;
          int nKey = bLeft ? UNIT_BOUND_LEFT(pUnit) : UNIT_BOUND_RIGHT(pUnit);
          if (bLeft && bRight && UNIT_BOUND_RIGHT(pUnit) < nKey)
            nKey = UNIT_BOUND_RIGHT(pUnit);
          pOut[n].nKey = nKey;
          pOut[n].nId = nId;
          ++n;
        }
      }
  }
  return n;
}

int FinderGridAround(CUnit *pSelf, int nArg0, int nArg1, CUnit **ppOut)
{
  const int nR = UNIT_BOUND_RIGHT(pSelf), nL = UNIT_BOUND_LEFT(pSelf);
  const int nB = UNIT_BOUND_BOTTOM(pSelf), nT = UNIT_BOUND_TOP(pSelf);
  const int nSelf = static_cast<int>(pSelf - CUnit::Head()) + 1;
  const int sR = g_pos_sort_x[nR].nCoord, sL = g_pos_sort_x[nL].nCoord;
  const int sB = g_pos_sort_y[nB].nCoord, sT = g_pos_sort_y[nT].nCoord;
  // the walks' limits, in their two-byte arithmetic: right, left, down, up; the x walks keep a
  // unit whose top and bottom reach over the band from yLo to yHi, the y walks one whose sides
  // reach over this unit's own
  const short lim1 = static_cast<short>(nArg0 + sR), lim2 = static_cast<short>(sL - nArg0);
  const short lim3 = static_cast<short>(nArg1 + sB), lim4 = static_cast<short>(sT - nArg1);
  const short yLo = static_cast<short>(sT - nArg1), yHi = static_cast<short>(sB + nArg1);
  // the squares from the limits unwrapped: a limit that wraps past two bytes only ends a walk
  // sooner, so the units near enough are always among these
  const int gx0 = sL - nArg0, gx1 = sR + nArg0, gy0 = sT - nArg1, gy1 = sB + nArg1;
  static std::vector<std::pair<long long, CUnit *>> s_met;
  s_met.clear();
  const long long SCAN = 1LL << 32;
  for (const finder_layer_t &l : g_finderLayer) {
    const int cx0 = FinderGridSquare(l, gx0 - l.nMostW), cx1 = FinderGridSquare(l, gx1);
    const int cy0 = FinderGridSquare(l, gy0 - l.nMostH), cy1 = FinderGridSquare(l, gy1);
    for (int cy = cy0; cy <= cy1; ++cy)
      for (int cx = cx0; cx <= cx1; ++cx)
        for (int nId = l.pGrid[cy * l.nSide + cx]; nId != 0; nId = g_finderUnit[nId].nNext) {
          const finder_cell_t &u = g_finderUnit[nId];
          if (nId == nSelf || u.nLeft > gx1 || u.nRight < gx0 || u.nTop > gy1 || u.nBottom < gy0)
            continue;
          CUnit *pUnit = CUnit::Head() + (nId - 1);
          const int anX[2] = {UNIT_BOUND_LEFT(pUnit), UNIT_BOUND_RIGHT(pUnit)};
          const int anY[2] = {UNIT_BOUND_TOP(pUnit), UNIT_BOUND_BOTTOM(pUnit)};
          if (g_pos_sort_y[anY[1]].nCoord >= yLo && g_pos_sort_y[anY[0]].nCoord < yHi)
            for (int i : anX) {
              if (i > nR && g_pos_sort_x[i].nCoord < lim1)
                s_met.push_back(std::make_pair(0 * SCAN + i, pUnit));
              if (i < nL && g_pos_sort_x[i].nCoord >= lim2)
                s_met.push_back(std::make_pair(1 * SCAN + (SCAN - 1 - i), pUnit));
            }
          if (g_pos_sort_x[anX[1]].nCoord >= static_cast<short>(sL) && g_pos_sort_x[anX[0]].nCoord < static_cast<short>(sR))
            for (int i : anY) {
              if (i > nB && g_pos_sort_y[i].nCoord < lim3)
                s_met.push_back(std::make_pair(2 * SCAN + i, pUnit));
              if (i < nT && g_pos_sort_y[i].nCoord >= lim4)
                s_met.push_back(std::make_pair(3 * SCAN + (SCAN - 1 - i), pUnit));
            }
        }
  }
  std::sort(s_met.begin(), s_met.end(),
            [](const std::pair<long long, CUnit *> &a, const std::pair<long long, CUnit *> &b) { return a.first < b.first; });
  for (size_t k = 0; k < s_met.size(); ++k)
    ppOut[k] = s_met[k].second;
  return static_cast<int>(s_met.size());
}

bool FinderRowsMeet(int nTop, int nBottom)
{
  const int nY = SearchFinder(g_pos_sort_y, nTop, 1);
  return nY < static_cast<int>(CUnit__nSorted) && g_pos_sort_y[nY].nCoord < nBottom;
}

int FinderWalkKey(CUnit *pUnit, int nLeft, int nRight)
{
  const int nL = UNIT_BOUND_LEFT(pUnit), nR = UNIT_BOUND_RIGHT(pUnit);
  const int cl = g_pos_sort_x[nL].nCoord, cr = g_pos_sort_x[nR].nCoord;
  const bool bLeft = cl >= nLeft && cl < nRight, bRight = cr >= nLeft && cr < nRight;
  int nKey = bLeft ? nL : nR;
  if (bLeft && bRight && nR < nKey)
    nKey = nR;
  return nKey;
}

void FinderGridOwner(CUnit *pUnit)
{
  const int nId = static_cast<int>(pUnit - CUnit::Head()) + 1;
  finder_cell_t &u = g_finderUnit[nId];
  if (u.nCell == 0 || u.nOwner == pUnit->bPlayer)
    return;
  u.nOwner = pUnit->bPlayer;
  FinderLinkSet(nId);
  g_finderLayer[u.nLayer].pOwners[u.nCell - 1] |= FinderOwnerBit(u.nOwner);
}

unsigned long long FinderOwnersOf(int nSlot)
{
  return FinderOwnerBit(nSlot);
}

void FinderGridRectEachClip(int nLeft, int nTop, int nRight, int nBottom, const int anClip[4],
                            unsigned long long qOwners, void (*pfn)(CUnit *, void *), void *pv)
{
  const int nX0 = anClip[0] > nLeft ? anClip[0] : nLeft, nX1 = anClip[2] < nRight - 1 ? anClip[2] : nRight - 1;
  const int nY0 = anClip[1] > nTop ? anClip[1] : nTop, nY1 = anClip[3] < nBottom - 1 ? anClip[3] : nBottom - 1;
  for (const finder_layer_t &l : g_finderLayer) {
    const int cx0 = FinderGridSquare(l, nX0 - l.nMostW), cx1 = FinderGridSquare(l, nX1);
    const int cy0 = FinderGridSquare(l, nY0 - l.nMostH), cy1 = FinderGridSquare(l, nY1);
    for (int cy = cy0; cy <= cy1; ++cy)
      for (int cx = cx0; cx <= cx1; ++cx) {
        if (!(l.pOwners[cy * l.nSide + cx] & qOwners) && !g_bFinderSideCheck)
          continue;
        for (int nId = l.pGrid[cy * l.nSide + cx]; nId != 0; nId = g_finderUnit[nId].nNext) {
          const finder_cell_t &u = g_finderUnit[nId];
          if (g_bFinderSideCheck) {
            // the square's owners hold each unit's, and each unit's is its own
            CUnit *pUnit = CUnit::Head() + (nId - 1);
            const bool bOwners = (l.pOwners[cy * l.nSide + cx] & FinderOwnerBit(u.nOwner)) != 0;
            if (!bOwners || u.nOwner != pUnit->bPlayer) {
              static unsigned s_nLogged;
              if (s_nLogged++ < 32)
                if (FILE *f = fopen("hyperion_finder_check.log", "a")) {
                  fprintf(f, "FinderGridRectEachClip: unit %d filed for %d, owned by %d, in the square's owners %d\n",
                          nId, u.nOwner, pUnit->bPlayer, bOwners);
                  fclose(f);
                }
            }
          }
          if (u.nRight < anClip[0] || u.nLeft > anClip[2] || u.nBottom < anClip[1] || u.nTop > anClip[3])
            continue;
          const bool bLeft = u.nLeft >= nLeft && u.nLeft < nRight;
          const bool bRight = u.nRight >= nLeft && u.nRight < nRight;
          if ((!bLeft && !bRight) || u.nBottom < nTop || u.nTop >= nBottom)
            continue;
          pfn(CUnit::Head() + (nId - 1), pv);
        }
      }
  }
}

void FinderGridRectEach(int nLeft, int nTop, int nRight, int nBottom, void (*pfn)(CUnit *, void *), void *pv,
                        const finder_owners_t *pOwners)
{
  for (const finder_layer_t &l : g_finderLayer) {
    const int cx0 = FinderGridSquare(l, nLeft - l.nMostW), cx1 = FinderGridSquare(l, nRight - 1);
    const int cy0 = FinderGridSquare(l, nTop - l.nMostH), cy1 = FinderGridSquare(l, nBottom - 1);
    for (int cy = cy0; cy <= cy1; ++cy)
      for (int cx = cx0; cx <= cx1; ++cx) {
        if (pOwners != NULL && !(l.pOwners[cy * l.nSide + cx] & pOwners->qFold))
          continue;
        for (int nId = l.pGrid[cy * l.nSide + cx]; nId != 0; nId = g_finderLink[nId].nNext) {
          if (pOwners != NULL && (pOwners->nOnly >= 0 ? g_finderLink[nId].nOwner != pOwners->nOnly
                                                      : !pOwners->abKeep[g_finderLink[nId].nOwner & 255]))
            continue;
          const finder_cell_t &u = g_finderUnit[nId];
          const bool bLeft = u.nLeft >= nLeft && u.nLeft < nRight;
          const bool bRight = u.nRight >= nLeft && u.nRight < nRight;
          if ((!bLeft && !bRight) || u.nBottom < nTop || u.nTop >= nBottom)
            continue;
          CUnit *pUnit = CUnit::Head() + (nId - 1);
          if (pOwners != NULL && pOwners->dwFlags != 0 && !(pUnit->dwFlags & pOwners->dwFlags))
            continue;
          pfn(pUnit, pv);
        }
      }
  }
}

// Hyperion: each square's pathing regions (FinderGridRegionEach). A unit is filed by its box's
// top left corner and its position lies in its box, so the positions of a square's units lie
// from the square's corner to its far side and the layer's widest and tallest box past it. A
// square's regions are those of the map's tiles under those pixels: the one region and 1 when
// there is one alone, 0xFFFF for more, 0 while not made, and each region folded to a bit
// (the region & 63). An edge square takes what lies past the grid, so it holds any region.
WORD __fastcall GetRegion_CUnit(CUnit *pUnit);
static WORD g_finderRegionSmall[512 * 512], g_finderRegionLarge[256 * 256];
static unsigned long long g_finderRegionsSmall[512 * 512], g_finderRegionsLarge[256 * 256];
static WORD *const g_finderRegionOne[2] = {g_finderRegionSmall, g_finderRegionLarge};
static unsigned long long *const g_finderRegionFold[2] = {g_finderRegionsSmall, g_finderRegionsLarge};
static int g_anFinderRegionMost[2][2] = {{-1, -1}, {-1, -1}};  // the widest and tallest each layer's were made with

unsigned g_dwRegionsWritten;

void FinderRegionTagsForget()
{
  ++g_dwRegionsWritten;
  for (int nLayer = 0; nLayer < 2; ++nLayer)
    g_anFinderRegionMost[nLayer][0] = g_anFinderRegionMost[nLayer][1] = -1;
}

static WORD FinderRegionTag(int nLayer, int cx, int cy)
{
  const finder_layer_t &l = g_finderLayer[nLayer];
  const int nSq = cy * l.nSide + cx;
  WORD wOne = g_finderRegionOne[nLayer][nSq];
  if (wOne != 0)
    return wOne;
  unsigned long long qFold = ~0ull;
  wOne = 0xFFFF;
  if (cx > 0 && cy > 0 && cx < l.nSide - 1 && cy < l.nSide - 1) {
    const int nX0 = cx << l.nShift, nY0 = cy << l.nShift;
    const int nOne = GetRegionsOfRect(nX0, nY0, nX0 + (1 << l.nShift) - 1 + l.nMostW,
                                      nY0 + (1 << l.nShift) - 1 + l.nMostH, &qFold);
    if (qFold == 0)
      qFold = ~0ull;  // off the map: nothing is known of a unit filed here
    else if (nOne >= 0)
      wOne = static_cast<WORD>(nOne + 1);
  }
  g_finderRegionFold[nLayer][nSq] = qFold;
  g_finderRegionOne[nLayer][nSq] = wOne;
  return wOne;
}

void FinderGridRegionEach(int nLeft, int nTop, int nRight, int nBottom, int nRegion, void (*pfn)(CUnit *, void *),
                          void *pv, const finder_owners_t *pOwners)
{
  for (int nLayer = 0; nLayer < 2; ++nLayer) {
    const finder_layer_t &l = g_finderLayer[nLayer];
    // a wider or taller box than the squares' regions were made with: they are made again
    if (g_anFinderRegionMost[nLayer][0] != l.nMostW || g_anFinderRegionMost[nLayer][1] != l.nMostH) {
      memset(g_finderRegionOne[nLayer], 0, sizeof(WORD) * l.nSide * l.nSide);
      g_anFinderRegionMost[nLayer][0] = l.nMostW;
      g_anFinderRegionMost[nLayer][1] = l.nMostH;
    }
    const int cx0 = FinderGridSquare(l, nLeft - l.nMostW), cx1 = FinderGridSquare(l, nRight - 1);
    const int cy0 = FinderGridSquare(l, nTop - l.nMostH), cy1 = FinderGridSquare(l, nBottom - 1);
    for (int cy = cy0; cy <= cy1; ++cy)
      for (int cx = cx0; cx <= cx1; ++cx) {
        const int nSq = cy * l.nSide + cx;
        if (l.pGrid[nSq] == 0 || (pOwners != NULL && !(l.pOwners[nSq] & pOwners->qFold)))
          continue;
        const WORD wOne = FinderRegionTag(nLayer, cx, cy);
        if (wOne != 0xFFFF ? wOne != nRegion + 1 : !(g_finderRegionFold[nLayer][nSq] & (1ull << (nRegion & 63))))
          continue;
        for (int nId = l.pGrid[nSq]; nId != 0; nId = g_finderLink[nId].nNext) {
          if (pOwners != NULL && (pOwners->nOnly >= 0 ? g_finderLink[nId].nOwner != pOwners->nOnly
                                                      : !pOwners->abKeep[g_finderLink[nId].nOwner & 255]))
            continue;
          const finder_cell_t &u = g_finderUnit[nId];
          const bool bLeft = u.nLeft >= nLeft && u.nLeft < nRight;
          const bool bRight = u.nRight >= nLeft && u.nRight < nRight;
          if ((!bLeft && !bRight) || u.nBottom < nTop || u.nTop >= nBottom)
            continue;
          CUnit *pUnit = CUnit::Head() + (nId - 1);
          if (pOwners != NULL && pOwners->dwFlags != 0 && !(pUnit->dwFlags & pOwners->dwFlags))
            continue;
          if (wOne == 0xFFFF && GetRegion_CUnit(pUnit) != nRegion)
            continue;
          pfn(pUnit, pv);
        }
      }
  }
}

// Hyperion: the finder while the movement walk is in cells (cells.h). The orderings' entries
// hold each unit's coordinates as it moves, but are not kept in order until the cells are done
// (FinderCellsCommit), so the searches below take their units from the grid, whose records are
// kept, and put them in the order of an entry's coordinate and then its index as the walk began:
// the order the orderings' walks give when nothing has moved.
namespace {

struct cell_met_t {
  long long nKey;
  CUnit *pUnit;
};

inline long long CellKey(int nCoord, int nIdx)
{
  return (static_cast<long long>(nCoord) << 32) + nIdx;
}

std::vector<cell_met_t> &CellMet()
{
  static thread_local std::vector<cell_met_t> t_met;
  t_met.clear();
  return t_met;
}

int CellMetOut(std::vector<cell_met_t> &met, size_t nFrom, bool bDown, CUnit **ppOut)
{
  if (bDown)
    std::sort(met.begin() + nFrom, met.end(), [](const cell_met_t &a, const cell_met_t &b) { return a.nKey > b.nKey; });
  else
    std::sort(met.begin() + nFrom, met.end(), [](const cell_met_t &a, const cell_met_t &b) { return a.nKey < b.nKey; });
  int n = 0;
  for (size_t k = nFrom; k < met.size(); ++k)
    ppOut[n++] = met[k].pUnit;
  return n;
}

// each unit of the squares a box of extents reaches, once
template <class F>
inline void CellEach(int nLeft, int nTop, int nRight, int nBottom, F fn)
{
  for (const finder_layer_t &l : g_finderLayer) {
    const int cx0 = FinderGridSquare(l, nLeft - l.nMostW), cx1 = FinderGridSquare(l, nRight);
    const int cy0 = FinderGridSquare(l, nTop - l.nMostH), cy1 = FinderGridSquare(l, nBottom);
    for (int cy = cy0; cy <= cy1; ++cy)
      for (int cx = cx0; cx <= cx1; ++cx)
        for (int nId = l.pGrid[cy * l.nSide + cx]; nId != 0; nId = g_finderUnit[nId].nNext)
          fn(nId, g_finderUnit[nId]);
  }
}

}  // namespace

int FinderLargeMost()
{
  return (std::max)(g_finderLayer[1].nMostW, g_finderLayer[1].nMostH);
}

int FinderWidest()
{
  int nMost = FINDER_SMALL_MOST;
  for (const finder_layer_t &l : g_finderLayer)
    nMost = (std::max)(nMost, (std::max)(l.nMostW, l.nMostH));
  return nMost;
}

// GetUnitsInMoveSweep's: the entries a move by (nDx, nDy) passes, the x walk's then the y walk's.
int FinderCellSweep(CUnit *pSelf, int nDx, int nDy, CUnit **ppOut)
{
  const int nSelf = static_cast<int>(pSelf - CUnit::Head()) + 1;
  const finder_cell_t s = g_finderUnit[nSelf];
  if (s.nCell == 0 || (nDx == 0 && nDy == 0))
    return 0;
  std::vector<cell_met_t> &met = CellMet();
  int n = 0;
  if (nDx != 0) {
    const int nFrom = nDx > 0 ? s.nRight : s.nLeft + nDx, nTo = nDx > 0 ? s.nRight + nDx : s.nLeft;
    const int nLow = s.nTop + nDy, nHigh = s.nBottom + nDy;
    CellEach(nFrom, nLow, nTo, nHigh, [&](int nId, const finder_cell_t &u) {
      if (nId == nSelf || u.nBottom < nLow || u.nTop > nHigh)
        return;
      CUnit *pUnit = CUnit::Head() + (nId - 1);
      if (u.nLeft >= nFrom && u.nLeft <= nTo)
        met.push_back({CellKey(u.nLeft, UNIT_BOUND_LEFT(pUnit)), pUnit});
      if (u.nRight >= nFrom && u.nRight <= nTo)
        met.push_back({CellKey(u.nRight, UNIT_BOUND_RIGHT(pUnit)), pUnit});
    });
    n = CellMetOut(met, 0, nDx < 0, ppOut);
  }
  if (nDy != 0) {
    const size_t nFirst = met.size();
    const int nFrom = nDy > 0 ? s.nBottom : s.nTop + nDy, nTo = nDy > 0 ? s.nBottom + nDy : s.nTop;
    const int nLow = s.nLeft + nDx, nHigh = s.nRight + nDx;
    CellEach(nLow, nFrom, nHigh, nTo, [&](int nId, const finder_cell_t &u) {
      if (nId == nSelf || u.nRight < nLow || u.nLeft > nHigh)
        return;
      CUnit *pUnit = CUnit::Head() + (nId - 1);
      if (u.nTop >= nFrom && u.nTop <= nTo)
        met.push_back({CellKey(u.nTop, UNIT_BOUND_TOP(pUnit)), pUnit});
      if (u.nBottom >= nFrom && u.nBottom <= nTo)
        met.push_back({CellKey(u.nBottom, UNIT_BOUND_BOTTOM(pUnit)), pUnit});
    });
    n += CellMetOut(met, nFirst, nDy < 0, ppOut + n);
  }
  return n;
}

// GetUnitsInRectangle's four walks out from the unit's own entries: right, left, down, up.
int FinderCellAround(CUnit *pSelf, int nArg0, int nArg1, CUnit **ppOut)
{
  const int nSelf = static_cast<int>(pSelf - CUnit::Head()) + 1;
  const finder_cell_t s = g_finderUnit[nSelf];
  if (s.nCell == 0)
    return 0;
  const long long kR = CellKey(s.nRight, UNIT_BOUND_RIGHT(pSelf)), kL = CellKey(s.nLeft, UNIT_BOUND_LEFT(pSelf));
  const long long kB = CellKey(s.nBottom, UNIT_BOUND_BOTTOM(pSelf)), kT = CellKey(s.nTop, UNIT_BOUND_TOP(pSelf));
  const int xLo = s.nLeft - nArg0, xHi = s.nRight + nArg0, yLo = s.nTop - nArg1, yHi = s.nBottom + nArg1;
  static thread_local std::vector<cell_met_t> t_walk[4];
  for (std::vector<cell_met_t> &w : t_walk)
    w.clear();
  CellEach(xLo, yLo, xHi, yHi, [&](int nId, const finder_cell_t &u) {
    if (nId == nSelf)
      return;
    CUnit *pUnit = CUnit::Head() + (nId - 1);
    if (u.nBottom >= yLo && u.nTop < yHi) {
      const long long ak[2] = {CellKey(u.nLeft, UNIT_BOUND_LEFT(pUnit)), CellKey(u.nRight, UNIT_BOUND_RIGHT(pUnit))};
      const int ac[2] = {u.nLeft, u.nRight};
      for (int i = 0; i < 2; ++i) {
        if (ak[i] > kR && ac[i] < xHi)
          t_walk[0].push_back({ak[i], pUnit});
        if (ak[i] < kL && ac[i] >= xLo)
          t_walk[1].push_back({ak[i], pUnit});
      }
    }
    if (u.nRight >= s.nLeft && u.nLeft < s.nRight) {
      const long long ak[2] = {CellKey(u.nTop, UNIT_BOUND_TOP(pUnit)), CellKey(u.nBottom, UNIT_BOUND_BOTTOM(pUnit))};
      const int ac[2] = {u.nTop, u.nBottom};
      for (int i = 0; i < 2; ++i) {
        if (ak[i] > kB && ac[i] < yHi)
          t_walk[2].push_back({ak[i], pUnit});
        if (ak[i] < kT && ac[i] >= yLo)
          t_walk[3].push_back({ak[i], pUnit});
      }
    }
  });
  int n = 0;
  for (int k = 0; k < 4; ++k)
    n += CellMetOut(t_walk[k], 0, (k & 1) != 0, ppOut + n);
  return n;
}

// get_units_in_rect's: each unit with an x entry in the box's span that reaches over its rows,
// in the order of the first such entry.
int FinderCellRect(int nLeft, int nTop, int nRight, int nBottom, CUnit **ppOut)
{
  std::vector<cell_met_t> &met = CellMet();
  CellEach(nLeft, nTop, nRight - 1, nBottom - 1, [&](int nId, const finder_cell_t &u) {
    const bool bLeft = u.nLeft >= nLeft && u.nLeft < nRight;
    const bool bRight = u.nRight >= nLeft && u.nRight < nRight;
    if ((!bLeft && !bRight) || u.nBottom < nTop || u.nTop >= nBottom)
      return;
    CUnit *pUnit = CUnit::Head() + (nId - 1);
    met.push_back({bLeft ? CellKey(u.nLeft, UNIT_BOUND_LEFT(pUnit)) : CellKey(u.nRight, UNIT_BOUND_RIGHT(pUnit)), pUnit});
  });
  return CellMetOut(met, 0, false, ppOut);
}

// find_units_in_rect's: each unit with an x entry in the x span and a y entry in the y span,
// a span narrower than the widest unit grown to it and its units held to the box's far edge.
int FinderCellFind(int nLeft, int nTop, int nRight, int nBottom, int nMostW, int nMostH, CUnit **ppOut)
{
  const bool bNarrowX = nRight - nLeft + 1 < nMostW, bNarrowY = nBottom - nTop + 1 < nMostH;
  const int nX2 = bNarrowX ? nLeft + nMostW - 1 : nRight, nY2 = bNarrowY ? nTop + nMostH - 1 : nBottom;
  std::vector<cell_met_t> &met = CellMet();
  CellEach(nLeft, nTop, nX2 - 1, nY2 - 1, [&](int nId, const finder_cell_t &u) {
    const bool bLeft = u.nLeft >= nLeft && u.nLeft < nX2, bRight = u.nRight >= nLeft && u.nRight < nX2;
    const bool bTop = u.nTop >= nTop && u.nTop < nY2, bBottom = u.nBottom >= nTop && u.nBottom < nY2;
    if ((!bLeft && !bRight) || (!bTop && !bBottom))
      return;
    if ((bNarrowX && u.nLeft > nRight) || (bNarrowY && u.nTop > nBottom))
      return;
    CUnit *pUnit = CUnit::Head() + (nId - 1);
    met.push_back({bLeft ? CellKey(u.nLeft, UNIT_BOUND_LEFT(pUnit)) : CellKey(u.nRight, UNIT_BOUND_RIGHT(pUnit)), pUnit});
  });
  return CellMetOut(met, 0, false, ppOut);
}

static void FinderSideSwap(finder_side_t *pSide, int a, int b)
{
  const finder_side_t t = pSide[a];
  pSide[a] = pSide[b];
  pSide[b] = t;
}

// The unit's four sides from its coordinates in the orderings now.
void FinderSideUnit(CUnit *pUnit)
{
  if (UNIT_BOUND_LEFT(pUnit) < 0)
    return;
  const int nLeft = g_pos_sort_x[UNIT_BOUND_LEFT(pUnit)].nCoord;
  const int nRight = g_pos_sort_x[UNIT_BOUND_RIGHT(pUnit)].nCoord;
  const int nTop = g_pos_sort_y[UNIT_BOUND_TOP(pUnit)].nCoord;
  const int nBottom = g_pos_sort_y[UNIT_BOUND_BOTTOM(pUnit)].nCoord;
  const finder_side_t x0 = {nTop, nBottom, 0, nRight - nLeft}, x1 = {nTop, nBottom, 1, nRight - nLeft};
  const finder_side_t y0 = {nLeft, nRight, 0, nBottom - nTop}, y1 = {nLeft, nRight, 1, nBottom - nTop};
  g_finder_side_x[UNIT_BOUND_LEFT(pUnit)] = x0;
  g_finder_side_x[UNIT_BOUND_RIGHT(pUnit)] = x1;
  g_finder_side_y[UNIT_BOUND_TOP(pUnit)] = y0;
  g_finder_side_y[UNIT_BOUND_BOTTOM(pUnit)] = y1;
  FinderGridPut(static_cast<int>(pUnit - CUnit::Head()) + 1, nLeft, nRight, nTop, nBottom);
}

// Every side again, from the orderings and the units' indices: after a snapshot's restore,
// which puts the orderings back as they were and not through the functions below.
void FinderSideRebuild()
{
  FinderIdxRebuild();
  FinderGridClear();
  for (int i = 0; i < (int)CUnit__nSorted; ++i) {
    if (g_pos_sort_x[i].dwUnitId != 0) {
      CUnit *pUnit = CUnit::Head() + (g_pos_sort_x[i].dwUnitId - 1);
      if (UNIT_BOUND_LEFT(pUnit) == i)
        FinderSideUnit(pUnit);
    }
  }
}

static unsigned long g_nFinderChecked, g_nFinderDiffer;

void FinderSideDiffer(const char *pszWhat, int nIdx)
{
  if (++g_nFinderDiffer > 1000)
    return;
  if (FILE *f = fopen("hyperion_finder_check.log", "a")) {
    fprintf(f, "%s differs at %d\n", pszWhat, nIdx);
    fclose(f);
  }
}

void FinderSideVerify(int bY, int nIdx)
{
  const pos_sort_ent_t &ent = (bY ? g_pos_sort_y : g_pos_sort_x)[nIdx];
  const finder_side_t &side = (bY ? g_finder_side_y : g_finder_side_x)[nIdx];
  if (ent.dwUnitId != 0) {
    CUnit *pUnit = CUnit::Head() + (ent.dwUnitId - 1);
    bool bSame;
    if (bY)
      bSame = side.nLow == g_pos_sort_x[UNIT_BOUND_LEFT(pUnit)].nCoord &&
              side.nHigh == g_pos_sort_x[UNIT_BOUND_RIGHT(pUnit)].nCoord &&
              side.nWide == g_pos_sort_y[UNIT_BOUND_BOTTOM(pUnit)].nCoord - g_pos_sort_y[UNIT_BOUND_TOP(pUnit)].nCoord &&
              side.bHigh == (UNIT_BOUND_BOTTOM(pUnit) == nIdx ? 1 : 0) &&
              (UNIT_BOUND_TOP(pUnit) == nIdx || UNIT_BOUND_BOTTOM(pUnit) == nIdx);
    else
      bSame = side.nLow == g_pos_sort_y[UNIT_BOUND_TOP(pUnit)].nCoord &&
              side.nHigh == g_pos_sort_y[UNIT_BOUND_BOTTOM(pUnit)].nCoord &&
              side.nWide == g_pos_sort_x[UNIT_BOUND_RIGHT(pUnit)].nCoord - g_pos_sort_x[UNIT_BOUND_LEFT(pUnit)].nCoord &&
              side.bHigh == (UNIT_BOUND_RIGHT(pUnit) == nIdx ? 1 : 0) &&
              (UNIT_BOUND_LEFT(pUnit) == nIdx || UNIT_BOUND_RIGHT(pUnit) == nIdx);
    if (!bSame)
      FinderSideDiffer(bY ? "a side beside g_pos_sort_y" : "a side beside g_pos_sort_x", nIdx);
  }
  if ((++g_nFinderChecked & 0xFFFFF) == 0) {
    if (FILE *f = fopen("hyperion_finder_check.log", "a")) {
      fprintf(f, "%lu checked, %lu differ\n", g_nFinderChecked, g_nFinderDiffer);
      fclose(f);
    }
  }
}

// The test is spelled `== 0`, not `!= 0`: the oracle falls through into the
// zero arm and jumps over it to the call. The `!= 0` spelling compiles the same
// logic with the arms exchanged, a 2-byte delta at +0x25.
static CUnit *unit_from_bound_id(DWORD dwUnitId)
{
  return dwUnitId == 0 ? 0 : CUnit::Head() + dwUnitId - 1;
}

#ifdef HX_FINDER_DENSE
// Hyperion: the table, and the renumber as one pass over it. A walk over the entries
// from nFrom to nTo moves by nDelta the index of each entry's unit that is that entry's,
// which in a finder whose entries and indices agree is every index from nFrom to nTo of the
// units in it; the units outside it hold -1. HYPERION_FINDER_CHECK=1 walks a copy as well.
// Each index has a column of its own, so the pass over one runs several slots at a time.
int g_finderIdx[4][POOL_UNITS_STORE];
bool g_bFinderIdxDirty;
// One past the highest unit slot that has held an index since the table was cleared. The
// slots from there on hold -1, which no pass over the table changes, so a pass stops there:
// a table of 262,144 slots in a game of 70,000 units is a quarter of the work.
static int g_nFinderSlots;

static void FinderIdxWalk(int (*pIdx)[POOL_UNITS_STORE], const pos_sort_ent_t *pArr, int k0, int nFrom, int nTo,
                          int nDelta)
{
  // as the classic walks go: down when the indices rise, up when they fall
  for (int j = 0; j <= nTo - nFrom; ++j) {
    const int i = nDelta > 0 ? nTo - j : nFrom + j;
    const unsigned n = pArr[i].dwUnitId - 1;
    if (pIdx[k0][n] == i)
      pIdx[k0][n] += nDelta;
    else if (pIdx[k0 + 1][n] == i)
      pIdx[k0 + 1][n] += nDelta;
  }
}

static void FinderIdxRenumber(const pos_sort_ent_t *pArr, int k0, int nFrom, int nTo, int nDelta)
{
  if (nFrom > nTo)
    return;
  static std::vector<int> s_copy;
  const int nUnits = g_pools.units;
  if (g_bFinderSideCheck) {
    s_copy.assign(&g_finderIdx[0][0], &g_finderIdx[0][0] + 4 * POOL_UNITS_STORE);
    FinderIdxWalk(reinterpret_cast<int (*)[POOL_UNITS_STORE]>(s_copy.data()), pArr, k0, nFrom, nTo, nDelta);
  }
  const unsigned nSpan = static_cast<unsigned>(nTo - nFrom);
  if (static_cast<int>(nSpan) < nUnits / 16) {
    // a short span: its entries' units, as the walk goes, cheaper than the whole table
    FinderIdxWalk(g_finderIdx, pArr, k0, nFrom, nTo, nDelta);
  } else {
    for (int k = k0; k < k0 + 2; ++k) {
      int *__restrict p = g_finderIdx[k];
      for (int n = 0; n < g_nFinderSlots; ++n)
        p[n] += nDelta & -static_cast<int>(static_cast<unsigned>(p[n] - nFrom) <= nSpan);
    }
  }
  g_bFinderIdxDirty = true;
  if (g_bFinderSideCheck && memcmp(s_copy.data(), &g_finderIdx[0][0], 4 * POOL_UNITS_STORE * sizeof(int)) != 0)
    FinderSideDiffer("a renumber of the finder's indices", nFrom);
}

void FinderIdxSync()
{
  if (!g_bFinderIdxDirty)
    return;
  g_bFinderIdxDirty = false;
  for (int n = 0; n < g_nFinderSlots; ++n)
    if (g_finderIdx[0][n] >= 0)
      for (int k = 0; k < 4; ++k)
        FinderIdxInUnit(&sgUnitsMem[n], k) = g_finderIdx[k][n];
}

void FinderIdxRebuild()
{
  memset(g_finderIdx, -1, sizeof g_finderIdx);
  g_nFinderSlots = 0;
  for (int i = 0; i < (int)CUnit__nSorted; ++i) {
    if (static_cast<int>(g_pos_sort_x[i].dwUnitId) > g_nFinderSlots)
      g_nFinderSlots = static_cast<int>(g_pos_sort_x[i].dwUnitId);
    if (static_cast<int>(g_pos_sort_y[i].dwUnitId) > g_nFinderSlots)
      g_nFinderSlots = static_cast<int>(g_pos_sort_y[i].dwUnitId);
    if (g_pos_sort_x[i].dwUnitId != 0) {
      const CUnit *pUnit = CUnit::Head() + (g_pos_sort_x[i].dwUnitId - 1);
      for (int k = 0; k < 2; ++k)
        if (FinderIdxInUnit(pUnit, k) == i)
          g_finderIdx[k][g_pos_sort_x[i].dwUnitId - 1] = i;
    }
    if (g_pos_sort_y[i].dwUnitId != 0) {
      const CUnit *pUnit = CUnit::Head() + (g_pos_sort_y[i].dwUnitId - 1);
      for (int k = 2; k < 4; ++k)
        if (FinderIdxInUnit(pUnit, k) == i)
          g_finderIdx[k][g_pos_sort_y[i].dwUnitId - 1] = i;
    }
  }
  g_bFinderIdxDirty = false;
}
#else
void FinderIdxSync() {}
void FinderIdxRebuild() {}
#endif

// Opens a slot at nLo in the X ordering: renumbers whichever of the owning
// unit's two X indices still points at an entry about to move, then shifts
// [nLo, nHi) up by one. The renumber is `++`, not `= i + 1` -- the oracle
// reuses the value it just compared. The `if / else if` is the oracle's shape;
// the left arm jumps over the right test rather than falling into it.
void NewTrackingX(pos_sort_ent_t *pArr, int nLo, int nHi)
{
  int i;

  if (nLo >= nHi)
    return;

#ifdef HX_FINDER_DENSE
  (void)i;
  FinderIdxRenumber(pArr, 0, nLo, nHi - 1, 1);  // Hyperion
#else
  for (i = nHi - 1; i >= nLo; --i)
  {
    CUnit *pUnit = unit_from_bound_id(pArr[i].dwUnitId);

    if (UNIT_BOUND_LEFT(pUnit) == i)
      ++UNIT_BOUND_LEFT(pUnit);
    else if (UNIT_BOUND_RIGHT(pUnit) == i)
      ++UNIT_BOUND_RIGHT(pUnit);
  }
#endif

  memmove(&pArr[nLo + 1], &pArr[nLo], (nHi - nLo) * sizeof(pos_sort_ent_t));
  memmove(&g_finder_side_x[nLo + 1], &g_finder_side_x[nLo], (nHi - nLo) * sizeof(finder_side_t));  // Hyperion
}

// The X function with the other pair of indices. Same shape, +0x144/+0x148.
void NewTrackingY(pos_sort_ent_t *pArr, int nLo, int nHi)
{
  int i;

  if (nLo >= nHi)
    return;

#ifdef HX_FINDER_DENSE
  (void)i;
  FinderIdxRenumber(pArr, 2, nLo, nHi - 1, 1);  // Hyperion
#else
  for (i = nHi - 1; i >= nLo; --i)
  {
    CUnit *pUnit = unit_from_bound_id(pArr[i].dwUnitId);

    if (UNIT_BOUND_TOP(pUnit) == i)
      ++UNIT_BOUND_TOP(pUnit);
    else if (UNIT_BOUND_BOTTOM(pUnit) == i)
      ++UNIT_BOUND_BOTTOM(pUnit);
  }
#endif

  memmove(&pArr[nLo + 1], &pArr[nLo], (nHi - nLo) * sizeof(pos_sort_ent_t));
  memmove(&g_finder_side_y[nLo + 1], &g_finder_side_y[nLo], (nHi - nLo) * sizeof(finder_side_t));  // Hyperion
}

// Closes the slot at nLo: the mirror of NewTrackingX. The walk runs upward and
// the renumber is `--`, and the memmove shifts down rather than up.
void DeleteTrackingX(pos_sort_ent_t *pArr, int nLo, int nHi)
{
  int i;

  if (nLo >= nHi)
    return;

#ifdef HX_FINDER_DENSE
  (void)i;
  FinderIdxRenumber(pArr, 0, nLo + 1, nHi, -1);  // Hyperion
#else
  for (i = nLo + 1; i <= nHi; ++i)
  {
    CUnit *pUnit = unit_from_bound_id(pArr[i].dwUnitId);

    if (UNIT_BOUND_LEFT(pUnit) == i)
      --UNIT_BOUND_LEFT(pUnit);
    else if (UNIT_BOUND_RIGHT(pUnit) == i)
      --UNIT_BOUND_RIGHT(pUnit);
  }
#endif

  memmove(&pArr[nLo], &pArr[nLo + 1], (nHi - nLo) * sizeof(pos_sort_ent_t));
  memmove(&g_finder_side_x[nLo], &g_finder_side_x[nLo + 1], (nHi - nLo) * sizeof(finder_side_t));  // Hyperion
}

// The X function with the other pair of indices. Same shape, +0x144/+0x148.
void DeleteTrackingY(pos_sort_ent_t *pArr, int nLo, int nHi)
{
  int i;

  if (nLo >= nHi)
    return;

#ifdef HX_FINDER_DENSE
  (void)i;
  FinderIdxRenumber(pArr, 2, nLo + 1, nHi, -1);  // Hyperion
#else
  for (i = nLo + 1; i <= nHi; ++i)
  {
    CUnit *pUnit = unit_from_bound_id(pArr[i].dwUnitId);

    if (UNIT_BOUND_TOP(pUnit) == i)
      --UNIT_BOUND_TOP(pUnit);
    else if (UNIT_BOUND_BOTTOM(pUnit) == i)
      --UNIT_BOUND_BOTTOM(pUnit);
  }
#endif

  memmove(&pArr[nLo], &pArr[nLo + 1], (nHi - nLo) * sizeof(pos_sort_ent_t));
  memmove(&g_finder_side_y[nLo], &g_finder_side_y[nLo + 1], (nHi - nLo) * sizeof(finder_side_t));  // Hyperion
}

// Moves one entry nDelta places and carries the owning unit's index with it,
// then exchanges the two entries. Only the index that still points at nIdx is
// adjusted, and it moves by nDelta rather than by one. pOther is computed
// before the two temporaries are read; reading them first costs the oracle's
// register assignment for the whole exchange.
void TrackXShift(pos_sort_ent_t *pArr, int nIdx, int nDelta)
{
  CUnit *pUnit = unit_from_bound_id(pArr[nIdx].dwUnitId);
  int nCoord;
  DWORD dwUnitId;
  pos_sort_ent_t *pOther;

  if (UNIT_BOUND_LEFT(pUnit) == nIdx)
    UNIT_BOUND_LEFT(pUnit) += nDelta;
  else if (UNIT_BOUND_RIGHT(pUnit) == nIdx)
    UNIT_BOUND_RIGHT(pUnit) += nDelta;
  FinderSideSwap(g_finder_side_x, nIdx, nIdx + nDelta);  // Hyperion
#ifdef HX_FINDER_DENSE
  g_bFinderIdxDirty = true;  // Hyperion
#endif

  pOther = &pArr[nIdx + nDelta];
  nCoord = pArr[nIdx].nCoord;
  dwUnitId = pArr[nIdx].dwUnitId;
  pArr[nIdx].dwUnitId = pOther->dwUnitId;
  pArr[nIdx].nCoord = pOther->nCoord;
  pOther->dwUnitId = dwUnitId;
  pOther->nCoord = nCoord;
}

// The X function with the other pair of indices. Same shape, +0x144/+0x148.
void TrackYShift(pos_sort_ent_t *pArr, int nIdx, int nDelta)
{
  CUnit *pUnit = unit_from_bound_id(pArr[nIdx].dwUnitId);
  int nCoord;
  DWORD dwUnitId;
  pos_sort_ent_t *pOther;

  if (UNIT_BOUND_TOP(pUnit) == nIdx)
    UNIT_BOUND_TOP(pUnit) += nDelta;
  else if (UNIT_BOUND_BOTTOM(pUnit) == nIdx)
    UNIT_BOUND_BOTTOM(pUnit) += nDelta;
  FinderSideSwap(g_finder_side_y, nIdx, nIdx + nDelta);  // Hyperion
#ifdef HX_FINDER_DENSE
  g_bFinderIdxDirty = true;  // Hyperion
#endif

  pOther = &pArr[nIdx + nDelta];
  nCoord = pArr[nIdx].nCoord;
  dwUnitId = pArr[nIdx].dwUnitId;
  pArr[nIdx].dwUnitId = pOther->dwUnitId;
  pArr[nIdx].nCoord = pOther->nCoord;
  pOther->dwUnitId = dwUnitId;
  pOther->nCoord = nCoord;
}

// Puts the unit into both collision structures. The building arm passes the
// sprite's position, and the flying arm is a tail call.
void CUnit::TrackCollision()
{
  BeginTracking();
  if (dwFlags & UF_Building)
    PlaceBldg(pSprite->wPosX, pSprite->wPosY);
  UpdateUnitCollision();
  if (dwFlags & 4)
    AddToRepulseChunk();
}

// The mirror of TrackCollision: no UpdateUnitCollision leg on the way out.
void CUnit::UntrackCollision()
{
  RemoveFromFinder();
  if (dwFlags & UF_Building)
    UnplaceBldg(pSprite->wPosX, pSprite->wPosY);
  if (dwFlags & 4)
    RemoveFromRepulseChunk();
}

// Marks the building's footprint in the collision matrix. The footprint is the
// placebox in cells, and the position is the box's top-left corner.
void CUnit::PlaceBldg(upos_t wX, upos_t wY)
{
  int nW = gUnitPlaceboxSize[wType].x / 32;
  int nH = gUnitPlaceboxSize[wType].y / 32;

  mtx_place_bldg(PosS(PosS(wX) / 32) - nW / 2,
                   PosS(PosS(wY) / 32) - nH / 2,
                   nW, nH, 0x8000000);
}

// PlaceBldg with the clearing call.
void CUnit::UnplaceBldg(upos_t wX, upos_t wY)
{
  int nW = gUnitPlaceboxSize[wType].x / 32;
  int nH = gUnitPlaceboxSize[wType].y / 32;

  mtx_unplace_bldg(PosS(PosS(wX) / 32) - nW / 2,
                   PosS(PosS(wY) / 32) - nH / 2,
                   nW, nH, 0x8000000);
}

// Clears both orderings to -1 and empties the count, then hands off to the
// finder's own init. The two memsets share one stack cleanup.
void cunit_bounds_init()
{
  CUnit__nSorted = 0;
  FinderGridClear();  // Hyperion
#ifdef HX_FINDER_DENSE
  memset(g_finderIdx, -1, sizeof g_finderIdx);  // Hyperion
  g_nFinderSlots = 0;
  g_bFinderIdxDirty = false;
#endif
  memset(g_pos_sort_x, -1, g_pools.finder * sizeof(g_pos_sort_x[0]));
  memset(g_pos_sort_y, -1, g_pools.finder * sizeof(g_pos_sort_y[0]));
  cunitfind_init();
}

// Rectangle overlap in the two orderings. Three early refusals and a fourth
// comparison as the result; the senses are the oracle's and are not symmetric.
BOOL CUnit::OverlapsWith(CUnit *pOther)
{
  if (g_pos_sort_x[UNIT_BOUND_RIGHT(this)].nCoord
      < g_pos_sort_x[UNIT_BOUND_LEFT(pOther)].nCoord)
    return 0;

  if (g_pos_sort_x[UNIT_BOUND_LEFT(this)].nCoord
      > g_pos_sort_x[UNIT_BOUND_RIGHT(pOther)].nCoord)
    return 0;

  if (g_pos_sort_y[UNIT_BOUND_BOTTOM(this)].nCoord
      < g_pos_sort_y[UNIT_BOUND_TOP(pOther)].nCoord)
    return 0;

  return g_pos_sort_y[UNIT_BOUND_TOP(this)].nCoord
         <= g_pos_sort_y[UNIT_BOUND_BOTTOM(pOther)].nCoord;
}

// Takes both of the unit's bound pairs out of both orderings, high edge first,
// and marks the four indices free. The count drops once per pair, before the
// pair is deleted, so the deleted index is always the last live one.
#ifdef HX_FINDER_DENSE
// Hyperion: a unit's two entries of one ordering, at nLo and nHi of nCount, taken out as the
// two DeleteTracking calls take them, with one shift of the entries and their sides and one
// pass over the table: an index past nLo moves down one, past nHi two. The unit's own two are
// left for the caller.
// The work is four parts that share no memory: an ordering's sides (parts 0 and 1, x and y),
// and its entries with its half of the table (parts 2 and 3).
struct finder_delete_t {
  int anIdx[4];  // the unit's left, right, top and bottom
  int nCount;
  int bInsert;   // the places are where a unit's four go in (FinderInsertPart)
};

// The same four parts of a unit's coming in: its low entry goes in at nLo and its high one at
// nHi of the ordering as it stood, so the entries from nLo move up one and those from nHi two.
static void FinderInsertPart(const finder_delete_t &d, int nPart)
{
  const int bY = nPart & 1;
  const int nLo = d.anIdx[2 * bY], nHi = d.anIdx[2 * bY + 1], nCount = d.nCount;
  if (nPart < 2) {
    finder_side_t *pSide = bY ? g_finder_side_y : g_finder_side_x;
    memmove(&pSide[nHi + 2], &pSide[nHi], (nCount - nHi) * sizeof(finder_side_t));
    memmove(&pSide[nLo + 1], &pSide[nLo], (nHi - nLo) * sizeof(finder_side_t));
    return;
  }
  const __m128i vLo = _mm_set1_epi32(nLo - 1), vHi = _mm_set1_epi32(nHi - 1);
  for (int k = 2 * bY; k < 2 * bY + 2; ++k) {
    int *__restrict p = g_finderIdx[k];
    int n = 0;
    for (; n + 4 <= g_nFinderSlots; n += 4) {
      __m128i v = _mm_loadu_si128(reinterpret_cast<const __m128i *>(p + n));
      v = _mm_sub_epi32(v, _mm_add_epi32(_mm_cmpgt_epi32(v, vLo), _mm_cmpgt_epi32(v, vHi)));
      _mm_storeu_si128(reinterpret_cast<__m128i *>(p + n), v);
    }
    for (; n < g_nFinderSlots; ++n)
      p[n] += (p[n] >= nLo ? 1 : 0) + (p[n] >= nHi ? 1 : 0);
  }
  pos_sort_ent_t *pArr = bY ? g_pos_sort_y : g_pos_sort_x;
  memmove(&pArr[nHi + 2], &pArr[nHi], (nCount - nHi) * sizeof(pos_sort_ent_t));
  memmove(&pArr[nLo + 1], &pArr[nLo], (nHi - nLo) * sizeof(pos_sort_ent_t));
}

static void FinderDeletePart(const finder_delete_t &d, int nPart)
{
  if (d.bInsert) {
    FinderInsertPart(d, nPart);
    return;
  }
  const int bY = nPart & 1;
  const int nLo = d.anIdx[2 * bY], nHi = d.anIdx[2 * bY + 1], nCount = d.nCount;
  if (nPart < 2) {
    finder_side_t *pSide = bY ? g_finder_side_y : g_finder_side_x;
    memmove(&pSide[nLo], &pSide[nLo + 1], (nHi - nLo - 1) * sizeof(finder_side_t));
    memmove(&pSide[nHi - 1], &pSide[nHi + 1], (nCount - nHi - 1) * sizeof(finder_side_t));
    return;
  }
  // four at a time: a compare's true is -1, so the two compares added are the move
  const __m128i vLo = _mm_set1_epi32(nLo), vHi = _mm_set1_epi32(nHi);
  for (int k = 2 * bY; k < 2 * bY + 2; ++k) {
    int *__restrict p = g_finderIdx[k];
    int n = 0;
    for (; n + 4 <= g_nFinderSlots; n += 4) {
      __m128i v = _mm_loadu_si128(reinterpret_cast<const __m128i *>(p + n));
      v = _mm_add_epi32(v, _mm_add_epi32(_mm_cmpgt_epi32(v, vLo), _mm_cmpgt_epi32(v, vHi)));
      _mm_storeu_si128(reinterpret_cast<__m128i *>(p + n), v);
    }
    for (; n < g_nFinderSlots; ++n)
      p[n] -= (p[n] > nLo ? 1 : 0) + (p[n] > nHi ? 1 : 0);
  }
  pos_sort_ent_t *pArr = bY ? g_pos_sort_y : g_pos_sort_x;
  memmove(&pArr[nLo], &pArr[nLo + 1], (nHi - nLo - 1) * sizeof(pos_sort_ent_t));
  memmove(&pArr[nHi - 1], &pArr[nHi + 1], (nCount - nHi - 1) * sizeof(pos_sort_ent_t));
}

// A battle's deaths and births come a few hundred microseconds apart and each is some
// megabytes of shifts, too short for the worker pool's wake. So up to three helper threads
// take a part each beside the game's: one watches for the next for a millisecond after the
// last, then sleeps until one wakes it, and a death that finds them asleep is the game
// thread's alone. HYPERION_FINDER_HELPERS is their number, 0 for none.
namespace {
enum { DELETE_PARTS = 4, DELETE_HELPERS_MOST = 3, DELETE_FROM = 1 << 15 };
finder_delete_t s_delete;
std::atomic<unsigned> s_nDeleteTake;  // the parts not yet taken, a bit each
std::atomic<int> s_nDeleteLeft;       // the parts not yet done
std::atomic<unsigned> s_nDeleteSeq;   // the deaths given out
std::atomic<int> s_nDeleteAsleep;
std::mutex s_deleteLock;
std::condition_variable s_deleteWake;
int s_nDeleteHelpers = -1;  // -1 not yet started

// Takes a part and does it; false when none is left to take.
bool FinderDeleteTake()
{
  unsigned m = s_nDeleteTake.load();
  while (m != 0) {
    const unsigned nBit = m & (0u - m);
    if (!s_nDeleteTake.compare_exchange_weak(m, m & ~nBit))
      continue;
    int nPart = 0;
    while ((nBit >> nPart) != 1)
      ++nPart;
    FinderDeletePart(s_delete, nPart);
    s_nDeleteLeft.fetch_sub(1);
    return true;
  }
  return false;
}

void FinderDeleteHelper()
{
  typedef std::chrono::steady_clock tick_t;
  tick_t::time_point tLast = tick_t::now();
  for (unsigned nSpins = 0;;) {
    if (FinderDeleteTake()) {
      tLast = tick_t::now();
      nSpins = 0;
      continue;
    }
    _mm_pause();
    if ((++nSpins & 255) != 0 || tick_t::now() - tLast < std::chrono::milliseconds(1))
      continue;
    // asleep until the next death: its count is read after this thread is counted asleep, and
    // the game's thread reads that count after it has moved its own, so one of them sees
    const unsigned nSeq = s_nDeleteSeq.load();
    std::unique_lock<std::mutex> lock(s_deleteLock);
    s_nDeleteAsleep.fetch_add(1);
    s_deleteWake.wait(lock, [nSeq] { return s_nDeleteSeq.load() != nSeq; });
    s_nDeleteAsleep.fetch_sub(1);
    tLast = tick_t::now();
  }
}

void FinderDeleteStart()
{
  int n = DELETE_HELPERS_MOST;
  if (const char *psz = getenv("HYPERION_FINDER_HELPERS"))
    n = atoi(psz);
  const int nCores = static_cast<int>(std::thread::hardware_concurrency());
  n = (std::min)(n, (std::min)(static_cast<int>(DELETE_HELPERS_MOST), nCores / 2 - 1));
#if defined(__EMSCRIPTEN__)
  n = 0;
#endif
  s_nDeleteHelpers = n < 0 ? 0 : n;
  for (int i = 0; i < s_nDeleteHelpers; ++i) {
    // on the game's cores, where a processor's halves do not share a cache: the parts are of
    // memory the game's thread reads next
    std::thread t(FinderDeleteHelper);
#if defined(_WIN32)
    PortCoresThreadWith(t.native_handle());
#endif
    t.detach();
  }
}
}  // namespace

// The four parts of a death or a birth, with the helpers where the orderings are long.
static void FinderShiftParts(const finder_delete_t &d)
{
  if (s_nDeleteHelpers < 0 && d.nCount >= DELETE_FROM)
    FinderDeleteStart();
  if (s_nDeleteHelpers <= 0 || d.nCount < DELETE_FROM || CellsWalking()) {
    for (int nPart = 0; nPart < DELETE_PARTS; ++nPart)
      FinderDeletePart(d, nPart);
    return;
  }
  s_delete = d;
  s_nDeleteLeft.store(DELETE_PARTS);
  s_nDeleteTake.store((1u << DELETE_PARTS) - 1);
  s_nDeleteSeq.fetch_add(1);
  if (s_nDeleteAsleep.load() != 0) {
    { std::lock_guard<std::mutex> lock(s_deleteLock); }
    s_deleteWake.notify_all();
  }
  while (FinderDeleteTake()) {
  }
  while (s_nDeleteLeft.load() != 0)
    _mm_pause();
}

// Both orderings' pairs, the units' indices and the count as RemoveFromFinder leaves them.
static void FinderDeleteUnit(CUnit *pUnit, int nCount)
{
  const finder_delete_t d = {{UNIT_BOUND_LEFT(pUnit), UNIT_BOUND_RIGHT(pUnit), UNIT_BOUND_TOP(pUnit),
                              UNIT_BOUND_BOTTOM(pUnit)}, nCount, 0};
  FinderShiftParts(d);
  g_bFinderIdxDirty = true;
  CUnit__nSorted = nCount - 2;
  for (int k = 0; k < 4; ++k)
    FinderIdx(pUnit, k) = -1;
}
#endif

void CUnit::RemoveFromFinder()
{
  if (UNIT_BOUND_LEFT(this) < 0)
    return;
  FinderGridTake(static_cast<int>(this - CUnit::Head()) + 1);  // Hyperion
  FindClassTaken(static_cast<int>(this - CUnit::Head()));
#ifdef HX_FINDER_DENSE
  // Hyperion: a long tail is shifted and renumbered once for the two entries; a short one
  // keeps the walks, which renumber only its own entries' units. HYPERION_FINDER_CHECK=1
  // makes both ways and compares them.
  const int nCount = static_cast<int>(CUnit__nSorted);
  const int nShort = g_pools.units / 16;
  static std::vector<pos_sort_ent_t> s_x, s_y;
  static std::vector<finder_side_t> s_sx, s_sy;
  static std::vector<int> s_idx;
  bool bCompare = false;
  if (nCount - UNIT_BOUND_LEFT(this) >= nShort && nCount - UNIT_BOUND_TOP(this) >= nShort) {
    if (!g_bFinderSideCheck) {
      FinderDeleteUnit(this, nCount);
      for (int k = 0; k < 4; ++k)
        FinderIdxInUnit(this, k) = -1;
      return;
    }
    // the one-pass answer kept, the state put back, and the walks' answer made below
    s_x.assign(g_pos_sort_x, g_pos_sort_x + nCount);
    s_y.assign(g_pos_sort_y, g_pos_sort_y + nCount);
    s_sx.assign(g_finder_side_x, g_finder_side_x + nCount);
    s_sy.assign(g_finder_side_y, g_finder_side_y + nCount);
    s_idx.assign(&g_finderIdx[0][0], &g_finderIdx[0][0] + 4 * POOL_UNITS_STORE);
    FinderDeleteUnit(this, nCount);
    std::swap_ranges(s_x.begin(), s_x.end(), g_pos_sort_x);
    std::swap_ranges(s_y.begin(), s_y.end(), g_pos_sort_y);
    std::swap_ranges(s_sx.begin(), s_sx.end(), g_finder_side_x);
    std::swap_ranges(s_sy.begin(), s_sy.end(), g_finder_side_y);
    std::swap_ranges(s_idx.begin(), s_idx.end(), &g_finderIdx[0][0]);
    CUnit__nSorted = nCount;
    bCompare = true;
  }
#endif

  --CUnit__nSorted;
  DeleteTrackingX(g_pos_sort_x, UNIT_BOUND_RIGHT(this), CUnit__nSorted);
  DeleteTrackingY(g_pos_sort_y, UNIT_BOUND_BOTTOM(this), CUnit__nSorted);
  UNIT_BOUND_RIGHT(this) = -1;
  UNIT_BOUND_BOTTOM(this) = -1;

  --CUnit__nSorted;
  DeleteTrackingX(g_pos_sort_x, UNIT_BOUND_LEFT(this), CUnit__nSorted);
  DeleteTrackingY(g_pos_sort_y, UNIT_BOUND_TOP(this), CUnit__nSorted);
  UNIT_BOUND_LEFT(this) = -1;
  UNIT_BOUND_TOP(this) = -1;
#ifdef HX_FINDER_DENSE
  for (int k = 0; k < 4; ++k)  // Hyperion: the unit's own as the game leaves them
    FinderIdxInUnit(this, k) = -1;
  if (bCompare) {
    // FinderDeleteUnit's answer, swapped out above, against the walks'
    const int n = nCount - 2;
    if (!std::equal(s_x.begin(), s_x.begin() + n, g_pos_sort_x,
                    [](const pos_sort_ent_t &a, const pos_sort_ent_t &b) { return a.dwUnitId == b.dwUnitId && a.nCoord == b.nCoord; }) ||
        !std::equal(s_y.begin(), s_y.begin() + n, g_pos_sort_y,
                    [](const pos_sort_ent_t &a, const pos_sort_ent_t &b) { return a.dwUnitId == b.dwUnitId && a.nCoord == b.nCoord; }) ||
        memcmp(s_sx.data(), g_finder_side_x, n * sizeof(finder_side_t)) != 0 ||
        memcmp(s_sy.data(), g_finder_side_y, n * sizeof(finder_side_t)) != 0 ||
        memcmp(s_idx.data(), &g_finderIdx[0][0], 4 * POOL_UNITS_STORE * sizeof(int)) != 0)
      FinderSideDiffer("RemoveFromFinder's one pass", n);
    else if (FILE *f = fopen("hyperion_finder_check.log", "a")) {
      static unsigned s_nSame;
      if (++s_nSame % 256 == 0)
        fprintf(f, "RemoveFromFinder: %u one-pass removals the same\n", s_nSame);
      fclose(f);
    }
  }
#endif
}

// Binary search for the insertion point of a coordinate in one ordering. The
// key is doubled and nudged by one so an exact hit lands on the near or the far
// side of an equal run depending on nFlag; the entries are doubled to match.
// The midpoint is recomputed in both arms, the else arm's half spelled `nMid + 1`
// (hoisting it costs two bytes, nLo three). The empty test reads the global and
// exits through nRes, which BeginTracking's inlined copies need.
int SearchFinder(pos_sort_ent_t *pArr, int nCoord, int nFlag)
{
  DWORD nHi;
  DWORD nLo;
  DWORD nMid;
  int nKey;
  DWORD nRes;

  if (CUnit__nSorted == 0) {
    nRes = 0;
    goto done;
  }
  nHi = CUnit__nSorted;

  nKey = nCoord * 2 + (nFlag == 0 ? 1 : -1);
  nLo = 0;
  nMid = nHi >> 1;

  while (nLo < nHi)
  {
    if (nKey < pArr[nMid].nCoord * 2)
    {
      nHi = nMid;
      nMid = (nLo + nHi) >> 1;
    }
    else
    {
      nLo = nMid + 1;
      nMid = (nMid + 1 + nHi) >> 1;
    }
  }

  nRes = nHi;
done:
  return nRes;
}

#ifdef HX_FINDER_DENSE
// Hyperion: BeginTracking's four insertions into long orderings as one shift of each, the
// parts as a death's (FinderShiftParts). The low edge's place is its search's in the ordering
// as it stands. The high edge is searched for after the low one is in, which lies before it
// when the box has a width, so its place is its search's now and one more. False when the
// orderings are short, out of order (a cells' walk) or the box has no width or height: the
// four insertions are then made one by one. HYPERION_FINDER_CHECK=1 makes both and compares.
static std::vector<pos_sort_ent_t> s_insX, s_insY;
static std::vector<finder_side_t> s_insSX, s_insSY;
static std::vector<int> s_insIdx;
static bool s_bInsCompare;

static bool FinderInsertUnit(CUnit *pUnit, int nLeft, int nTop)
{
  const int nCount = static_cast<int>(CUnit__nSorted);
  const int nRight = gUnitBoundBox[pUnit->wType].right + PosS(pUnit->pSprite->wPosX);
  const int nBottom = gUnitBoundBox[pUnit->wType].bottom + PosS(pUnit->pSprite->wPosY);
  s_bInsCompare = false;
  if (nCount < DELETE_FROM || nRight <= nLeft || nBottom <= nTop || CellsWalking() ||
      static_cast<size_t>(pUnit - sgUnitsMem) >= POOL_UNITS_STORE)
    return false;
  const int nSlot = static_cast<int>(pUnit - sgUnitsMem);
  const finder_delete_t d = {{static_cast<int>(SearchFinder(g_pos_sort_x, nLeft, 1)),
                              static_cast<int>(SearchFinder(g_pos_sort_x, nRight, 1)),
                              static_cast<int>(SearchFinder(g_pos_sort_y, nTop, 1)),
                              static_cast<int>(SearchFinder(g_pos_sort_y, nBottom, 1))}, nCount, 1};
  if (g_bFinderSideCheck) {
    s_insX.assign(g_pos_sort_x, g_pos_sort_x + nCount + 2);
    s_insY.assign(g_pos_sort_y, g_pos_sort_y + nCount + 2);
    s_insSX.assign(g_finder_side_x, g_finder_side_x + nCount + 2);
    s_insSY.assign(g_finder_side_y, g_finder_side_y + nCount + 2);
    s_insIdx.assign(&g_finderIdx[0][0], &g_finderIdx[0][0] + 4 * POOL_UNITS_STORE);
  }
  FinderShiftParts(d);
  const DWORD dwId = static_cast<DWORD>(nSlot) + 1;
  const int anAt[4] = {d.anIdx[0], d.anIdx[1] + 1, d.anIdx[2], d.anIdx[3] + 1};
  const int anCoord[4] = {nLeft, nRight, nTop, nBottom};
  for (int k = 0; k < 4; ++k) {
    pos_sort_ent_t &e = (k < 2 ? g_pos_sort_x : g_pos_sort_y)[anAt[k]];
    e.dwUnitId = dwId;
    e.nCoord = anCoord[k];
    g_finderIdx[k][nSlot] = anAt[k];
  }
  CUnit__nSorted = nCount + 2;
  g_bFinderIdxDirty = true;
  if (!g_bFinderSideCheck)
    return true;
  // the one shift's answer kept, the state put back, and the four insertions made by the caller
  FinderSideUnit(pUnit);
  std::swap_ranges(s_insX.begin(), s_insX.end(), g_pos_sort_x);
  std::swap_ranges(s_insY.begin(), s_insY.end(), g_pos_sort_y);
  std::swap_ranges(s_insSX.begin(), s_insSX.end(), g_finder_side_x);
  std::swap_ranges(s_insSY.begin(), s_insSY.end(), g_finder_side_y);
  std::swap_ranges(s_insIdx.begin(), s_insIdx.end(), &g_finderIdx[0][0]);
  CUnit__nSorted = nCount;
  s_bInsCompare = true;
  return false;
}

static void FinderInsertCompare()
{
  const int n = static_cast<int>(CUnit__nSorted);
  const auto same = [](const pos_sort_ent_t &a, const pos_sort_ent_t &b) {
    return a.dwUnitId == b.dwUnitId && a.nCoord == b.nCoord;
  };
  s_bInsCompare = false;
  if (!std::equal(s_insX.begin(), s_insX.begin() + n, g_pos_sort_x, same) ||
      !std::equal(s_insY.begin(), s_insY.begin() + n, g_pos_sort_y, same) ||
      memcmp(s_insSX.data(), g_finder_side_x, n * sizeof(finder_side_t)) != 0 ||
      memcmp(s_insSY.data(), g_finder_side_y, n * sizeof(finder_side_t)) != 0 ||
      memcmp(s_insIdx.data(), &g_finderIdx[0][0], 4 * POOL_UNITS_STORE * sizeof(int)) != 0)
    FinderSideDiffer("BeginTracking's one shift", n);
  else if (FILE *f = fopen("hyperion_finder_check.log", "a")) {
    static unsigned s_nSame;
    if (++s_nSame % 256 == 0)
      fprintf(f, "BeginTracking: %u one-shift insertions the same\n", s_nSame);
    fclose(f);
  }
}
#endif

// Inserts the four bound edges into the two orderings, low edges first, the
// count rising after each axis pair. Each coordinate is stored through a
// re-read of the index field, not through the local, and the count rises after
// that store.
void CUnit::BeginTracking()
{
  DWORD_PTR nUnitId = this == 0 ? 0 : (this - CUnit::Head()) + 1;
  int nLeft, nTop, nRight, nBottom;
  int nIdx;

  if (gulUnitTypeFlags[wType] & 0x10)
    return;
#ifdef HX_FINDER_DENSE
  if (static_cast<int>(nUnitId) > g_nFinderSlots)  // Hyperion: the table's slots in use
    g_nFinderSlots = static_cast<int>(nUnitId);
#endif

  nLeft = PosS(pSprite->wPosX) - gUnitBoundBox[wType].left;
  nTop = PosS(pSprite->wPosY) - gUnitBoundBox[wType].top;
#ifdef HX_FINDER_DENSE
  if (FinderInsertUnit(this, nLeft, nTop)) {  // Hyperion: the four in one shift of each ordering
    FinderSideUnit(this);
    return;
  }
#endif

  nIdx = SearchFinder(g_pos_sort_x, nLeft, 1);
  NewTrackingX(g_pos_sort_x, nIdx, CUnit__nSorted);
  UNIT_BOUND_LEFT(this) = nIdx;
  g_pos_sort_x[nIdx].dwUnitId = (DWORD)nUnitId;
  g_pos_sort_x[UNIT_BOUND_LEFT(this)].nCoord = nLeft;

  nIdx = SearchFinder(g_pos_sort_y, nTop, 1);
  NewTrackingY(g_pos_sort_y, nIdx, CUnit__nSorted);
  UNIT_BOUND_TOP(this) = nIdx;
  g_pos_sort_y[nIdx].dwUnitId = (DWORD)nUnitId;
  g_pos_sort_y[UNIT_BOUND_TOP(this)].nCoord = nTop;
  ++CUnit__nSorted;

  nRight = gUnitBoundBox[wType].right + PosS(pSprite->wPosX);
  nBottom = gUnitBoundBox[wType].bottom + PosS(pSprite->wPosY);

  nIdx = SearchFinder(g_pos_sort_x, nRight, 1);
  NewTrackingX(g_pos_sort_x, nIdx, CUnit__nSorted);
  UNIT_BOUND_RIGHT(this) = nIdx;
  g_pos_sort_x[nIdx].dwUnitId = (DWORD)nUnitId;
  // Identical arms merge after allocation; the second nRight reference puts it in EBX above the count.
  if (gPlayback) g_pos_sort_x[UNIT_BOUND_RIGHT(this)].nCoord = nRight; else g_pos_sort_x[UNIT_BOUND_RIGHT(this)].nCoord = nRight;

  nIdx = SearchFinder(g_pos_sort_y, nBottom, 1);
  NewTrackingY(g_pos_sort_y, nIdx, CUnit__nSorted);
  UNIT_BOUND_BOTTOM(this) = nIdx;
  g_pos_sort_y[nIdx].dwUnitId = (DWORD)nUnitId;
  g_pos_sort_y[UNIT_BOUND_BOTTOM(this)].nCoord = nBottom;
  ++CUnit__nSorted;
  FinderSideUnit(this);  // Hyperion
#ifdef HX_FINDER_DENSE
  if (s_bInsCompare)
    FinderInsertCompare();
#endif
}

// Moves the unit's four bound edges by (nX, nY) and bubbles each back into
// order: the leading edge first in the direction of travel. The forward walks
// inline TrackXShift / TrackYShift and the backward walks call them, which is
// the oracle's own split. Each new coordinate is summed in a register and
// stored, not added in place.
#ifdef HX_FINDER_DENSE
// Hyperion: CoordSort's walk of one edge past the entries it overtakes, in one go. Each
// step of the walk is a TrackXShift or TrackYShift: the entry next to the edge's moves
// into the edge's place, its unit's index for it by one, and the edge's index on by one.
// The entries overtaken are the ones next to the edge's from its place on while the test
// holds, as the edge's own entry carries no other between them; this moves them by one,
// their units' indices as those steps would, and the edge's entry past them.
static int FinderEdgeMove(pos_sort_ent_t *pArr, finder_side_t *pSide, int k0, int nIdx, int nCoord, int nDir)
{
  const int nSorted = (int)CUnit__nSorted;
  int j = nIdx;
  if (nDir > 0)
    while (j + 1 < nSorted && nCoord > pArr[j + 1].nCoord)
      ++j;
  else
    while (j > 0 && nCoord < pArr[j - 1].nCoord)
      --j;
  if (j == nIdx)
    return nIdx;
  // each entry's side says which of its unit's two edges it is, so one index is read
  for (int i = nIdx + nDir;; i += nDir) {
    g_finderIdx[k0 + pSide[i].bHigh][pArr[i].dwUnitId - 1] -= nDir;
    if (i == j)
      break;
  }
  const pos_sort_ent_t ent = pArr[nIdx];
  const finder_side_t side = pSide[nIdx];
  if (nDir > 0) {
    memmove(&pArr[nIdx], &pArr[nIdx + 1], (j - nIdx) * sizeof(pos_sort_ent_t));
    memmove(&pSide[nIdx], &pSide[nIdx + 1], (j - nIdx) * sizeof(finder_side_t));
  } else {
    memmove(&pArr[j + 1], &pArr[j], (nIdx - j) * sizeof(pos_sort_ent_t));
    memmove(&pSide[j + 1], &pSide[j], (nIdx - j) * sizeof(finder_side_t));
  }
  pArr[j] = ent;
  pSide[j] = side;
  g_bFinderIdxDirty = true;
  if (g_bFinderSideCheck)  // every entry it passed is its unit's again (the edge's own is the caller's)
    for (int i = nIdx < j ? nIdx : j; i <= (nIdx < j ? j : nIdx); ++i) {
      if (i == j)
        continue;
      const unsigned n = pArr[i].dwUnitId - 1;
      if (g_finderIdx[k0][n] != i && g_finderIdx[k0 + 1][n] != i)
        FinderSideDiffer("an edge's move in the finder", i);
    }
  return j;
}
#endif

#ifdef HX_FINDER_DENSE
// Hyperion: one ordering put back in order after the cells' walk, whose units moved in their
// records alone: each entry takes its unit's coordinate and side, then an insertion pass (the
// entries are nearly in order, a unit moving a few pixels a frame), then each unit's index is
// written from where its entry came to rest, once, not at every place it passed. The first
// and the last of the three read and write an entry at a time, each entry its own unit's
// record and index, so they are split among the worker threads; the insertion pass between
// them is one thread's.
//
// The insertion pass leaves entries of one coordinate in the order they lay in, so its answer
// is the entries counted by coordinate and set down in that order (FinderCellsCount), which
// moves each entry once. In an army packed five entries to a pixel a unit's few pixels pass
// twenty entries, and the insertion pass moved each of those: 50 MB an ordering a frame of
// 90,000 units, where the count moves 4. Past FINDER_COUNT_FROM entries the count is taken;
// HYPERION_CELLS_SORT=0 keeps the insertion pass and =2 makes both and compares them.
enum { FINDER_COUNT_FROM = 4096, FINDER_COUNT_SPAN = 1 << 18 };

static bool FinderCellsCount(int bY)
{
  pos_sort_ent_t *pArr = bY ? g_pos_sort_y : g_pos_sort_x;
  finder_side_t *pSide = bY ? g_finder_side_y : g_finder_side_x;
  const int k0 = bY ? 2 : 0;
  const int n = (int)CUnit__nSorted;
  static std::vector<pos_sort_ent_t> s_ent[2];
  static std::vector<finder_side_t> s_side[2];
  static std::vector<int> s_count[2];
  std::vector<pos_sort_ent_t> &ent = s_ent[bY ? 1 : 0];
  std::vector<finder_side_t> &side = s_side[bY ? 1 : 0];
  std::vector<int> &count = s_count[bY ? 1 : 0];
  if (ent.size() < static_cast<size_t>(n)) {
    ent.resize(n);
    side.resize(n);
  }
  // each entry with its unit's coordinate and side, beside the ordering; the parts' least
  // and greatest coordinates
  const int kPart = 8192;
  const int nParts = (n + kPart - 1) / kPart;
  static std::vector<int> s_least[2], s_most[2];
  std::vector<int> &least = s_least[bY ? 1 : 0], &most = s_most[bY ? 1 : 0];
  least.assign(nParts, INT_MAX);
  most.assign(nParts, INT_MIN);
  pos_sort_ent_t *pEnt = ent.data();
  finder_side_t *pSideTo = side.data();
  int *pLeast = least.data(), *pMost = most.data();
  // A part's own count of its entries at each coordinate from its least to its greatest. The
  // ordering was in order a frame ago and a unit moves a few pixels, so a part's coordinates
  // are a short span, and the parts' counts are what lets the threads set the entries down
  // (below). A part whose span is long has none, and the count is then made on one thread.
  enum { FINDER_PART_SPAN = 1 << 16 };
  static std::vector<std::vector<int> > s_hist[2];
  std::vector<std::vector<int> > &hist = s_hist[bY ? 1 : 0];
  if (hist.size() < static_cast<size_t>(nParts))
    hist.resize(nParts);
  std::vector<int> *pHist = hist.data();
  const bool bHist = nParts >= 2 && PortWorkersCount() >= 2;
  auto part = [=](int k) {
    const int i0 = k * kPart, i1 = i0 + kPart < n ? i0 + kPart : n;
    int nLeast = INT_MAX, nMost = INT_MIN;
    for (int i = i0; i < i1; ++i) {
      pos_sort_ent_t e = pArr[i];
      finder_side_t s = pSide[i];
      if (e.dwUnitId != 0) {
        const finder_cell_t &u = g_finderUnit[e.dwUnitId];
        if (u.nCell != 0) {
          if (bY) {
            e.nCoord = s.bHigh ? u.nBottom : u.nTop;
            s.nLow = u.nLeft;
            s.nHigh = u.nRight;
          } else {
            e.nCoord = s.bHigh ? u.nRight : u.nLeft;
            s.nLow = u.nTop;
            s.nHigh = u.nBottom;
          }
        }
      }
      pEnt[i] = e;
      pSideTo[i] = s;
      nLeast = e.nCoord < nLeast ? e.nCoord : nLeast;
      nMost = e.nCoord > nMost ? e.nCoord : nMost;
    }
    pLeast[k] = nLeast;
    pMost[k] = nMost;
    pHist[k].clear();
    if (bHist && static_cast<long long>(nMost) - nLeast < FINDER_PART_SPAN) {
      pHist[k].assign(static_cast<size_t>(nMost - nLeast) + 1, 0);
      int *pOwn = pHist[k].data();
      for (int i = i0; i < i1; ++i)
        ++pOwn[pEnt[i].nCoord - nLeast];
    }
  };
  if (nParts < 2 || PortWorkersCount() < 2)
    for (int k = 0; k < nParts; ++k)
      part(k);
  else
    PortWorkersFor(nParts, part);
  int nLeast = INT_MAX, nMost = INT_MIN;
  for (int k = 0; k < nParts; ++k) {
    nLeast = pLeast[k] < nLeast ? pLeast[k] : nLeast;
    nMost = pMost[k] > nMost ? pMost[k] : nMost;
  }
  const long long nSpan = static_cast<long long>(nMost) - nLeast + 1;
  if (nSpan > FINDER_COUNT_SPAN) {
    // coordinates too far apart to count by: the ordering takes them and the insertion pass sorts
    memcpy(pArr, pEnt, n * sizeof(pos_sort_ent_t));
    memcpy(pSide, pSideTo, n * sizeof(finder_side_t));
    return false;
  }
  // how many entries lie before each coordinate, then each entry to its place in the order
  // the entries lay in, and its unit's index with it
  count.assign(static_cast<size_t>(nSpan) + 1, 0);
  int *pCount = count.data();
  // On the threads when every part has its own count and they are short together: the counts
  // are added, each part's becomes the first place of its entries at each coordinate (the
  // places the parts before it leave), and the parts set their entries down at once, each
  // entry where the one pass below would put it.
  long long nCounted = 0;
  bool bParts = bHist;
  for (int k = 0; k < nParts && bParts; ++k) {
    bParts = !pHist[k].empty();
    nCounted += static_cast<long long>(pHist[k].size());
  }
  if (bParts && nCounted <= 4 * nSpan + n) {
    for (int k = 0; k < nParts; ++k) {
      const int *pOwn = pHist[k].data();
      int *pAt = pCount + (pLeast[k] - nLeast);
      for (size_t c = 0, nOwn = pHist[k].size(); c < nOwn; ++c)
        pAt[c] += pOwn[c];
    }
    int nBefore = 0;
    for (long long c = 0; c < nSpan; ++c) {
      const int nHere = pCount[c];
      pCount[c] = nBefore;
      nBefore += nHere;
    }
    for (int k = 0; k < nParts; ++k) {
      int *pOwn = pHist[k].data();
      int *pAt = pCount + (pLeast[k] - nLeast);
      for (size_t c = 0, nOwn = pHist[k].size(); c < nOwn; ++c) {
        const int nHere = pOwn[c];
        pOwn[c] = pAt[c];
        pAt[c] += nHere;
      }
    }
    PortWorkersFor(nParts, [=](int k) {
      const int i0 = k * kPart, i1 = i0 + kPart < n ? i0 + kPart : n;
      int *pOwn = pHist[k].data();
      const int nPartLeast = pLeast[k];
      for (int i = i0; i < i1; ++i) {
        const int j = pOwn[pEnt[i].nCoord - nPartLeast]++;
        pArr[j] = pEnt[i];
        pSide[j] = pSideTo[i];
        if (pEnt[i].dwUnitId != 0)
          g_finderIdx[k0 + pSideTo[i].bHigh][pEnt[i].dwUnitId - 1] = j;
      }
    });
    g_bFinderIdxDirty = true;
    return true;
  }
  for (int i = 0; i < n; ++i)
    ++pCount[pEnt[i].nCoord - nLeast + 1];
  for (long long c = 1; c <= nSpan; ++c)
    pCount[c] += pCount[c - 1];
  for (int i = 0; i < n; ++i) {
    const int j = pCount[pEnt[i].nCoord - nLeast]++;
    pArr[j] = pEnt[i];
    pSide[j] = pSideTo[i];
    if (pEnt[i].dwUnitId != 0)
      g_finderIdx[k0 + pSideTo[i].bHigh][pEnt[i].dwUnitId - 1] = j;
  }
  g_bFinderIdxDirty = true;
  return true;
}

static void FinderCellsInsert(int bY, bool bCoordsSet);

void FinderCellsSort(int bY)
{
  static const int s_nMode = [] {
    const char *psz = getenv("HYPERION_CELLS_SORT");
    return psz != NULL ? atoi(psz) : 1;
  }();
  const int n = (int)CUnit__nSorted;
  if (s_nMode == 0 || n < FINDER_COUNT_FROM) {
    FinderCellsInsert(bY, false);
    return;
  }
  if (s_nMode != 2) {
    if (!FinderCellsCount(bY))
      FinderCellsInsert(bY, true);
    return;
  }
  // both: the insertion pass's answer kept, the state put back, the count's made and compared
  pos_sort_ent_t *pArr = bY ? g_pos_sort_y : g_pos_sort_x;
  finder_side_t *pSide = bY ? g_finder_side_y : g_finder_side_x;
  const int k0 = bY ? 2 : 0;
  static std::vector<pos_sort_ent_t> s_was[2], s_ins[2];
  static std::vector<finder_side_t> s_wasSide[2], s_insSide[2];
  static std::vector<int> s_wasIdx[2], s_insIdx[2];
  const int b = bY ? 1 : 0;
  s_was[b].assign(pArr, pArr + n);
  s_wasSide[b].assign(pSide, pSide + n);
  s_wasIdx[b].assign(&g_finderIdx[k0][0], &g_finderIdx[k0][0] + 2 * POOL_UNITS_STORE);
  FinderCellsInsert(bY, false);
  s_ins[b].assign(pArr, pArr + n);
  s_insSide[b].assign(pSide, pSide + n);
  s_insIdx[b].assign(&g_finderIdx[k0][0], &g_finderIdx[k0][0] + 2 * POOL_UNITS_STORE);
  memcpy(pArr, s_was[b].data(), n * sizeof(pos_sort_ent_t));
  memcpy(pSide, s_wasSide[b].data(), n * sizeof(finder_side_t));
  memcpy(&g_finderIdx[k0][0], s_wasIdx[b].data(), 2 * POOL_UNITS_STORE * sizeof(int));
  if (!FinderCellsCount(bY))
    FinderCellsInsert(bY, true);
  const bool bSame = memcmp(pArr, s_ins[b].data(), n * sizeof(pos_sort_ent_t)) == 0 &&
                     memcmp(pSide, s_insSide[b].data(), n * sizeof(finder_side_t)) == 0 &&
                     memcmp(&g_finderIdx[k0][0], s_insIdx[b].data(), 2 * POOL_UNITS_STORE * sizeof(int)) == 0;
  static std::atomic<unsigned> s_nChecked, s_nDiffer;
  const unsigned nDiffer = s_nDiffer += bSame ? 0 : 1;
  const unsigned nChecked = ++s_nChecked;
  if ((!bSame && nDiffer <= 100) || nChecked % 512 == 0)
    if (FILE *f = fopen("hyperion_cells_sort.log", "a")) {
      fprintf(f, "%u sorts of an ordering checked, %u differ\n", nChecked, nDiffer);
      fclose(f);
    }
}

static void FinderCellsInsert(int bY, bool bCoordsSet)
{
  pos_sort_ent_t *pArr = bY ? g_pos_sort_y : g_pos_sort_x;
  finder_side_t *pSide = bY ? g_finder_side_y : g_finder_side_x;
  const int k0 = bY ? 2 : 0;
  const int n = (int)CUnit__nSorted;
  const int kPart = 8192;
  auto parts = [kPart](int nFrom, int nTo, const std::function<void(int, int)> &fn) {
    const int nParts = (nTo - nFrom + kPart - 1) / kPart;
    if (nParts < 2 || PortWorkersCount() < 2) {
      fn(nFrom, nTo);
      return;
    }
    PortWorkersFor(nParts, [&](int k) {
      const int i0 = nFrom + k * kPart;
      fn(i0, i0 + kPart < nTo ? i0 + kPart : nTo);
    });
  };
  if (!bCoordsSet)
  parts(0, n, [pArr, pSide, bY](int i0, int i1) {
    for (int i = i0; i < i1; ++i) {
      if (pArr[i].dwUnitId == 0)
        continue;
      const finder_cell_t &u = g_finderUnit[pArr[i].dwUnitId];
      if (u.nCell == 0)
        continue;
      if (bY) {
        pArr[i].nCoord = pSide[i].bHigh ? u.nBottom : u.nTop;
        pSide[i].nLow = u.nLeft;
        pSide[i].nHigh = u.nRight;
      } else {
        pArr[i].nCoord = pSide[i].bHigh ? u.nRight : u.nLeft;
        pSide[i].nLow = u.nTop;
        pSide[i].nHigh = u.nBottom;
      }
    }
  });
  int nFirst = n, nLast = -1;  // the places entries left or came to lie from the one to the other
  for (int i = 1; i < n; ++i) {
    if (pArr[i].nCoord >= pArr[i - 1].nCoord)
      continue;
    const pos_sort_ent_t ent = pArr[i];
    const finder_side_t side = pSide[i];
    int j = i;
    do {
      pArr[j] = pArr[j - 1];
      pSide[j] = pSide[j - 1];
      --j;
    } while (j > 0 && pArr[j - 1].nCoord > ent.nCoord);
    pArr[j] = ent;
    pSide[j] = side;
    if (j < nFirst)
      nFirst = j;
    nLast = i;
  }
  if (nFirst <= nLast)
    parts(nFirst, nLast + 1, [pArr, pSide, k0](int i0, int i1) {
      for (int i = i0; i < i1; ++i)
        if (pArr[i].dwUnitId != 0)
          g_finderIdx[k0 + pSide[i].bHigh][pArr[i].dwUnitId - 1] = i;
    });
  g_bFinderIdxDirty = true;
}
#else
void FinderCellsSort(int) {}
#endif

void CUnit::CoordSort(int nX, int nY)
{
  if (UNIT_BOUND_LEFT(this) < 0)
    return;
  if (nX == 0 && nY == 0)
    return;
#ifdef HX_FINDER_DENSE
  // Hyperion: in a cell's walk the unit's record and the grid follow it now, and its entries
  // take their coordinates when the cells are done (FinderCellsSort): an entry lies among
  // those of units far off along the other axis, which other threads are moving
  if (CellsWalking()) {
    const int nId = static_cast<int>(this - CUnit::Head()) + 1;
    const finder_cell_t u = g_finderUnit[nId];
    if (u.nCell != 0) {
      FinderGridPut(nId, u.nLeft + nX, u.nRight + nX, u.nTop + nY, u.nBottom + nY);
      return;
    }
  }
#endif
  int nLeft = g_pos_sort_x[UNIT_BOUND_LEFT(this)].nCoord + nX;
  g_pos_sort_x[UNIT_BOUND_LEFT(this)].nCoord = nLeft;
  int nRight = g_pos_sort_x[UNIT_BOUND_RIGHT(this)].nCoord + nX;
  g_pos_sort_x[UNIT_BOUND_RIGHT(this)].nCoord = nRight;
  int nTop = g_pos_sort_y[UNIT_BOUND_TOP(this)].nCoord + nY;
  g_pos_sort_y[UNIT_BOUND_TOP(this)].nCoord = nTop;
  int nBottom = g_pos_sort_y[UNIT_BOUND_BOTTOM(this)].nCoord + nY;
  g_pos_sort_y[UNIT_BOUND_BOTTOM(this)].nCoord = nBottom;
#ifdef HX_FINDER_DENSE
  // Hyperion: a unit of a cell's walk with no record in the grid
  if (CellsWalking()) {
    FinderSideUnit(this);
    return;
  }
  // Hyperion: each edge's walk in one go (FinderEdgeMove), in the walks' order
  if (nX > 0) {
    UNIT_BOUND_RIGHT(this) = FinderEdgeMove(g_pos_sort_x, g_finder_side_x, 0, UNIT_BOUND_RIGHT(this), nRight, 1);
    UNIT_BOUND_LEFT(this) = FinderEdgeMove(g_pos_sort_x, g_finder_side_x, 0, UNIT_BOUND_LEFT(this), nLeft, 1);
  } else if (nX < 0) {
    UNIT_BOUND_LEFT(this) = FinderEdgeMove(g_pos_sort_x, g_finder_side_x, 0, UNIT_BOUND_LEFT(this), nLeft, -1);
    UNIT_BOUND_RIGHT(this) = FinderEdgeMove(g_pos_sort_x, g_finder_side_x, 0, UNIT_BOUND_RIGHT(this), nRight, -1);
  }
  if (nY > 0) {
    UNIT_BOUND_BOTTOM(this) = FinderEdgeMove(g_pos_sort_y, g_finder_side_y, 2, UNIT_BOUND_BOTTOM(this), nBottom, 1);
    UNIT_BOUND_TOP(this) = FinderEdgeMove(g_pos_sort_y, g_finder_side_y, 2, UNIT_BOUND_TOP(this), nTop, 1);
  } else if (nY < 0) {
    UNIT_BOUND_TOP(this) = FinderEdgeMove(g_pos_sort_y, g_finder_side_y, 2, UNIT_BOUND_TOP(this), nTop, -1);
    UNIT_BOUND_BOTTOM(this) = FinderEdgeMove(g_pos_sort_y, g_finder_side_y, 2, UNIT_BOUND_BOTTOM(this), nBottom, -1);
  }
#else
  if (nX > 0) {
    while (UNIT_BOUND_RIGHT(this) + 1 < (int)CUnit__nSorted &&
           nRight > g_pos_sort_x[UNIT_BOUND_RIGHT(this) + 1].nCoord) {
      TrackXShift(g_pos_sort_x, UNIT_BOUND_RIGHT(this) + 1, -1);
      ++UNIT_BOUND_RIGHT(this);
    }
    while (UNIT_BOUND_LEFT(this) + 1 < (int)CUnit__nSorted &&
           nLeft > g_pos_sort_x[UNIT_BOUND_LEFT(this) + 1].nCoord) {
      TrackXShift(g_pos_sort_x, UNIT_BOUND_LEFT(this) + 1, -1);
      ++UNIT_BOUND_LEFT(this);
    }
  } else if (nX < 0) {
    while (UNIT_BOUND_LEFT(this) > 0 &&
           nLeft < g_pos_sort_x[UNIT_BOUND_LEFT(this) - 1].nCoord) {
      TrackXShift(g_pos_sort_x, UNIT_BOUND_LEFT(this) - 1, 1);
      --UNIT_BOUND_LEFT(this);
    }
    while (UNIT_BOUND_RIGHT(this) > 0 &&
           nRight < g_pos_sort_x[UNIT_BOUND_RIGHT(this) - 1].nCoord) {
      TrackXShift(g_pos_sort_x, UNIT_BOUND_RIGHT(this) - 1, 1);
      --UNIT_BOUND_RIGHT(this);
    }
  }
  if (nY > 0) {
    while (UNIT_BOUND_BOTTOM(this) + 1 < (int)CUnit__nSorted &&
           nBottom > g_pos_sort_y[UNIT_BOUND_BOTTOM(this) + 1].nCoord) {
      TrackYShift(g_pos_sort_y, UNIT_BOUND_BOTTOM(this) + 1, -1);
      ++UNIT_BOUND_BOTTOM(this);
    }
    while (UNIT_BOUND_TOP(this) + 1 < (int)CUnit__nSorted &&
           nTop > g_pos_sort_y[UNIT_BOUND_TOP(this) + 1].nCoord) {
      TrackYShift(g_pos_sort_y, UNIT_BOUND_TOP(this) + 1, -1);
      ++UNIT_BOUND_TOP(this);
    }
  } else if (nY < 0) {
    while (UNIT_BOUND_TOP(this) > 0 &&
           nTop < g_pos_sort_y[UNIT_BOUND_TOP(this) - 1].nCoord) {
      TrackYShift(g_pos_sort_y, UNIT_BOUND_TOP(this) - 1, 1);
      --UNIT_BOUND_TOP(this);
    }
    while (UNIT_BOUND_BOTTOM(this) > 0 &&
           nBottom < g_pos_sort_y[UNIT_BOUND_BOTTOM(this) - 1].nCoord) {
      TrackYShift(g_pos_sort_y, UNIT_BOUND_BOTTOM(this) - 1, 1);
      --UNIT_BOUND_BOTTOM(this);
    }
  }
#endif
  FinderSideUnit(this);  // Hyperion
}
