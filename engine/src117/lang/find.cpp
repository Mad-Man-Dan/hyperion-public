// find.cpp -- the generic unit-proximity searches: the rectangle walks, the
// nearest-unit scan over the two position-sorted bounds arrays, and the callback
// walk.
//
// Bodies are in the classic game's own order.

#include "oc_data.h"  // Hyperion: OC_VA
#include "../h/find.h"
#include "../h/rect16.h"
#include "../h/CSprite.h"
#include "../h/CUnit.h"
#include "../h/CUnitBounds.h"
#include "../h/CUnitFind.h"
#include "../h/CUnitSearches.h"
#include "../h/CUnitTerran.h"
#include "../h/CBullet.h"
#include "../h/TrigEnum.h"
#include "../h/CTarget.h"
#include "../h/order.h"
#include "../gen/globals117.h"
#include "../h/finderidx.h"  // Hyperion: FinderIdx, the finder's indices
#include "../h/findclass.h"  // Hyperion: the classes a search may name
#include "../h/hxrules.h"    // Hyperion: HX_OPT_EUD
#include <algorithm>
#include <atomic>
#include <mutex>
#ifdef _MSC_VER
#include <intrin.h>
#endif
#include <limits.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <vector>

// The globals this TU reaches, each spelled once for the standalone build and
// once for the payload. CUnit__nSorted is `int` here and not the `DWORD`
// CUnitBounds.cpp uses: sub_442D90 compares it against a signed index with
// `jge`, and it is the only body that reads the sign.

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
extern int CUnit__nSorted;
#endif
#ifdef OC_DLL_MODE
#define CUnit__nSorted (*reinterpret_cast<int *>(OC_VA(0x5C99B0u)))
#endif

CUnit *__fastcall sub_442CC0(spos_t x, spos_t y, WORD nRadius, find_filter_t pfnFilter,
                             void *pContext);
CUnit *__fastcall sub_442D90(CUnit *pExclude, spos_t nPosX, spos_t nPosY,
                             int xLo, int yLo, int xHi, int yHi,
                             const mrect_t *pArea, find_filter_t pfnFilter,
                             void *pContext);

// A sort-array entry holds a one-based unit id, so the unit is Head() + id - 1.
// Carrying the id in the pointer keeps the null arm at zero with no store.
static __forceinline CUnit *unit_from_sort_id(DWORD dwUnitId)
{
  CUnit *pUnit = reinterpret_cast<CUnit *>((DWORD_PTR)dwUnitId);

  if (pUnit != NULL)
    pUnit = CUnit::Head() + (dwUnitId - 1);
  return pUnit;
}

// find_first_unit_near.
//
// Search a square of side 2*nRadius centred on (x, y). This one fills the
// rectangle left, top, right, bottom, where the other builders in this file fill
// it left, right, top, bottom.
extern "C" CUnit *__fastcall find_first_unit_near(int x, int y, int nRadius,
                                        pfn_bounce_filter_t pfnFilter,
                                        intptr_t nUnused)
{
  mrect_t rc;  // Hyperion: a box of map positions

  rc.left = PosS(x - nRadius);
  rc.top = PosS(y - nRadius);
  rc.right = PosS(x + nRadius);
  rc.bottom = PosS(y + nRadius);

  return sub_442B60(&rc, reinterpret_cast<CUnitTerranFindCb>(pfnFilter),
                    reinterpret_cast<CUnit *>(nUnused));
}

// sub_442B60.
//
// Return the first unit overlapping pArea that the callback accepts, or the head
// of the list when there is no callback. The `||` guard, rather than an if/else
// over the same load, is what gives the list load its two copies.
CUnit *__fastcall sub_442B60(const mrect_t *pArea, CUnitTerranFindCb pfnCallback,
                             CUnit *pContext)
{
  CUnit **ppList = get_units_in_rect(const_cast<mrect_t *>(pArea));
  CUnit **pp = ppList;
  CUnit *pUnit;

  if (pfnCallback != NULL || (pUnit = *pp) == NULL) {
    pUnit = *pp;
    while (pUnit != NULL) {
      if (pfnCallback(pUnit, pContext))
        break;
      ++pp;
      pUnit = *pp;
    }
  }

  finish_unit_iteration(ppList);
  return pUnit;
}

// CUnit::sub_442BC0.
//
// The nearest-unit search over a square of side 2*nRange centred on this
// unit's sprite.
CUnit *CUnit::sub_442BC0(int nRange, BOOL(__fastcall *pFilter)(CUnit *, CUnit *),
                         CUnit *pUnit, int nClass, int nAlso, int nOwner)
{
  mrect_t  rc;
  // __restrict lets the wPosY load hoist above the rc stores: sub_442D90 only
  // copies *pArea.
  CSprite *__restrict pSprite = this->pSprite;

  rc.left = PosS(pSprite->wPosX - nRange);
  rc.right = PosS(pSprite->wPosX + nRange);
  rc.top = PosS(pSprite->wPosY - nRange);
  rc.bottom = PosS(pSprite->wPosY + nRange);

  return this->FindNearestInRect(&rc, pFilter, pUnit, nClass, nAlso, nOwner);
}

