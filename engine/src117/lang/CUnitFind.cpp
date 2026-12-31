// CUnitFind.cpp -- finding units by position, region and range: the point, rect
// and region searches over the two bound orderings, the nested-iteration stack
// they run on, and the box-to-box distance bodies. Bodies are in oracle address
// order.

#include "oc_data.h"  // Hyperion: OC_VA
#include <stdio.h>    // Hyperion: HYPERION_FINDER_CHECK
#include <string.h>   // memset, for the finder array clears

#include "../h/CUnitFind.h"
#include "../h/hxrules.h"  // Hyperion: HX_OPT_EUD
#include "../h/CUnit.h"
#include "../h/CSprite.h"
#include "../h/CUnitBounds.h"
#include "../h/CUnitSearches.h"
#include "../h/sai.h"
#include "../h/order.h"
#include "../h/CTarget.h"
#include "../h/rect16.h"
#include "../gen/globals117.h"
#include "../h/finderidx.h"  // Hyperion: FinderIdx, the finder's indices
#include "../h/cells.h"      // Hyperion: a cell's walk takes its lists from the grid
#include <algorithm>  // Hyperion: std::sort
#include <vector>

// The units.dat flag the distance bodies test, from
// `test byte ptr [edx*4+521660h], 10h`.
#define UNIT_FLAG_SUBUNIT 0x10

// The globals this TU reaches, dual-spelled, one #ifdef per name.

#ifdef OC_DLL_MODE
#define sgdwMaxSizeX_g   (*reinterpret_cast<DWORD *>(OC_VA(0x5D6E40u)))
#define sgdwMaxSizeY_g   (*reinterpret_cast<DWORD *>(OC_VA(0x5D6E44u)))
#define sgOpenLists      (*reinterpret_cast<int *>(OC_VA(0x5D6E48u)))
#define dword_5D6E4C     (reinterpret_cast<int *>(OC_VA(0x5D6E4Cu)))
#define g_find_idx_begin (*reinterpret_cast<int *>(OC_VA(0x5D6E5Cu)))
#define g_find_arr_flag  (reinterpret_cast<int *>(OC_VA(0x5D6E60u)))
#define g_find_arr_unit  (reinterpret_cast<CUnit **>(OC_VA(0x5D88F8u)))
#define g_find_flag      (*reinterpret_cast<int *>(OC_VA(0x5DA38Cu)))
#define g_pos_sort_x     (reinterpret_cast<pos_sort_ent_t *>(OC_VA(0x5C99B8u)))
#define g_pos_sort_y     (reinterpret_cast<pos_sort_ent_t *>(OC_VA(0x5D03F8u)))
#define sgUnitsMem       (reinterpret_cast<CUnit *>(OC_VA(0x5DA3A0u)))
#else
extern DWORD sgdwMaxSizeX_g;
extern DWORD sgdwMaxSizeY_g;
extern int sgOpenLists;
extern int dword_5D6E4C[4] OC_UNALIGNED;
extern int g_find_idx_begin;
extern int g_find_arr_flag[POOL_UNITS_STORE + 1];
extern CUnit *g_find_arr_unit[POOL_UNITS_STORE + 1] OC_UNALIGNED;
extern int g_find_flag;
extern pos_sort_ent_t g_pos_sort_x[POOL_FINDER_STORE];
extern pos_sort_ent_t g_pos_sort_y[POOL_FINDER_STORE];
extern CUnit sgUnitsMem[POOL_UNITS_STORE];
#endif
#ifdef OC_DLL_MODE
#define CUnit__nSorted   (*reinterpret_cast<int *>(OC_VA(0x5C99B0u)))
#else
extern int CUnit__nSorted;
#endif

// CUnit +0x13C/+0x140/+0x144/+0x148 are the four unit-finder bound indices,
// still inside CUnit.h's `_unmapped_138[0x18]` and reached through it here.
// +0x13C/+0x140 index g_pos_sort_x, +0x144/+0x148 index g_pos_sort_y.
#define BOUND_LEFT(u)   FinderIdx(u, 0)  // Hyperion: finderidx.h
#define BOUND_RIGHT(u)  FinderIdx(u, 1)  // Hyperion: finderidx.h
#define BOUND_TOP(u)    FinderIdx(u, 2)  // Hyperion: finderidx.h
#define BOUND_BOTTOM(u) FinderIdx(u, 3)  // Hyperion: finderidx.h

// The same four indices read unsigned. Kept separate from BOUND_* above: a
// comparison's signedness is a one-byte lever, so the two spellings are not
// interchangeable.
#define UNIT_BOUND_LEFT(u)   (reinterpret_cast<DWORD &>(FinderIdx(u, 0)))  // Hyperion: finderidx.h
#define UNIT_BOUND_RIGHT(u)  (reinterpret_cast<DWORD &>(FinderIdx(u, 1)))  // Hyperion: finderidx.h
#define UNIT_BOUND_TOP(u)    (reinterpret_cast<DWORD &>(FinderIdx(u, 2)))  // Hyperion: finderidx.h
#define UNIT_BOUND_BOTTOM(u) (reinterpret_cast<DWORD &>(FinderIdx(u, 3)))  // Hyperion: finderidx.h

// The unit's collision box: its sprite position widened by the per-type
// extents. Same four statements as collide.cpp's w73a_bounds, which is what
// keeps the arithmetic 16-bit; wPosY is read before wPosX and pDim after both,
// or the two coordinates swap registers and the caller's arms tail-merge.
static void unit_bounds(CUnit *pUnit, mrect_t *pBox)
{
  CSprite *pSprite = pUnit->pSprite;
  upos_t wPosY = pSprite->wPosY;
  upos_t wPosX = pSprite->wPosX;
  const rect16_t *pDim = &gUnitBoundBox[pUnit->wType];

  pBox->top    = wPosY - pDim->top;
  pBox->bottom = wPosY + pDim->bottom;
  pBox->left   = wPosX - pDim->left;
  pBox->right  = wPosX + pDim->right;
}

// The unit ids in the two bound orderings are one-based, and zero means no
// unit; same spelling as CUnitBounds.cpp so both TUs read the slot alike.
static CUnit *unit_from_bound_id(DWORD dwUnitId)
{
  return dwUnitId == 0 ? 0 : CUnit::Head() + dwUnitId - 1;
}

// Hyperion: a list of a cell's walk ended after its n units (cells.h)
static CUnit **CellListDone(CUnit **ppList, int n, const char *pszWhere)
{
  if (g_bCellsCheck)
    for (int i = 0; i < n; ++i)
      CellCheckRead(ppList[i], pszWhere);
  CellListClose(ppList + n);
  return ppList;
}