// CUnit::FindNearestInRect.
//
// Seed the outward scan from this unit's own bounds indices, or from a fresh
// binary search when sprite flag 0x20 is set. sx and sy are 16-bit locals so the
// WORD load and its sign extension stay separate.
CUnit *CUnit::FindNearestInRect(const mrect_t *pSearchData, BOOL(__fastcall *pFilter)(CUnit *, CUnit *),
                         CUnit *pUnit, int nClass, int nAlso, int nOwner)
{
  int xLo, yLo, xHi, yHi, nPosX, nPosY;
  spos_t sx, sy;

  if ((this->pSprite->flags.b & 0x20) == 0) {
    xLo = FinderIdx(this, 1) - 1;
    xHi = FinderIdx(this, 0) + 1;
    yLo = FinderIdx(this, 3) - 1;
    yHi = FinderIdx(this, 2) + 1;
  } else {
    sx = this->pSprite->wPosX;
    xHi = SearchFinder(g_pos_sort_x, sx, 1);
    sy = this->pSprite->wPosY;
    yHi = SearchFinder(g_pos_sort_y, sy, 1);
    xLo = xHi - 1;
    yLo = yHi - 1;
  }

  nPosY = PosU(this->pSprite->wPosY);
  nPosX = this->pSprite->wPosX;
  if (nClass != 0 || nAlso != 0)  // Hyperion: the filter takes few units, which the caller names (findclass.h)
    return FindNearestOfClass(this, nPosX, nPosY, xLo, yLo, xHi, yHi, pSearchData,
                              reinterpret_cast<find_filter_t>(pFilter), pUnit, nClass, nAlso, nOwner);
  return sub_442D90(this, nPosX, nPosY, xLo, yLo, xHi, yHi,
                    pSearchData, reinterpret_cast<find_filter_t>(pFilter), pUnit);
}

// oracle 0x442CC0. The free-function nearest-unit search: a square of side
// 2*nRadius around (x, y), with no unit excluded. The radius must be declared
// 16-bit: any 32-bit type, even narrowed in the body, flips both `lea` SIBs.
CUnit *__fastcall sub_442CC0(spos_t x, spos_t y, WORD nRadius, find_filter_t pfnFilter,
                             void *pContext)
{
  mrect_t rc;  // Hyperion: a box of map positions
  int nIdxX, nIdxY;

  rc.left = PosS(x - nRadius);
  rc.right = PosS(x + nRadius);
  rc.top = PosS(y - nRadius);
  rc.bottom = PosS(y + nRadius);

  nIdxX = SearchFinder(g_pos_sort_x, x, 1);
  nIdxY = SearchFinder(g_pos_sort_y, y, 1);

  return sub_442D90(NULL, x, y, nIdxX - 1, nIdxY - 1, nIdxX, nIdxY, &rc,
                    pfnFilter, pContext);
}

// sub_442D40.
//
// sub_442CC0 with the search rectangle supplied by the caller instead of built
// from a radius.
CUnit *__fastcall sub_442D40(int x, int y, const mrect_t *pSearchData,
                             BOOL(__fastcall *pFilter)(CUnit *, int), intptr_t nPlayer)
{
  int nIdxX = SearchFinder(g_pos_sort_x, PosS(x), 1);
  int nIdxY = SearchFinder(g_pos_sort_y, PosS(y), 1);

  return sub_442D90(NULL, x, y, nIdxX - 1, nIdxY - 1, nIdxX, nIdxY,
                    pSearchData,
                    reinterpret_cast<find_filter_t>(pFilter),
                    reinterpret_cast<void *>(nPlayer));
}

// sub_442D90.
// Expand outward through the two position-sorted bounds arrays, keeping the
// accepted candidate closest to the point. The last scan's two identical veclen
// arms are deliberate: they make bFound outrank rc.top for EBX, and the compiler
// merges the calls again.
CUnit *__fastcall sub_442D90(CUnit *pExclude, spos_t nPosX, spos_t nPosY,
                             int xLo, int yLo, int xHi, int yHi,
                             const mrect_t *pArea, find_filter_t pfnFilter,
                             void *pContext)
{
  mrect_t  rc = *pArea;
  CUnit *pBest = NULL;
  int nBest, nSpan, nDy, nDist, t, bMore, bFound;
  spos_t sx, sy;
  CUnit *p;

  nSpan = PosS(nPosX) - rc.left;
  t = rc.right - PosS(nPosX);
  if (t > nSpan)
    nSpan = t;
  nDy = PosS(nPosY) - rc.top;
  t = rc.bottom - PosS(nPosY);
  if (t > nDy)
    nDy = t;
  nBest = veclen(0, nSpan, 0, nDy);

  do {
    bMore = 0;
    bFound = 0;

    if (xLo >= 0) {
      p = unit_from_sort_id(g_pos_sort_x[xLo].dwUnitId);
      if (PosS(p->pSprite->wPosX) < rc.left) {
        xLo = -1;
      } else if (p->pSprite->wPosY >= rc.top && p->pSprite->wPosY < rc.bottom
                 && p != pExclude && pfnFilter(p, pContext)) {
        sy = p->pSprite->wPosY;
        sx = p->pSprite->wPosX;
        nDist = veclen(sx, PosS(nPosX), sy, PosS(nPosY));
        if (nDist < nBest) {
          nBest = nDist;
          pBest = p;
          bFound = 1;
        }
      }
      --xLo;
      bMore = 1;
    }

    if (xHi < CUnit__nSorted) {
      p = unit_from_sort_id(g_pos_sort_x[xHi].dwUnitId);
      if (PosS(p->pSprite->wPosX) >= rc.right) {
        xHi = CUnit__nSorted;
      } else if (p->pSprite->wPosY >= rc.top && p->pSprite->wPosY < rc.bottom
                 && p != pExclude && pfnFilter(p, pContext)) {
        sy = p->pSprite->wPosY;
        sx = p->pSprite->wPosX;
        nDist = veclen(sx, PosS(nPosX), sy, PosS(nPosY));
        if (nDist < nBest) {
          nBest = nDist;
          pBest = p;
          bFound = 1;
        }
      }
      bMore = 1;
      ++xHi;
    }

    if (yLo >= 0) {
      p = unit_from_sort_id(g_pos_sort_y[yLo].dwUnitId);
      if (p->pSprite->wPosY < rc.top) {
        yLo = -1;
      } else if (PosS(p->pSprite->wPosX) >= rc.left
                 && PosS(p->pSprite->wPosX) < rc.right
                 && p != pExclude && pfnFilter(p, pContext)) {
        sy = p->pSprite->wPosY;
        sx = p->pSprite->wPosX;
        nDist = veclen(sx, PosS(nPosX), sy, PosS(nPosY));
        if (nDist < nBest) {
          nBest = nDist;
          pBest = p;
          bFound = 1;
        }
      }
      --yLo;
      bMore = 1;
    }

    if (yHi < CUnit__nSorted) {
      p = unit_from_sort_id(g_pos_sort_y[yHi].dwUnitId);
      if (p->pSprite->wPosY >= rc.bottom) {
        yHi = CUnit__nSorted;
      } else if (PosS(p->pSprite->wPosX) >= rc.left
                 && PosS(p->pSprite->wPosX) < rc.right
                 && p != pExclude && pfnFilter(p, pContext)) {
        sy = p->pSprite->wPosY;
        sx = p->pSprite->wPosX;
        if (bFound)
          nDist = veclen(sx, PosS(nPosX), sy, PosS(nPosY));
        else
          nDist = veclen(sx, PosS(nPosX), sy, PosS(nPosY));
        if (nDist < nBest) {
          nBest = nDist;
          pBest = p;
          bFound = 1;
        }
      }
      bMore = 1;
      ++yHi;
    }

    if (bFound) {
      if (rc.left < PosS(nPosX) - nBest)
        rc.left = PosS(nPosX - nBest);
      if (rc.right > PosS(nPosX) + nBest)
        rc.right = PosS(nPosX + nBest);
      if (rc.top < PosS(nPosY) - nBest)
        rc.top = PosS(nPosY - nBest);
      if (rc.bottom > PosS(nPosY) + nBest)
        rc.bottom = PosS(nPosY + nBest);
    }
  } while (bMore);

  return pBest;
}

#ifndef OC_DLL_MODE
// Hyperion: the classes' table (findclass.h) and the walk that reads it.
extern DWORD sgdwMaxSizeX_g;
extern DWORD sgdwMaxSizeY_g;

unsigned char g_findClass[POOL_UNITS_STORE];
int g_findClassAt[POOL_UNITS_STORE];