// Hyperion: one of the sweep's scans, from entry i in direction nDir while the entries'
// coordinates stay within nLimit, keeping each other unit whose side record meets [nLow,
// nHigh]. Each entry is written and the write pointer moved on by whether it is kept, so the
// scan takes no branch on the test: in a crowd it rejects most of what it reads.
template <int nDir>
static CUnit **SweepScan(const pos_sort_ent_t *pArr, const finder_side_t *pSide, int i,
                         int nCount, int nLimit, int nLow, int nHigh, DWORD dwSelf,
                         CUnit **ppWrite)
{
  CUnit *const pBase = CUnit::Head() - 1;
  for (; nDir > 0 ? i < nCount : i >= 0; i += nDir) {
    const int nCoord = pArr[i].nCoord;
    if (nDir > 0 ? nCoord > nLimit : nCoord < nLimit)
      break;
    const DWORD dwId = pArr[i].dwUnitId;
    const finder_side_t &side = pSide[i];
    *ppWrite = dwId != 0 ? pBase + dwId : NULL;
    ppWrite += (dwId != dwSelf) & (side.nHigh >= nLow) & (side.nLow <= nHigh);
  }
  return ppWrite;
}

// oracle 0x4217F0 (1002 B). The units a move by (nArg0, nArg1) would sweep into:
// one outward scan per axis, on the side the delta's sign picks, each first
// backing up over the entries that share the starting coordinate.
// The bases share one short[4] (see GetUnitsInRectangle); the first scan's limit
// is aEdge[2] itself. The deltas are if/else locals, not the parameters.
intptr_t CUnit::GetUnitsInMoveSweep(int nArg0, int nArg1)
{
  CUnit **ppHead;
  CUnit **ppWrite;
  short aEdge[4];
  int nDx;
  int nDy;
  int i;
  point16_t lim;
  point16_t lh;

  if ((this->pSprite->flags.b & 0x20) != 0) {
    nDy = 0;
    nDx = 0;
  } else {
    nDx = nArg0;
    nDy = nArg1;
  }
  if (CellsWalking()) {  // Hyperion: from the grid, in the scans' order (FinderCellSweep)
    CUnit **ppList = CellListOpen();
    return (intptr_t)CellListDone(ppList, FinderCellSweep(this, nDx, nDy, ppList), "GetUnitsInMoveSweep");
  }

  dword_5D6E4C[sgOpenLists] = g_find_idx_begin;
  ++sgOpenLists;
  ppHead = &g_find_arr_unit[g_find_idx_begin];
  ppWrite = ppHead;
  // Hyperion: the scans without a branch on each entry's test, but for the side records'
  // check, which reads each through FinderSideX
  const bool bFast = !g_bFinderSideCheck;
  const DWORD dwSelf = static_cast<DWORD>(this - CUnit::Head()) + 1;

  if ((short)nDx > 0) {
    aEdge[0] = g_pos_sort_x[UNIT_BOUND_RIGHT(this)].nCoord;
    aEdge[2] = aEdge[0] + nDx;
    lh.x = g_pos_sort_y[UNIT_BOUND_TOP(this)].nCoord + nDy;
    lh.y = g_pos_sort_y[UNIT_BOUND_BOTTOM(this)].nCoord + nDy;
    i = UNIT_BOUND_RIGHT(this);
    do {
      --i;
    } while (g_pos_sort_x[i].nCoord == aEdge[0]);
    if (bFast)
      ppWrite = SweepScan<1>(g_pos_sort_x, g_finder_side_x, i + 1, CUnit__nSorted, aEdge[2],
                             lh.x, lh.y, dwSelf, ppWrite);
    else
    for (++i; i < CUnit__nSorted; i++) {
      CUnit *pUnit;

      if (g_pos_sort_x[i].nCoord > aEdge[2]) {
        break;
      }
      const finder_side_t &side = FinderSideX(i);  // Hyperion: its top and bottom, not the unit's
      pUnit = unit_from_bound_id(g_pos_sort_x[i].dwUnitId);
      if (pUnit != this && side.nHigh >= lh.x && side.nLow <= lh.y) {
        *ppWrite = pUnit;
        ++ppWrite;
      }
    }
  } else if ((short)nDx < 0) {
    aEdge[2] = g_pos_sort_x[UNIT_BOUND_LEFT(this)].nCoord;
    lim.x = aEdge[2] + nDx;
    lh.x = g_pos_sort_y[UNIT_BOUND_TOP(this)].nCoord + nDy;
    lh.y = g_pos_sort_y[UNIT_BOUND_BOTTOM(this)].nCoord + nDy;
    i = UNIT_BOUND_LEFT(this);
    do {
      ++i;
    } while (g_pos_sort_x[i].nCoord == aEdge[2]);
    if (bFast)
      ppWrite = SweepScan<-1>(g_pos_sort_x, g_finder_side_x, i - 1, CUnit__nSorted, lim.x,
                              lh.x, lh.y, dwSelf, ppWrite);
    else
    for (--i; i >= 0; i--) {
      CUnit *pUnit;

      if (g_pos_sort_x[i].nCoord < lim.x) {
        break;
      }
      const finder_side_t &side = FinderSideX(i);  // Hyperion: its top and bottom, not the unit's
      pUnit = unit_from_bound_id(g_pos_sort_x[i].dwUnitId);
      if (pUnit != this && side.nHigh >= lh.x && side.nLow <= lh.y) {
        *ppWrite = pUnit;
        ++ppWrite;
      }
    }
  }

  if ((short)nDy > 0) {
    aEdge[1] = g_pos_sort_y[UNIT_BOUND_BOTTOM(this)].nCoord;
    lim.x = aEdge[1] + nDy;
    lh.x = g_pos_sort_x[UNIT_BOUND_LEFT(this)].nCoord + nDx;
    lh.y = g_pos_sort_x[UNIT_BOUND_RIGHT(this)].nCoord + nDx;
    i = UNIT_BOUND_BOTTOM(this);
    do {
      --i;
    } while (g_pos_sort_y[i].nCoord == aEdge[1]);
    if (bFast)
      ppWrite = SweepScan<1>(g_pos_sort_y, g_finder_side_y, i + 1, CUnit__nSorted, lim.x,
                             lh.x, lh.y, dwSelf, ppWrite);
    else
    for (++i; i < CUnit__nSorted; i++) {
      CUnit *pUnit;

      if (g_pos_sort_y[i].nCoord > lim.x) {
        break;
      }
      const finder_side_t &side = FinderSideY(i);  // Hyperion: its left and right, not the unit's
      pUnit = unit_from_bound_id(g_pos_sort_y[i].dwUnitId);
      if (pUnit != this && side.nHigh >= lh.x && side.nLow <= lh.y) {
        *ppWrite = pUnit;
        ++ppWrite;
      }
    }
  } else if ((short)nDy < 0) {
    aEdge[3] = g_pos_sort_y[UNIT_BOUND_TOP(this)].nCoord;
    lim.x = aEdge[3] + nDy;
    lh.x = g_pos_sort_x[UNIT_BOUND_LEFT(this)].nCoord + nDx;
    lh.y = g_pos_sort_x[UNIT_BOUND_RIGHT(this)].nCoord + nDx;
    i = UNIT_BOUND_TOP(this);
    do {
      ++i;
    } while (g_pos_sort_y[i].nCoord == aEdge[3]);
    if (bFast)
      ppWrite = SweepScan<-1>(g_pos_sort_y, g_finder_side_y, i - 1, CUnit__nSorted, lim.x,
                              lh.x, lh.y, dwSelf, ppWrite);
    else
    for (--i; i >= 0; i--) {
      CUnit *pUnit;

      if (g_pos_sort_y[i].nCoord < lim.x) {
        break;
      }
      const finder_side_t &side = FinderSideY(i);  // Hyperion: its left and right, not the unit's
      pUnit = unit_from_bound_id(g_pos_sort_y[i].dwUnitId);
      if (pUnit != this && side.nHigh >= lh.x && side.nLow <= lh.y) {
        *ppWrite = pUnit;
        ++ppWrite;
      }
    }
  }

  *ppWrite = NULL;
  g_find_idx_begin = (int)(ppWrite + 1 - g_find_arr_unit);
  return (intptr_t)ppHead;
}