namespace {
std::atomic<bool> s_bFindClassDirty(true);
std::mutex s_findClassLock;

// The cells: 256 pixels a side by a box's top left corner, 128 a side as the finder's grid
// spans, an edge cell taking what lies past it. A cell is whole squares of the grid's either
// layer. A cell's list is held while it is written: the cells' walk files units from several
// threads, and two of them may reach one cell.
enum { CLASS_CELL_SHIFT = 8, CLASS_CELL_SIDE = 128 };
struct class_cell_t {
  std::atomic<bool> bHeld{false};
  std::vector<int> slots;
};
class_cell_t s_classCell[CLASS_CELL_SIDE * CLASS_CELL_SIDE];
int s_classPos[POOL_UNITS_STORE];  // a kept slot's place in its cell's list

inline int ClassCellOf(int nCoord)
{
  nCoord >>= CLASS_CELL_SHIFT;
  return nCoord < 0 ? 0 : nCoord >= CLASS_CELL_SIDE ? CLASS_CELL_SIDE - 1 : nCoord;
}

struct ClassCellHold {
  class_cell_t &cell;
  explicit ClassCellHold(class_cell_t &c) : cell(c)
  {
    while (cell.bHeld.exchange(true, std::memory_order_acquire)) {
    }
  }
  ~ClassCellHold() { cell.bHeld.store(false, std::memory_order_release); }
};

void ClassCellOut(int nSlot)
{
  const int nCell = g_findClassAt[nSlot];
  if (nCell == 0)
    return;
  {
    ClassCellHold hold(s_classCell[nCell - 1]);
    std::vector<int> &slots = hold.cell.slots;
    const int nPos = s_classPos[nSlot];
    const int nLast = slots.back();
    slots[nPos] = nLast;
    s_classPos[nLast] = nPos;
    slots.pop_back();
  }
  g_findClassAt[nSlot] = 0;
}

void ClassCellIn(int nSlot, int nLeft, int nTop)
{
  const int nCell = ClassCellOf(nTop) * CLASS_CELL_SIDE + ClassCellOf(nLeft) + 1;
  if (g_findClassAt[nSlot] == nCell)
    return;
  ClassCellOut(nSlot);
  {
    ClassCellHold hold(s_classCell[nCell - 1]);
    s_classPos[nSlot] = static_cast<int>(hold.cell.slots.size());
    hold.cell.slots.push_back(nSlot);
  }
  g_findClassAt[nSlot] = nCell;
}

unsigned char FindClassOf(const CUnit *pUnit)
{
  const int nType = pUnit->wType;
  return ((gulUnitTypeFlags[nType] & 0x200000) ? FIND_CLASS_CASTER : 0) |
         (nType == 0x47 ? FIND_CLASS_ARBITER : 0) |
         (nType == 0x7C || nType == 0x7D || nType == 0x90 || nType == 0xA2 ? FIND_CLASS_AIR_DEFENCE : 0);
}

// the lowest and the highest set bit of a word that is not 0
#if defined(_MSC_VER) && defined(_M_X64)
inline int BitLow(unsigned long long q) { unsigned long n; _BitScanForward64(&n, q); return static_cast<int>(n); }
inline int BitHigh(unsigned long long q) { unsigned long n; _BitScanReverse64(&n, q); return static_cast<int>(n); }
#elif defined(_MSC_VER)
inline int BitLow(unsigned long long q)
{
  unsigned long n;
  if (_BitScanForward(&n, static_cast<unsigned long>(q)))
    return static_cast<int>(n);
  _BitScanForward(&n, static_cast<unsigned long>(q >> 32));
  return static_cast<int>(n) + 32;
}
inline int BitHigh(unsigned long long q)
{
  unsigned long n;
  if (_BitScanReverse(&n, static_cast<unsigned long>(q >> 32)))
    return static_cast<int>(n) + 32;
  _BitScanReverse(&n, static_cast<unsigned long>(q));
  return static_cast<int>(n);
}
#else
inline int BitLow(unsigned long long q) { return __builtin_ctzll(q); }
inline int BitHigh(unsigned long long q) { return 63 - __builtin_clzll(q); }
#endif

// sub_442D90 for a filter that takes units of a class alone, without its walk over the entries
// of the other units. The walk's four scans step through the orderings together, an entry each
// a turn, so the turn a scan meets an entry at is the entry's index less the scan's first.
// The entries of the class's units near the rectangle are marked in a bitmap of each ordering,
// from the class's cells and the units' indices; the scans go from marked entry to marked entry,
// the earliest turn first, and test each unit as the walk tests it. A scan ends at the first
// unit whose own position is past its edge of the rectangle: before a marked entry is tested,
// the entries the scan passed on its way that lie near enough the edge are looked at for such
// a unit, the box's extent beside each entry (finder_side_t) saying which can be one. The
// answer is the walk's own. With nAlso the filter also takes units of any kind, of nOwner
// alone when that is 0 or more: those whose box is within that many pixels of the searcher's,
// or with FIND_ALSO_RECT any in the rectangle. Those are asked the filter ahead and the ones
// it takes are marked with the class's.
CUnit *NearestOfClass(CUnit *pExclude, spos_t nPosX, spos_t nPosY, int xLo, int yLo, int xHi, int yHi,
                      const mrect_t *pArea, find_filter_t pfnFilter, void *pContext,
                      const unsigned char *pClass, int nClass, int nAlso, int nOwner)
{
  mrect_t rc = *pArea;
  CUnit *pBest = NULL;
  const int nCount = static_cast<int>(CUnit__nSorted);
  const int nMost = FinderWidest() + 1;  // no box is wider or taller

  int nSpan = PosS(nPosX) - rc.left;
  if (rc.right - PosS(nPosX) > nSpan)
    nSpan = rc.right - PosS(nPosX);
  int nDy = PosS(nPosY) - rc.top;
  if (rc.bottom - PosS(nPosY) > nDy)
    nDy = rc.bottom - PosS(nPosY);
  int nBest = veclen(0, nSpan, 0, nDy);

  // a unit the scan reads whole: taken when the filter takes it and it is nearer
  auto Take = [&](CUnit *p, bool *pbFound) {
    if (p == pExclude || !pfnFilter(p, pContext))
      return;
    const spos_t sy = p->pSprite->wPosY;
    const spos_t sx = p->pSprite->wPosX;
    const int nDist = veclen(sx, PosS(nPosX), sy, PosS(nPosY));
    if (nDist < nBest) {
      nBest = nDist;
      pBest = p;
      *pbFound = true;
    }
  };
  // the first index from i0 to before i1 whose coordinate is nCoord or more
  auto Lower = [](const pos_sort_ent_t *pArr, int i0, int i1, int nCoord) {
    return static_cast<int>(std::lower_bound(pArr + i0, pArr + i1, nCoord,
                                             [](const pos_sort_ent_t &e, int n) { return e.nCoord < n; }) - pArr);
  };

  // the scans: 0 down the x ordering, 1 up it, 2 down the y ordering, 3 up it
  const int anFirst[4] = {xLo, xHi, yLo, yHi};

  // The entries a scan can take a unit at lie within the widest box of the rectangle, or of
  // the point the scans start about: each ordering's indices from anFrom to before anTo.
  const int nReach = 2 * nMost + 2;
  // the coordinates that near: left, top, and before right, bottom
  const int nLeft = rc.left, nTop = rc.top, nRight = rc.right, nBottom = rc.bottom;
  const int anNear[4] = {(PosS(nPosX) < nLeft ? PosS(nPosX) : nLeft) - nReach,
                         (PosS(nPosY) < nTop ? PosS(nPosY) : nTop) - nReach,
                         (PosS(nPosX) > nRight ? PosS(nPosX) : nRight) + nReach,
                         (PosS(nPosY) > nBottom ? PosS(nPosY) : nBottom) + nReach};
  // The units the filter may take: the class's whose corners lie that near, from the cells they
  // are kept in, and with nAlso the units of any kind that the filter takes as they stand:
  // those within nAlso of the searcher's box, or of its turret's (16 more for the distance's
  // rounding), or those as near the rectangle as the class's. The filter is asked of those
  // ahead, so it must change nothing. With none the walk finds none.
  thread_local std::vector<int> t_units;
  t_units.clear();
  if (nClass != 0)
    for (int cy = ClassCellOf(anNear[1]); cy <= ClassCellOf(anNear[3] - 1); ++cy)
      for (int cx = ClassCellOf(anNear[0]); cx <= ClassCellOf(anNear[2] - 1); ++cx)
        for (const int n : s_classCell[cy * CLASS_CELL_SIDE + cx].slots)
          if (pClass[n] & nClass)
            t_units.push_back(n);
  if (nAlso != 0) {
    int anBox[4] = {anNear[0], anNear[1], anNear[2], anNear[3]};
    int nBy = 0;
    if (nAlso > 0) {
      // the box the filter measures from: the searcher's, or its turret's (CUnit::IsWithinTargetRange)
      nBy = nAlso + 16;
      anBox[0] = anBox[2] = PosS(nPosX);
      anBox[1] = anBox[3] = PosS(nPosY);
    }
    if (nAlso > 0 && pExclude != NULL) {
      const CUnit *pOf = pExclude;
      if ((gulUnitTypeFlags[pExclude->wType] & 0x10) && pExclude->subunit != NULL)
        pOf = pExclude->subunit;
      const rect16_t &dim = gUnitBoundBox[pOf->wType];
      const upos_t wY = pOf->pSprite->wPosY, wX = pOf->pSprite->wPosX;
      anBox[0] = wX - dim.left;
      anBox[1] = wY - dim.top;
      anBox[2] = wX + dim.right;
      anBox[3] = wY + dim.bottom;
    }
    struct also_t {
      CUnit *pExclude;
      find_filter_t pfnFilter;
      void *pContext;
      std::vector<int> *pUnits;
    } also = {pExclude, pfnFilter, pContext, &t_units};
    finder_owners_t owners;  // one owner's units alone: the squares and units of the others passed over
    if (nOwner >= 0) {
      owners.qFold = FinderOwnersOf(nOwner);
      owners.nOnly = nOwner;
      owners.dwFlags = 0;
    }
    FinderGridRectEach(anBox[0] - nBy, anBox[1] - nBy, anBox[2] + nBy + 1, anBox[3] + nBy + 1,
                       [](CUnit *p, void *pv) {
                         const also_t &a = *static_cast<also_t *>(pv);
                         if (p != a.pExclude && a.pfnFilter(p, a.pContext))
                           a.pUnits->push_back(static_cast<int>(p - sgUnitsMem));
                       },
                       &also, nOwner >= 0 ? &owners : NULL);
  }
  if (t_units.empty())
    return NULL;

  const int anFrom[2] = {Lower(g_pos_sort_x, 0, nCount, anNear[0]), Lower(g_pos_sort_y, 0, nCount, anNear[1])};
  const int anTo[2] = {Lower(g_pos_sort_x, 0, nCount, anNear[2]), Lower(g_pos_sort_y, 0, nCount, anNear[3])};
  // A box meets the rectangle along an axis when its near edge's index is before the first of
  // these and its far edge's is the second or more: a scan of the other ordering takes no
  // unit whose box does not.
  const int nLeftTo = Lower(g_pos_sort_x, 0, nCount, rc.right), nRightFrom = Lower(g_pos_sort_x, 0, nCount, rc.left);
  const int nTopTo = Lower(g_pos_sort_y, 0, nCount, rc.bottom), nBottomFrom = Lower(g_pos_sort_y, 0, nCount, rc.top);

  // each ordering's marked entries, a bit an index from anFrom
  thread_local std::vector<unsigned long long> t_bits[2];
  for (int a = 0; a < 2; ++a)
    t_bits[a].assign(static_cast<size_t>((anTo[a] - anFrom[a]) >> 6) + 1, 0);
  auto Mark = [&](int a, int i) {
    if (i >= anFrom[a] && i < anTo[a])
      t_bits[a][static_cast<size_t>(i - anFrom[a]) >> 6] |= 1ull << ((i - anFrom[a]) & 63);
  };
  // each such unit's entries marked where a scan can take it
  for (const int n : t_units) {
    const int nLeft = g_finderIdx[0][n];
    if (nLeft < anFrom[0] || nLeft >= anTo[0])
      continue;
    const int nTop = g_finderIdx[2][n];
    if (nTop < anFrom[1] || nTop >= anTo[1])
      continue;
    const int nRight = g_finderIdx[1][n], nBottom = g_finderIdx[3][n];
    if (nTop < nTopTo && nBottom >= nBottomFrom) {
      Mark(0, nLeft);
      Mark(0, nRight);
    }
    if (nLeft < nLeftTo && nRight >= nRightFrom) {
      Mark(1, nTop);
      Mark(1, nBottom);
    }
  }
  // the first turn from nFrom at which scan s meets a marked entry, or INT_MAX
  auto Turn = [&](int s, int nFrom) {
    const int a = s >> 1;
    const std::vector<unsigned long long> &bits = t_bits[a];
    if (s & 1) {
      int i = anFirst[s] + nFrom;
      if (i < anFrom[a])
        i = anFrom[a];
      if (i >= anTo[a])
        return INT_MAX;
      size_t w = static_cast<size_t>(i - anFrom[a]) >> 6;
      unsigned long long q = bits[w] & (~0ull << ((i - anFrom[a]) & 63));
      while (q == 0) {
        if (++w >= bits.size())
          return INT_MAX;
        q = bits[w];
      }
      return anFrom[a] + static_cast<int>(w << 6) + BitLow(q) - anFirst[s];
    }
    int i = anFirst[s] - nFrom;
    if (i >= anTo[a])
      i = anTo[a] - 1;
    if (i < anFrom[a])
      return INT_MAX;
    size_t w = static_cast<size_t>(i - anFrom[a]) >> 6;
    const int nBit = (i - anFrom[a]) & 63;
    unsigned long long q = bits[w] & (nBit == 63 ? ~0ull : (1ull << (nBit + 1)) - 1);
    while (q == 0) {
      if (w-- == 0)
        return INT_MAX;
      q = bits[w];
    }
    return anFirst[s] - (anFrom[a] + static_cast<int>(w << 6) + BitHigh(q));
  };

  // whether the unit ends scan s: its own position past the scan's edge of the rectangle
  auto Past = [&](int s, CUnit *p) {
    switch (s) {
    case 0:
      return PosS(p->pSprite->wPosX) < rc.left;
    case 1:
      return PosS(p->pSprite->wPosX) >= rc.right;
    case 2:
      return p->pSprite->wPosY < rc.top;
    default:
      return p->pSprite->wPosY >= rc.bottom;
    }
  };
  // The turn, from nFrom to before nLimit, at which scan s meets the first unit that ends it,
  // or nLimit. A unit's position lies within its box, so an entry ends a scan up only where
  // the box's far edge is at the rectangle's edge or past it, and a scan down only where its
  // near edge is before it; the entries too far to be one are stepped over by their order.
  auto End = [&](int s, int nFrom, int nLimit) {
    if (nFrom >= nLimit)
      return nLimit;
    const pos_sort_ent_t *pArr = s < 2 ? g_pos_sort_x : g_pos_sort_y;
    const int nEdge = s == 0 ? rc.left : s == 1 ? rc.right : s == 2 ? rc.top : rc.bottom;
    if (s & 1) {
      int i = anFirst[s] + nFrom;
      const int iEnd = anFirst[s] + nLimit;
      if (pArr[i].nCoord + nMost < nEdge)
        i = Lower(pArr, i, iEnd, nEdge - nMost);
      for (; i < iEnd; ++i) {
        const finder_side_t &side = s < 2 ? FinderSideX(i) : FinderSideY(i);
        if ((side.bHigh ? pArr[i].nCoord : pArr[i].nCoord + side.nWide) >= nEdge &&
            Past(s, unit_from_sort_id(pArr[i].dwUnitId)))
          return i - anFirst[s];
      }
    } else {
      int i = anFirst[s] - nFrom;
      const int iEnd = anFirst[s] - nLimit;  // the scan goes down to the entry after this one
      if (pArr[i].nCoord - nMost >= nEdge)
        i = Lower(pArr, iEnd + 1, i + 1, nEdge + nMost) - 1;
      for (; i > iEnd; --i) {
        const finder_side_t &side = s < 2 ? FinderSideX(i) : FinderSideY(i);
        if ((side.bHigh ? pArr[i].nCoord - side.nWide : pArr[i].nCoord) < nEdge &&
            Past(s, unit_from_sort_id(pArr[i].dwUnitId)))
          return anFirst[s] - i;
      }
    }
    return nLimit;
  };

  // The first turn from nFrom at which scan s meets an entry near enough its edge of the
  // rectangle for its unit to be past it, by the widest box, or the scan's last turn and 1.
  int anEnd[4] = {xLo + 1, nCount - xHi, yLo + 1, nCount - yHi};
  auto Near = [&](int s, int nFrom) {
    if (nFrom >= anEnd[s])
      return anEnd[s];
    const pos_sort_ent_t *pArr = s < 2 ? g_pos_sort_x : g_pos_sort_y;
    const int nEdge = s == 0 ? rc.left : s == 1 ? rc.right : s == 2 ? rc.top : rc.bottom;
    if (s & 1)
      return Lower(pArr, anFirst[s] + nFrom, anFirst[s] + anEnd[s], nEdge - nMost) - anFirst[s];
    return anFirst[s] - (Lower(pArr, anFirst[s] - anEnd[s] + 1, anFirst[s] - nFrom + 1, nEdge + nMost) - 1);
  };

  // Each scan: the turn it ends at, the ordering's end until a unit past the rectangle is met
  // before it; the turn before which none is, as the rectangle stands (the entries from there
  // on are looked at only when the scan has an entry of the class's among or after them); and
  // the turn of its next marked entry.
  int anClear[4], anNext[4];
  for (int s = 0; s < 4; ++s) {
    if (anEnd[s] < 0)
      anEnd[s] = 0;
    anClear[s] = Near(s, 0);
    anNext[s] = Turn(s, 0);
  }

  for (;;) {
    int nTurn = INT_MAX;
    for (int s = 0; s < 4; ++s)
      if (anNext[s] < anEnd[s] && anNext[s] < nTurn)
        nTurn = anNext[s];
    if (nTurn == INT_MAX)
      break;
    bool bFound = false;
    for (int s = 0; s < 4; ++s) {
      if (anNext[s] != nTurn || nTurn >= anEnd[s])
        continue;
      // the scan has not ended before this entry, nor at it
      if (nTurn >= anClear[s]) {
        const int nAt = End(s, anClear[s], nTurn + 1);
        if (nAt <= nTurn) {
          anEnd[s] = nAt;
          continue;
        }
        anClear[s] = nTurn + 1;
      }
      const int i = (s & 1) ? anFirst[s] + nTurn : anFirst[s] - nTurn;
      // the unit read where its box, beside the entry, meets the rectangle on the other axis
      if (s < 2) {
        const finder_side_t &side = FinderSideX(i);
        if (side.nHigh >= rc.top && side.nLow < rc.bottom) {
          CUnit *p = unit_from_sort_id(g_pos_sort_x[i].dwUnitId);
          if (p->pSprite->wPosY >= rc.top && p->pSprite->wPosY < rc.bottom)
            Take(p, &bFound);
        }
      } else {
        const finder_side_t &side = FinderSideY(i);
        if (side.nHigh >= rc.left && side.nLow < rc.right) {
          CUnit *p = unit_from_sort_id(g_pos_sort_y[i].dwUnitId);
          if (PosS(p->pSprite->wPosX) >= rc.left && PosS(p->pSprite->wPosX) < rc.right)
            Take(p, &bFound);
        }
      }
      anNext[s] = Turn(s, nTurn + 1);
    }
    if (bFound) {
      // each scan's entries through this turn were met with the rectangle as it was
      for (int s = 0; s < 4; ++s) {
        const int nTo = nTurn + 1 < anEnd[s] ? nTurn + 1 : anEnd[s];
        if (anClear[s] < nTo) {
          const int nAt = End(s, anClear[s], nTo);
          if (nAt < nTo)
            anEnd[s] = nAt;
        }
      }
      // the rectangle drawn in about the nearest, as the walk draws it at a turn's end
      if (rc.left < PosS(nPosX) - nBest)
        rc.left = PosS(nPosX - nBest);
      if (rc.right > PosS(nPosX) + nBest)
        rc.right = PosS(nPosX + nBest);
      if (rc.top < PosS(nPosY) - nBest)
        rc.top = PosS(nPosY - nBest);
      if (rc.bottom > PosS(nPosY) + nBest)
        rc.bottom = PosS(nPosY + nBest);
      for (int s = 0; s < 4; ++s)
        anClear[s] = Near(s, nTurn + 1);
    }
  }

  return pBest;
}
}  // namespace

void FindClassType(const CUnit *pUnit)
{
  const size_t n = static_cast<size_t>(pUnit - sgUnitsMem);
  if (n >= POOL_UNITS_STORE)
    return;
  const unsigned char bClass = FindClassOf(pUnit);
  if (g_findClass[n] == bClass)
    return;
  g_findClass[n] = bClass;
  if (s_bFindClassDirty.load(std::memory_order_relaxed))
    return;
  // a unit in the finder whose type changed: kept or not as its class says
  int nLeft, nTop;
  if (bClass != 0 && FinderGridCorner(static_cast<int>(n) + 1, &nLeft, &nTop))
    ClassCellIn(static_cast<int>(n), nLeft, nTop);
  else
    ClassCellOut(static_cast<int>(n));
}

void FindClassPut(int nSlot, int nLeft, int nTop)
{
  // while the table waits to be read again the cells do too
  if (!s_bFindClassDirty.load(std::memory_order_relaxed))
    ClassCellIn(nSlot, nLeft, nTop);
}

void FindClassTake(int nSlot)
{
  if (!s_bFindClassDirty.load(std::memory_order_relaxed))
    ClassCellOut(nSlot);
}

void FindClassDirty()
{
  s_bFindClassDirty.store(true, std::memory_order_release);
}

const unsigned char *FindClassTable()
{
  static const char *const s_pszAsked = getenv("HYPERION_FIND_CLASS");
  if (s_pszAsked != NULL ? s_pszAsked[0] != '1' : g_pools.units < 4096)
    return NULL;
  if ((g_hxRuleOptions & HX_OPT_EUD) != 0)
    return NULL;
  if (s_bFindClassDirty.load(std::memory_order_acquire)) {
    std::lock_guard<std::mutex> lock(s_findClassLock);
    if (s_bFindClassDirty.load(std::memory_order_relaxed)) {
      const int nSlots = g_pools.units < POOL_UNITS_STORE ? g_pools.units : POOL_UNITS_STORE;
      for (class_cell_t &cell : s_classCell)
        cell.slots.clear();
      memset(g_findClassAt, 0, sizeof g_findClassAt);
      for (int n = 0; n < nSlots; ++n) {
        g_findClass[n] = FindClassOf(&sgUnitsMem[n]);
        int nLeft, nTop;
        if (g_findClass[n] != 0 && FinderGridCorner(n + 1, &nLeft, &nTop))
          ClassCellIn(n, nLeft, nTop);
      }
      s_bFindClassDirty.store(false, std::memory_order_release);
    }
  }
  return g_findClass;
}