// oracle 0x421BE0 (149 B). Clear the finder's arrays and the nested-iteration
// stack, then cache the widest and tallest unit bounding box.
//
// The box pointer stays an unnamed subexpression: a local for it moves the
// induction anchor off the record's first field. The two closing stores are
// 16 bits wide although every reader of the globals loads four.
void cunitfind_init()
{
  int i;
  int nW;
  int nH;
  WORD wMaxX;
  WORD wMaxY;

  g_find_idx_begin = 0;
  memset(g_find_arr_flag, 0, (g_pools.units + 1) * sizeof(g_find_arr_flag[0]));
  memset(g_find_arr_unit, 0, (g_pools.units + 1) * sizeof(g_find_arr_unit[0]));  // Hyperion: 0x1A94 in 1.17
  sgOpenLists = 0;
  memset(dword_5D6E4C, 0, 16);

  wMaxX = 0;
  wMaxY = 0;
  i = 228;
  do {
    --i;
    nW = gUnitBoundBox[i].left + gUnitBoundBox[i].right + 1;
    nH = gUnitBoundBox[i].top + gUnitBoundBox[i].bottom + 1;
    if (nW > wMaxX) {
      wMaxX = (WORD)nW;
    }
    if (nH > wMaxY) {
      wMaxY = (WORD)nH;
    }
  } while (i != 0);

  *reinterpret_cast<WORD *>(&sgdwMaxSizeX_g) = wMaxX;
  *reinterpret_cast<WORD *>(&sgdwMaxSizeY_g) = wMaxY;
}

// oracle 0x421C80 (309 B). Of the units near (nArg0, nArg1), keep the ones
// whose bounding box would touch this unit's box placed at that point, and
// compact the list in place.
//
// get_units_in_rect (oracle 0x422330) has to be defined in this TU: only then
// does MSVC see that the callee does not capture &rc and keep the frame at 0x18,
// against 0x1C with an external declaration. The unit's four edges go through a
// rect16_t local, since four loose shorts let MSVC sink each edge into the arm of
// the test that reads it, twenty bytes more; the two half-extents stay unnamed
// subexpressions, where a WORD local re-widens each one with a movzx.
//
intptr_t CUnit::sub_421C80(int nArg0, int nArg1)
{
  rect16_t rc;
  CUnit **ppList;
  CUnit **ppWrite;
  CUnit **ppRead;
  CUnit *pUnit;

  rc.left = (short)(nArg0 - ((WORD)sgdwMaxSizeX_g >> 1) - 1);
  rc.top = (short)(nArg1 - ((WORD)sgdwMaxSizeY_g >> 1) - 1);
  rc.right = (short)(nArg0 + 1 + ((WORD)sgdwMaxSizeX_g >> 1));
  rc.bottom = (short)(nArg1 + 1 + ((WORD)sgdwMaxSizeY_g >> 1));

  ppList = get_units_in_rect(&rc);

  ppWrite = ppList;
  ppRead = ppList;
  pUnit = *ppList;
  while (pUnit != NULL) {
    CSprite *pSprite = pUnit->pSprite;
    spos_t sPosY = pSprite->wPosY;
    spos_t sPosX = pSprite->wPosX;
    rect16_t *pBox = &gUnitBoundBox[pUnit->wType];
    mrect_t  rcU;

    rcU.top = PosS(sPosY - pBox->top);
    rcU.bottom = PosS(pBox->bottom + sPosY);
    rcU.left = PosS(sPosX - pBox->left);
    rcU.right = PosS(pBox->right + sPosX);

    rcU.left = PosS(rcU.left - gUnitBoundBox[this->wType].right - 1);
    rcU.right = PosS(rcU.right + gUnitBoundBox[this->wType].left + 1);
    rcU.top = PosS(rcU.top - gUnitBoundBox[this->wType].bottom - 1);
    rcU.bottom = PosS(rcU.bottom + gUnitBoundBox[this->wType].top + 1);

    if (rcU.left <= PosS(nArg0) && rcU.right >= PosS(nArg0)
        && rcU.top <= PosS(nArg1) && rcU.bottom >= PosS(nArg1)) {
      *ppWrite = pUnit;
      ++ppWrite;
    }

    ++ppRead;
    pUnit = *ppRead;
  }

  *ppWrite = NULL;
  return (intptr_t)ppList;
}

// Hyperion: the walk's length past which the grid answers
enum { FIND_GRID_WALK = 96 };