// HYPERION_FIND_CHECK=<n> walks as classic does too, one search in n (1 for every search:
// the walk for a search that finds nothing is the cost the classes save), and logs to
// hyperion_find_check.log a
// search the two answer differently.
CUnit *__fastcall FindNearestOfClass(CUnit *pExclude, spos_t nPosX, spos_t nPosY, int xLo, int yLo, int xHi, int yHi,
                                     const mrect_t *pArea, find_filter_t pfnFilter, void *pContext, int nClass,
                                     int nAlso, int nOwner)
{
  const unsigned char *pClass = FindClassTable();
  if (pClass == NULL)
    return sub_442D90(pExclude, nPosX, nPosY, xLo, yLo, xHi, yHi, pArea, pfnFilter, pContext);
  CUnit *pFound = NearestOfClass(pExclude, nPosX, nPosY, xLo, yLo, xHi, yHi, pArea, pfnFilter, pContext, pClass, nClass, nAlso, nOwner);
  static const int s_nCheck = [] {
    const char *psz = getenv("HYPERION_FIND_CHECK");
    return psz == NULL ? 0 : atoi(psz) > 1 ? atoi(psz) : 1;
  }();
  thread_local unsigned t_nSearch = 0;
  if (s_nCheck != 0 && ++t_nSearch % static_cast<unsigned>(s_nCheck) == 0) {
    static std::atomic<unsigned> s_nChecked(0), s_nDiffer(0);
    CUnit *pWalk = sub_442D90(pExclude, nPosX, nPosY, xLo, yLo, xHi, yHi, pArea, pfnFilter, pContext);
    const unsigned nChecked = ++s_nChecked;
    const bool bDiffer = pWalk != pFound;
    if (bDiffer)
      ++s_nDiffer;
    if ((bDiffer && s_nDiffer <= 1000) || (nChecked & 1023) == 0) {
      std::lock_guard<std::mutex> lock(s_findClassLock);
      if (FILE *f = fopen("hyperion_find_check.log", "a")) {
        if (bDiffer)
          fprintf(f, "class %d: the walk found unit %d, the classes' walk unit %d\n", nClass,
                  pWalk != NULL ? static_cast<int>(pWalk - sgUnitsMem) : -1,
                  pFound != NULL ? static_cast<int>(pFound - sgUnitsMem) : -1);
        else
          fprintf(f, "class: %u checked, %u differ\n", nChecked, s_nDiffer.load());
        fclose(f);
      }
    }
  }
  return pFound;
}