// oracle 0x421DC0 (910 B). The units whose bound entries overlap this unit's,
// walking out from its four bound entries until the limit grown by (nArg0, nArg1).
// The four bases share one short[4] so each stays in memory for the dword-read
// limit add; the first scan's upper bound is aEdge[3] itself. Lo, hi and the
// limit are point16_t fields so they keep two-byte homes.
intptr_t CUnit::GetUnitsInRectangle(int nArg0, int nArg1)
{
  CUnit **ppHead;
  CUnit **ppWrite;
  int i;
  point16_t lim;
  short aEdge[4];

  if (CellsWalking()) {  // Hyperion: from the grid, in the walks' order (FinderCellAround)
    CUnit **ppList = CellListOpen();
    const int n = (this->pSprite->flags.b & 0x20) != 0 ? 0 : FinderCellAround(this, nArg0, nArg1, ppList);
    return (intptr_t)CellListDone(ppList, n, "GetUnitsInRectangle");
  }
  dword_5D6E4C[sgOpenLists] = g_find_idx_begin;
  ++sgOpenLists;
  ppHead = &g_find_arr_unit[g_find_idx_begin];
  ppWrite = ppHead;

  if ((this->pSprite->flags.b & 0x20) != 0) {
    *ppWrite = NULL;
    g_find_idx_begin = (int)(ppWrite + 1 - g_find_arr_unit);
    return (intptr_t)ppHead;
  }

  // Hyperion: long walks are answered from the grid (FinderGridAround), in their order; the
  // walks' lengths from where each would stop
  int nGrid = -1;
  {
    const int nWalk = (SearchFinder(g_pos_sort_x, static_cast<short>(nArg0 + g_pos_sort_x[UNIT_BOUND_RIGHT(this)].nCoord), 1) - UNIT_BOUND_RIGHT(this)) +
                      (UNIT_BOUND_LEFT(this) - SearchFinder(g_pos_sort_x, static_cast<short>(g_pos_sort_x[UNIT_BOUND_LEFT(this)].nCoord - nArg0), 1)) +
                      (SearchFinder(g_pos_sort_y, static_cast<short>(nArg1 + g_pos_sort_y[UNIT_BOUND_BOTTOM(this)].nCoord), 1) - UNIT_BOUND_BOTTOM(this)) +
                      (UNIT_BOUND_TOP(this) - SearchFinder(g_pos_sort_y, static_cast<short>(g_pos_sort_y[UNIT_BOUND_TOP(this)].nCoord - nArg1), 1));
    if (nWalk > FIND_GRID_WALK || g_bFinderSideCheck) {
      nGrid = FinderGridAround(this, nArg0, nArg1, ppWrite);
      if (!g_bFinderSideCheck) {
        ppWrite[nGrid] = NULL;
        g_find_idx_begin = (int)(ppWrite + nGrid + 1 - g_find_arr_unit);
        return (intptr_t)ppHead;
      }
    }
  }
  static std::vector<CUnit *> s_grid;  // HYPERION_FINDER_CHECK: the grid's, to compare
  if (nGrid >= 0)
    s_grid.assign(ppWrite, ppWrite + nGrid);

  {
    point16_t lh;

    aEdge[0] = g_pos_sort_x[UNIT_BOUND_RIGHT(this)].nCoord;
    lim.x = nArg0 + aEdge[0];
    lh.x = g_pos_sort_y[UNIT_BOUND_TOP(this)].nCoord - nArg1;
    aEdge[3] = g_pos_sort_y[UNIT_BOUND_BOTTOM(this)].nCoord + nArg1;
    for (i = UNIT_BOUND_RIGHT(this) + 1; i < CUnit__nSorted; i++) {
      CUnit *pUnit;

      if (g_pos_sort_x[i].nCoord >= lim.x) {
        break;
      }
      pUnit = unit_from_bound_id(g_pos_sort_x[i].dwUnitId);
      if (pUnit != this
          && g_pos_sort_y[UNIT_BOUND_BOTTOM(pUnit)].nCoord >= lh.x
          && g_pos_sort_y[UNIT_BOUND_TOP(pUnit)].nCoord < aEdge[3]) {
        *ppWrite = pUnit;
        ++ppWrite;
      }
    }
  }

  {
    point16_t lh;

    aEdge[2] = g_pos_sort_x[UNIT_BOUND_LEFT(this)].nCoord;
    lim.x = aEdge[2] - nArg0;
    lh.x = g_pos_sort_y[UNIT_BOUND_TOP(this)].nCoord - nArg1;
    lh.y = g_pos_sort_y[UNIT_BOUND_BOTTOM(this)].nCoord + nArg1;
    for (i = UNIT_BOUND_LEFT(this) - 1; i >= 0; i--) {
      CUnit *pUnit;

      if (g_pos_sort_x[i].nCoord < lim.x) {
        break;
      }
      pUnit = unit_from_bound_id(g_pos_sort_x[i].dwUnitId);
      if (pUnit != this
          && g_pos_sort_y[UNIT_BOUND_BOTTOM(pUnit)].nCoord >= lh.x
          && g_pos_sort_y[UNIT_BOUND_TOP(pUnit)].nCoord < lh.y) {
        *ppWrite = pUnit;
        ++ppWrite;
      }
    }
  }

  {
    point16_t lh;

    aEdge[1] = g_pos_sort_y[UNIT_BOUND_BOTTOM(this)].nCoord;
    lim.x = nArg1 + aEdge[1];
    lh.x = g_pos_sort_x[UNIT_BOUND_LEFT(this)].nCoord;
    lh.y = g_pos_sort_x[UNIT_BOUND_RIGHT(this)].nCoord;
    for (i = UNIT_BOUND_BOTTOM(this) + 1; i < CUnit__nSorted; i++) {
      CUnit *pUnit;

      if (g_pos_sort_y[i].nCoord >= lim.x) {
        break;
      }
      pUnit = unit_from_bound_id(g_pos_sort_y[i].dwUnitId);
      if (pUnit != this
          && g_pos_sort_x[UNIT_BOUND_RIGHT(pUnit)].nCoord >= lh.x
          && g_pos_sort_x[UNIT_BOUND_LEFT(pUnit)].nCoord < lh.y) {
        *ppWrite = pUnit;
        ++ppWrite;
      }
    }
  }

  {
    point16_t lh;

    aEdge[3] = g_pos_sort_y[UNIT_BOUND_TOP(this)].nCoord;
    lim.x = aEdge[3] - nArg1;
    lh.x = g_pos_sort_x[UNIT_BOUND_LEFT(this)].nCoord;
    lh.y = g_pos_sort_x[UNIT_BOUND_RIGHT(this)].nCoord;
    for (i = UNIT_BOUND_TOP(this) - 1; i >= 0; i--) {
      CUnit *pUnit;

      if (g_pos_sort_y[i].nCoord < lim.x) {
        break;
      }
      pUnit = unit_from_bound_id(g_pos_sort_y[i].dwUnitId);
      if (pUnit != this
          && g_pos_sort_x[UNIT_BOUND_RIGHT(pUnit)].nCoord >= lh.x
          && g_pos_sort_x[UNIT_BOUND_LEFT(pUnit)].nCoord < lh.y) {
        *ppWrite = pUnit;
        ++ppWrite;
      }
    }
  }

  *ppWrite = NULL;
  g_find_idx_begin = (int)(ppWrite + 1 - g_find_arr_unit);
  if (nGrid >= 0) {
    static unsigned s_nChecked;
    if (nGrid != ppWrite - ppHead || !std::equal(s_grid.begin(), s_grid.end(), ppHead))
      FinderSideDiffer("GetUnitsInRectangle's grid", nGrid);
    else if (++s_nChecked % 65536 == 0)
      if (FILE *f = fopen("hyperion_finder_check.log", "a")) {
        fprintf(f, "GetUnitsInRectangle: %u more of the grid's answers the same\n", 65536u);
        fclose(f);
      }
  }
  return (intptr_t)ppHead;
}

// oracle 0x422150 (147 B). Units whose sprite covers the point, searched over a
// +/-32 pixel box around it.
//
// The narrowed x is a local set after the entry test, so it takes EAX and nX's
// home [ebp-4]; with both conversions in the call the y one gets EAX instead.
CUnit **__fastcall get_units_at_cursor_point(int nX, int nY)
{
  mrect_t  rc;
  CUnit **ppList;
  CUnit **ppRead;
  CUnit **ppWrite;
  CUnit *pUnit;

  rc.left = PosS(nX - 32);
  rc.top = PosS(nY - 32);
  rc.right = PosS(nX + 32 + sgdwMaxSizeX_g);
  rc.bottom = PosS(nY + 32 + sgdwMaxSizeY_g);

  ppList = get_units_in_rect(&rc);
  ppRead = ppList;
  ppWrite = ppList;
  if ((pUnit = *ppRead) != NULL) {
    int x = PosS(nX);

    do {
      if (pUnit->pSprite->IsUnderPoint(x, PosS(nY)))
        *ppWrite++ = pUnit;
      ++ppRead;
    } while ((pUnit = *ppRead) != NULL);
  }

  *ppWrite = NULL;
  return ppList;
}

// oracle 0x4221F0 (182 B). Units whose collision box covers one pixel.
CUnit **__fastcall get_units_at_point(spos_t sX, spos_t sY)
{
  mrect_t  rc;
  CUnit **ppList;
  CUnit **ppRead;
  CUnit **ppWrite;
  CUnit *pUnit;

  rc.left = sX;
  rc.right = PosS(sX + sgdwMaxSizeX_g);
  rc.top = sY;
  rc.bottom = PosS(sY + sgdwMaxSizeY_g);

  ppList = get_units_in_rect(&rc);
  ppRead = ppList;
  ppWrite = ppList;
  while ((pUnit = *ppRead) != NULL) {
    if (g_pos_sort_x[BOUND_LEFT(pUnit)].nCoord <= sX
        && sX < g_pos_sort_x[BOUND_RIGHT(pUnit)].nCoord
        && g_pos_sort_y[BOUND_TOP(pUnit)].nCoord <= sY
        && sY < g_pos_sort_y[BOUND_BOTTOM(pUnit)].nCoord)
      *ppWrite++ = pUnit;
    ++ppRead;
  }

  *ppWrite = NULL;
  return ppList;
}

// oracle 0x4222B0 (24 B). Pop one level of the nested-iteration stack and
// restore the begin index the enclosing walk was using.
//
// The depth has to reach a named local: the oracle reuses the decremented
// value as the index. The list parameter is never read here, but 46 of the 47
// call sites set ECX, so it is real and the declaration keeps it.
void __fastcall finish_unit_iteration(CUnit ** /*ppList*/)
{
  if (CellsWalking()) {  // Hyperion: the thread's own stack of lists
    CellListPop();
    return;
  }
  int nOpen = --sgOpenLists;

  g_find_idx_begin = dword_5D6E4C[nOpen];
}

// oracle 0x4222D0 (83 B). Keep only the units whose own region is this one:
// search the region's bounding rectangle, then compact the list in place.
//
// The region compare is 16-bit because GetRegion_CUnit returns a WORD. Reading
// the walked unit out of the loop condition binds the read cursor to ESI and
// the write cursor to EDI.
static int s_nFindRegion = -1;  // Hyperion: get_units_in_region's, while it searches

void FinderSearchSkipped(void)
{
  int nFlag = g_find_flag + 1;
  if (nFlag == 0)
    nFlag = 1;
  g_find_flag = nFlag;
}

void FinderRegionEach(WORD nRegion, void (*pfn)(CUnit *, void *), void *pv, int nEnemiesOf)
{
  rect16_t bounds;
  GetRegionBounds(nRegion, &bounds);
  const mrect_t rc = bounds;
  FinderSearchSkipped();
  // the search finds nothing when no y entry is in the box (get_units_in_rect's nYEnd)
  const int nYBegin = SearchFinder(g_pos_sort_y, rc.top, 1);
  if (nYBegin >= static_cast<int>(CUnit__nSorted) || g_pos_sort_y[nYBegin].nCoord >= rc.bottom)
    return;
  struct Ctx {
    WORD nRegion;
    void (*pfn)(CUnit *, void *);
    void *pv;
  } ctx = {nRegion, pfn, pv};
  finder_owners_t owners;
  if ((g_hxRuleOptions & HX_OPT_EUD) != 0)
    nEnemiesOf = -1;  // the grid's owners may lag a trigger's write (FindOwners)
  if (nEnemiesOf >= 0) {
    // IsEnemyUnit of the player, an owner at a time; a neutral unit's is its sprite's to say
    const int nSlots = PlayerSlots();
    owners.nOnly = -1;
    owners.dwFlags = 0;
    owners.qFold = 0;
    memset(owners.abKeep, 0, sizeof owners.abKeep);
    for (int p = 0; p < nSlots; ++p)
      if (p == 11 || sgbAlliances_g[nEnemiesOf][p] == 0) {
        owners.abKeep[p] = 1;
        owners.qFold |= FinderOwnersOf(p);
      }
  }
  // the grid's squares know their regions, so the region's box is not all read (FinderGridRegionEach)
  static const bool s_bPlain = getenv("HYPERION_REGION_PLAIN") != NULL;
  if (!s_bPlain) {
    FinderGridRegionEach(rc.left, rc.top, rc.right, rc.bottom, nRegion, pfn, pv, nEnemiesOf >= 0 ? &owners : NULL);
    return;
  }
  FinderGridRectEach(rc.left, rc.top, rc.right, rc.bottom, [](CUnit *pUnit, void *p) {
    const Ctx &c = *static_cast<const Ctx *>(p);
    if (GetRegion_CUnit(pUnit) == c.nRegion)
      c.pfn(pUnit, c.pv);
  }, &ctx, nEnemiesOf >= 0 ? &owners : NULL);
}

CUnit **__fastcall get_units_in_region(WORD nRegion)
{
  rect16_t bounds;
  CUnit **ppList;
  CUnit **ppRead;
  CUnit **ppWrite;
  CUnit *pUnit;

  GetRegionBounds(nRegion, &bounds);
  // Hyperion: the search keeps the region's units alone, which the loop below keeps
  s_nFindRegion = nRegion;
  ppList = get_units_in_rect(&bounds);
  s_nFindRegion = -1;

  ppRead = ppList;
  ppWrite = ppList;
  while ((pUnit = *ppRead) != NULL) {
    if (GetRegion_CUnit(pUnit) == nRegion)
      *ppWrite++ = *ppRead;
    ++ppRead;
  }

  *ppWrite = NULL;
  return ppList;
}

// oracle 0x422330 (292 B). Walk the x-ordered bounds list between the
// rectangle's edges, stamp each unit id once, and keep the units whose y bounds
// straddle the rectangle too.
//
// The loop reads g_find_flag itself, not a local copy. The rectangle's top is
// read between computing the stamp and storing it; either side costs two bytes.

CUnit *g_pFindEnemiesOf;
int g_nFindPlayer = -1;
CUnit *g_pFindFoesOf;
unsigned g_dwFindFlags;

// Hyperion: whether the caller's filter (g_pFindEnemiesOf, g_nFindPlayer, a region's) keeps
// the unit.
static inline bool FindKeeps(CUnit *pUnit)
{
  return (g_pFindEnemiesOf == NULL || g_pFindEnemiesOf->IsEnemyUnit(pUnit)) &&
         (g_nFindPlayer < 0 || pUnit->bPlayer == g_nFindPlayer) &&
         (g_pFindFoesOf == NULL || pUnit->IsEnemyUnit(g_pFindFoesOf)) &&
         (g_dwFindFlags == 0 || (pUnit->dwFlags & g_dwFindFlags) != 0) &&
         (s_nFindRegion < 0 || GetRegion_CUnit(pUnit) == static_cast<WORD>(s_nFindRegion));
}