CUnit *FindNearestOfClassOnMap(int x, int y, int(__fastcall *pfnFilter)(CUnit *, int), intptr_t nContext, int nClass)
{
  const int nIdxX = SearchFinder(g_pos_sort_x, PosS(x), 1);
  const int nIdxY = SearchFinder(g_pos_sort_y, PosS(y), 1);
  return FindNearestOfClass(NULL, x, y, nIdxX - 1, nIdxY - 1, nIdxX, nIdxY, &sgMapPixRect_g,
                            reinterpret_cast<find_filter_t>(pfnFilter), reinterpret_cast<void *>(nContext), nClass);
}
#else
void FindClassType(const CUnit *) {}
void FindClassDirty() {}
const unsigned char *FindClassTable() { return NULL; }
CUnit *FindNearestOfClassOnMap(int x, int y, int(__fastcall *pfnFilter)(CUnit *, int), intptr_t nContext, int)
{
  return sub_442D40(x, y, &sgMapPixRect_g, pfnFilter, nContext);
}
CUnit *__fastcall FindNearestOfClass(CUnit *pExclude, spos_t nPosX, spos_t nPosY, int xLo, int yLo, int xHi, int yHi,
                                     const mrect_t *pArea, find_filter_t pfnFilter, void *pContext, int, int, int)
{
  return sub_442D90(pExclude, nPosX, nPosY, xLo, yLo, xHi, yHi, pArea, pfnFilter, pContext);
}
#endif

// find_foreach_unit.
//
// Walk the units overlapping pArea, stopping at the first the callback accepts;
// NULL when the walk runs out. Each of the three exits returns a different value
// and so carries its own finish_unit_iteration.
CUnit *__fastcall find_foreach_unit(const mrect_t *pArea, FindUnitCb pfnCb,
                                    void *pCtx)
{
  CUnit **ppList = find_units_in_rect(const_cast<mrect_t *>(pArea));
  CUnit **pp = ppList;
  CUnit *pUnit;

  if (pfnCb != NULL && *ppList != NULL) {
    do {
      if (pfnCb(*pp, pCtx)) {
        pUnit = *pp;
        finish_unit_iteration(ppList);
        return pUnit;
      }
      ++pp;
    } while (*pp != NULL);
    finish_unit_iteration(ppList);
    return NULL;
  }

  pUnit = *ppList;
  finish_unit_iteration(ppList);
  return pUnit;
}