// Hyperion: the grid's units less those the caller's filter passes over, in their order.
static int FinderKeptEnemies(finder_kept_t *p, int n)
{
  if (g_pFindEnemiesOf == NULL && g_nFindPlayer < 0 && s_nFindRegion < 0 && g_pFindFoesOf == NULL &&
      g_dwFindFlags == 0)
    return n;
  int nKept = 0;
  for (int i = 0; i < n; ++i)
    if (FindKeeps(&sgUnitsMem[p[i].nId - 1]))
      p[nKept++] = p[i];
  return nKept;
}

// Hyperion: the owners the caller's filter keeps, where it names owners, for the grid to pass
// over the others' squares and units unread; FindKeeps is still asked of each unit kept.
static const finder_owners_t *FindOwners(finder_owners_t &o)
{
  // an EUD game's triggers may write a unit's owner, which the grid would hold as it was
  // until the unit next moved: every owner's units are read there, and the filter asked
  if ((g_hxRuleOptions & HX_OPT_EUD) != 0)
    return NULL;
  if (g_nFindPlayer >= 0) {
    o.nOnly = g_nFindPlayer;
    o.qFold = FinderOwnersOf(g_nFindPlayer);
  } else if (g_pFindFoesOf != NULL) {
    // CUnit::IsEnemyUnit of it, an owner at a time
    BYTE bTheirs = g_pFindFoesOf->bPlayer;
    if (bTheirs == 11)
      bTheirs = g_pFindFoesOf->pSprite->bCreator;
    const int nSlots = PlayerSlots();
    o.nOnly = -1;
    o.qFold = 0;
    memset(o.abKeep, 0, sizeof o.abKeep);
    for (int p = 0; p < nSlots; ++p)
      if (sgbAlliances_g[p][bTheirs] == 0) {
        o.abKeep[p] = 1;
        o.qFold |= FinderOwnersOf(p);
      }
  } else {
    return NULL;
  }
  o.dwFlags = g_dwFindFlags;
  return &o;
}

// Hyperion: the grid's units in the order of their keys. The keys are indices into one
// ordering, so no two are equal and any sort gives the one order; past a few dozen, a radix
// sort of 8 bits a pass over the keys less the least, as many passes as their spread needs.
static void FinderKeptSort(finder_kept_t *p, int n)
{
  const int RADIX_FROM = 48;
  if (n < 2)
    return;
  int nLeast = p[0].nKey, nMost = p[0].nKey;
  for (int i = 1; i < n; ++i) {
    nLeast = p[i].nKey < nLeast ? p[i].nKey : nLeast;
    nMost = p[i].nKey > nMost ? p[i].nKey : nMost;
  }
  const unsigned nSpread = static_cast<unsigned>(nMost - nLeast);
  if (n < RADIX_FROM || nSpread >= (1u << 24)) {
    std::sort(p, p + n, [](const finder_kept_t &a, const finder_kept_t &b) { return a.nKey < b.nKey; });
    return;
  }
  static std::vector<finder_kept_t> s_tmp;
  if (s_tmp.size() < static_cast<size_t>(n))
    s_tmp.resize(n);
  finder_kept_t *pFrom = p, *pTo = s_tmp.data();
  for (int nShift = 0; nShift == 0 || (nSpread >> nShift) != 0; nShift += 8) {
    int aCount[257] = {};
    for (int i = 0; i < n; ++i)
      ++aCount[((static_cast<unsigned>(pFrom[i].nKey - nLeast) >> nShift) & 0xFF) + 1];
    for (int d = 1; d <= 256; ++d)
      aCount[d] += aCount[d - 1];
    for (int i = 0; i < n; ++i)
      pTo[aCount[(static_cast<unsigned>(pFrom[i].nKey - nLeast) >> nShift) & 0xFF]++] = pFrom[i];
    finder_kept_t *pSwap = pFrom;
    pFrom = pTo;
    pTo = pSwap;
  }
  if (pFrom != p)
    memcpy(p, pFrom, sizeof(finder_kept_t) * n);
}

CUnit **__fastcall get_units_in_rect(mrect_t *pRect)
{
  CUnit **ppList;
  CUnit **ppWrite;
  int nYBegin;
  int nYEnd;
  int nXIdx;
  int nRight;
  int nBottom;
  int nFlag;
  int nTop;

  if (CellsWalking()) {  // Hyperion: from the grid, in the walk's order (FinderCellRect)
    CUnit **ppCell = CellListOpen();
    return CellListDone(ppCell, FinderCellRect(pRect->left, pRect->top, pRect->right, pRect->bottom, ppCell),
                        "get_units_in_rect");
  }
  dword_5D6E4C[sgOpenLists] = g_find_idx_begin;
  nBottom = pRect->bottom;
  ++sgOpenLists;

  ppList = &g_find_arr_unit[g_find_idx_begin];
  ppWrite = ppList;

  nFlag = g_find_flag + 1;
  if (nFlag == 0)
    nFlag = 1;
  nTop = pRect->top;
  g_find_flag = nFlag;
  nRight = pRect->right;

  nYBegin = SearchFinder(g_pos_sort_y, nTop, 1);
  // Hyperion: where the walk from nYBegin to the first entry at nBottom or past it ends, the
  // ordering being in order (a band of the whole map's width is thousands of entries)
  nYEnd = SearchFinder(g_pos_sort_y, nBottom, 1);
  if (nYEnd < nYBegin)
    nYEnd = nYBegin;

  nXIdx = SearchFinder(g_pos_sort_x, pRect->left, 1);

  // Hyperion: a long walk is answered from the grid (FinderGridRect): the units
  // it keeps, in the order of the entry it meets each at first, stamped as it stamps them. The
  // units it walks past without keeping are not stamped; a stamp is read only by the walk that
  // made it.
  if (nYEnd > nYBegin && !g_bFinderSideCheck && SearchFinder(g_pos_sort_x, nRight, 1) - nXIdx > FIND_GRID_WALK) {
    static std::vector<finder_kept_t> s_kept;
    if (s_kept.size() < static_cast<size_t>(g_pools.units))
      s_kept.resize(g_pools.units);
    finder_owners_t owners;
    const finder_owners_t *pOwners = FindOwners(owners);
    const int n = FinderKeptEnemies(
        s_kept.data(), FinderGridRect(pRect->left, nTop, nRight, nBottom, s_kept.data(), pOwners));
    FinderKeptSort(s_kept.data(), n);
    // HYPERION_FIND_CHECK: the same from every owner's units, the filter asked of each
    static const bool s_bOwnersCheck = getenv("HYPERION_FIND_CHECK") != NULL;
    if (s_bOwnersCheck && pOwners != NULL) {
      static std::vector<finder_kept_t> s_all;
      static unsigned s_nChecked, s_nDiffer;
      if (s_all.size() < static_cast<size_t>(g_pools.units))
        s_all.resize(g_pools.units);
      const int nAll =
          FinderKeptEnemies(s_all.data(), FinderGridRect(pRect->left, nTop, nRight, nBottom, s_all.data()));
      FinderKeptSort(s_all.data(), nAll);
      bool bSame = nAll == n;
      for (int k = 0; bSame && k < n; ++k)
        bSame = s_all[k].nId == s_kept[k].nId;
      s_nDiffer += bSame ? 0 : 1;
      if ((!bSame && s_nDiffer <= 1000) || (++s_nChecked & 4095) == 0)
        if (FILE *f = fopen("hyperion_find_check.log", "a")) {
          if (!bSame)
            fprintf(f, "owners: a box search kept %d units, %d with every owner's read\n", n, nAll);
          else
            fprintf(f, "owners: %u box searches checked, %u differ\n", s_nChecked, s_nDiffer);
          fclose(f);
        }
    }
    for (int k = 0; k < n; ++k) {
      g_find_arr_flag[s_kept[k].nId] = g_find_flag;
      *ppWrite++ = &sgUnitsMem[s_kept[k].nId - 1];
    }
    *ppWrite = NULL;
    g_find_idx_begin = (int)(ppWrite + 1 - g_find_arr_unit);
    return ppList;
  }
  // HYPERION_FINDER_CHECK: the grid's answer, to compare with the walk's below
  static std::vector<finder_kept_t> s_check;
  int nCheck = -1;
  if (g_bFinderSideCheck && nYEnd > nYBegin) {
    if (s_check.size() < static_cast<size_t>(g_pools.units))
      s_check.resize(g_pools.units);
    finder_owners_t owners;
    nCheck = FinderKeptEnemies(
        s_check.data(), FinderGridRect(pRect->left, nTop, nRight, nBottom, s_check.data(), FindOwners(owners)));
    FinderKeptSort(s_check.data(), nCheck);
  }

  if (nYEnd > nYBegin) {
    while (nXIdx < CUnit__nSorted) {
      int nId;
      CUnit *pUnit;

      if (g_pos_sort_x[nXIdx].nCoord >= nRight)
        break;
      nId = (int)g_pos_sort_x[nXIdx].dwUnitId;
      if (g_find_arr_flag[nId] != g_find_flag) {
        g_find_arr_flag[nId] = g_find_flag;
        pUnit = &sgUnitsMem[nId - 1];
        // Hyperion: the unit's top and bottom from beside the entry, not through its
        // indices (finder_side_t). Its bottom's index is at nYBegin or past it when
        // its bottom is at nTop or below it, and its top's is before nYEnd when its top is
        // above the box's bottom, the orderings being in order.
        const finder_side_t &side = FinderSideX(nXIdx);
        const bool bIn = side.nHigh >= nTop && side.nLow < nBottom;
        if (g_bFinderSideCheck && bIn != (BOUND_BOTTOM(pUnit) >= nYBegin && BOUND_TOP(pUnit) < nYEnd))
          FinderSideDiffer("get_units_in_rect", nXIdx);
        if (bIn && FindKeeps(pUnit))
          *ppWrite++ = pUnit;
      }
      ++nXIdx;
    }
  }

  if (nCheck >= 0) {
    bool bSame = nCheck == ppWrite - ppList;
    for (int k = 0; bSame && k < nCheck; ++k)
      bSame = ppList[k] == &sgUnitsMem[s_check[k].nId - 1];
    if (!bSame)
      FinderSideDiffer("get_units_in_rect's grid", static_cast<int>(ppWrite - ppList));
  }
  *ppWrite = NULL;
  g_find_idx_begin = (int)(ppWrite + 1 - g_find_arr_unit);
  return ppList;
}

// oracle 0x422460 (96 B). The rectangle search with a per-unit predicate: the
// list is compacted in place and the terminator rewritten.
//
// The NULL filter leaves through an early return, not a wrapping if. That block
// shape puts the walked unit in EAX and copies it to ECX at the call, and it
// also pushes EDI inside the guard rather than in the prologue.
CUnit **__fastcall get_units_in_rect_filtered(rect16_t *pRect,
                                              PFN_UNIT_FILTER pFilter,
                                              int nContext)
{
  CUnit **ppList;
  CUnit **ppRead;
  CUnit **ppWrite;
  CUnit *pUnit;

  ppList = get_units_in_rect(pRect);
  if (pFilter == NULL)
    return ppList;

  ppRead = ppList;
  ppWrite = ppList;
  while ((pUnit = *ppRead) != NULL) {
    if (pFilter(pUnit, nContext))
      *ppWrite++ = *ppRead;
    ++ppRead;
  }

  *ppWrite = NULL;
  return ppList;
}

// oracle 0x4224C0 (662 B). Collect the units overlapping pRect by intersecting
// the two bound orderings: mark every unit in the X span, raise the mark on the
// ones also in the Y span, then walk X again and emit the doubly marked ones.
//
// A span wider than the widest unit cannot be pruned by the far edge, and the
// two flags record which of the two spans was narrow enough to test.
CUnit **__fastcall find_units_in_rect(mrect_t *pRect)
{
  CUnit **ppHead;
  CUnit **ppWrite;
  upos_t wX2;  // Hyperion: positions, 4 bytes on x64
  upos_t wY2;
  int bNarrowX;
  int bNarrowY;
  int nX0;
  int nX1;
  int nY0;
  int nY1;
  int i;

  if (CellsWalking()) {  // Hyperion: from the grid, in the walks' order (FinderCellFind)
    CUnit **ppCell = CellListOpen();
    return CellListDone(ppCell, FinderCellFind(pRect->left, pRect->top, pRect->right, pRect->bottom,
                                               static_cast<WORD>(sgdwMaxSizeX_g), static_cast<WORD>(sgdwMaxSizeY_g),
                                               ppCell), "find_units_in_rect");
  }
  dword_5D6E4C[sgOpenLists] = g_find_idx_begin;
  ++sgOpenLists;
  ppHead = &g_find_arr_unit[g_find_idx_begin];
  ppWrite = ppHead;

  wX2 = PosU(pRect->right);
  wY2 = PosU(pRect->bottom);
  bNarrowX = 0;
  bNarrowY = 0;

  if (pRect->right - pRect->left + 1 < (WORD)sgdwMaxSizeX_g) {
    bNarrowX = 1;
    wX2 = PosU(PosU(pRect->left) + sgdwMaxSizeX_g - 1);
  }
  if (pRect->bottom - pRect->top + 1 < (WORD)sgdwMaxSizeY_g) {
    bNarrowY = 1;
    wY2 = PosU(PosU(pRect->top) + sgdwMaxSizeY_g - 1);
  }

  nX0 = SearchFinder(g_pos_sort_x, pRect->left, 1);
  nX1 = SearchFinder(g_pos_sort_x, wX2, 1);
  nY0 = SearchFinder(g_pos_sort_y, pRect->top, 1);
  nY1 = SearchFinder(g_pos_sort_y, wY2, 1);

  // Hyperion: long walks answered from the finder's grid (FinderGridEntries):
  // the units with an x entry in the first walk's span and a y entry in the second's, each of
  // them kept when the far edge it is tested by allows, in the order of its first entry in the
  // span, as the third walk puts them out. The walks also leave every unit of the x span marked
  // 0, which the grid does not. The marks are read by these walks, which read only the ones
  // their first walk has just set, and by get_units_in_rect, against a count past every mark
  // left here once g_find_flag is 3 or more (it is from its third call, until it wraps past
  // 2^31 calls), so from then on the marks left make no difference. HYPERION_FINDER_CHECK=1
  // makes both and compares them.
  static std::vector<finder_kept_t> s_entries;
  int nGrid = -1;
  if (nX1 - nX0 > 0 && nY1 - nY0 > 0 && g_find_flag >= 3 && (nX1 - nX0) + (nY1 - nY0) > 2 * FIND_GRID_WALK) {
    if (s_entries.size() < static_cast<size_t>(g_pools.units))
      s_entries.resize(g_pools.units);
    const int nFound = FinderGridEntries(nX0, nX1, nY0, nY1, s_entries.data());
    nGrid = 0;
    for (int k = 0; k < nFound; ++k) {
      CUnit *pUnit = CUnit::Head() + (s_entries[k].nId - 1);
      if (bNarrowX != 0 && PosS(pUnit->pSprite->wPosX) - gUnitBoundBox[pUnit->wType].left > pRect->right)
        continue;
      if (bNarrowY != 0 && pUnit->pSprite->wPosY - gUnitBoundBox[pUnit->wType].top > pRect->bottom)
        continue;
      s_entries[nGrid++] = s_entries[k];
    }
    std::sort(s_entries.begin(), s_entries.begin() + nGrid,
              [](const finder_kept_t &a, const finder_kept_t &b) { return a.nKey < b.nKey; });
    if (!g_bFinderSideCheck) {
      for (int k = 0; k < nGrid; ++k)
        *ppWrite++ = CUnit::Head() + (s_entries[k].nId - 1);
      *ppWrite = NULL;
      g_find_idx_begin = (int)(ppWrite + 1 - g_find_arr_unit);
      return ppHead;
    }
  }

  if (nX1 - nX0 > 0 && nY1 - nY0 > 0) {
    for (i = nX0; i < nX1; i++) {
      DWORD dwId = g_pos_sort_x[i].dwUnitId;
      CUnit *pUnit;

      if (bNarrowX != 0) {
        pUnit = unit_from_bound_id(dwId);
        if (PosS(pUnit->pSprite->wPosX) - gUnitBoundBox[pUnit->wType].left > pRect->right) {
          g_find_arr_flag[dwId] = 0;
          continue;
        }
      }
      g_find_arr_flag[dwId] = 1;
    }

    for (i = nY0; i < nY1; i++) {
      DWORD dwId = g_pos_sort_y[i].dwUnitId;
      CUnit *pUnit;

      if (bNarrowY != 0) {
        pUnit = unit_from_bound_id(dwId);
        if (pUnit->pSprite->wPosY - gUnitBoundBox[pUnit->wType].top > pRect->bottom) {
          continue;
        }
      }
      if (g_find_arr_flag[dwId] == 1) {
        g_find_arr_flag[dwId] = 3;
      }
    }

    for (i = nX0; i < nX1; i++) {
      DWORD dwId = g_pos_sort_x[i].dwUnitId;

      if (g_find_arr_flag[dwId] == 3) {
        *ppWrite = unit_from_bound_id(dwId);
        ++ppWrite;
      }
      g_find_arr_flag[dwId] = 0;
    }
  }
  if (nGrid >= 0) {
    bool bSame = nGrid == ppWrite - ppHead;
    for (int k = 0; bSame && k < nGrid; ++k)
      bSame = ppHead[k] == CUnit::Head() + (s_entries[k].nId - 1);
    if (!bSame)
      FinderSideDiffer("find_units_in_rect's grid", static_cast<int>(ppWrite - ppHead));
  }

  *ppWrite = NULL;
  g_find_idx_begin = (int)(ppWrite + 1 - g_find_arr_unit);
  return ppHead;
}

// oracle 0x422760 (229 B). The gap between this unit's collision box and one
// map point, zero when the point falls inside the box.
//
// The two edges are stepped past the box here rather than inside unit_bounds:
// in the helper each `inc` lands in both arms, at the join each lands once.
DWORD CUnit::GetDistanceTo_xy(int nX, int nY)
{
  mrect_t box;  // Hyperion: a box of map positions
  int nDx;
  int nDy;

  if (gulUnitTypeFlags[wType] & UNIT_FLAG_SUBUNIT)
    unit_bounds(subunit, &box);
  else
    unit_bounds(this, &box);

  ++box.right;
  ++box.bottom;

  nDx = box.left - PosS(nX);
  if (nDx < 0) {
    nDx = PosS(nX) - box.right;
    if (nDx < 0)
      nDx = 0;
  }

  nDy = box.top - PosS(nY);
  if (nDy < 0) {
    nDy = PosS(nY) - box.bottom;
    if (nDy < 0)
      nDy = 0;
  }

  return veclen(0, nDx, 0, nDy);
}

// oracle 0x422850 (329 B). The gap between this unit's collision box and
// another unit's, zero when the two boxes touch. The target's box is built
// first but stepped second.
DWORD CUnit::GetDistanceTo_CUnit(CUnit *pTarget)
{
  mrect_t tbox;
  mrect_t box;  // Hyperion: a box of map positions
  int nDx;
  int nDy;

  unit_bounds(pTarget, &tbox);

  if (gulUnitTypeFlags[wType] & UNIT_FLAG_SUBUNIT)
    unit_bounds(subunit, &box);
  else
    unit_bounds(this, &box);

  ++box.right;
  ++box.bottom;
  ++tbox.right;
  ++tbox.bottom;

  nDx = box.left - tbox.right;
  if (nDx < 0) {
    nDx = tbox.left - box.right;
    if (nDx < 0)
      nDx = 0;
  }

  nDy = box.top - tbox.bottom;
  if (nDy < 0) {
    nDy = tbox.top - box.bottom;
    if (nDy < 0)
      nDy = 0;
  }

  return veclen(0, nDx, 0, nDy);
}

// oracle 0x4229A0 (317 B). The same box-to-box gap as GetDistanceTo_CUnit,
// answered against a bound. The compare is unsigned.
BOOL CUnit::IsWithinTargetRange(int nRange, CUnit *pTarget)
{
  mrect_t box;  // Hyperion: a box of map positions
  mrect_t tbox;
  int nDx;
  int nDy;

  if (gulUnitTypeFlags[wType] & UNIT_FLAG_SUBUNIT)
    unit_bounds(subunit, &box);
  else
    unit_bounds(this, &box);

  ++box.right;
  ++box.bottom;

  unit_bounds(pTarget, &tbox);

  ++tbox.right;
  ++tbox.bottom;

  nDx = box.left - tbox.right;
  if (nDx < 0) {
    nDx = tbox.left - box.right;
    if (nDx < 0)
      nDx = 0;
  }

  nDy = box.top - tbox.bottom;
  if (nDy < 0) {
    nDy = tbox.top - box.bottom;
    if (nDy < 0)
      nDy = 0;
  }

  return (DWORD)nRange >= (DWORD)veclen(0, nDx, 0, nDy);
}
