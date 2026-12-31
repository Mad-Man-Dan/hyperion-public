// finderidx.h -- a unit's four indices into the finder's orderings (CUnitBounds.cpp).
//
// The game keeps them in the unit at +0x13C to +0x148: left and right in g_pos_sort_x,
// top and bottom in g_pos_sort_y. Taking an entry out of an ordering renumbers every entry
// after it, and through the unit's index each entry's unit, a cache miss each with tens of
// thousands of units. Hyperion keeps them in a table of their own by unit slot instead, the
// truth while the game runs, -1 for a unit outside the finder. FinderIdxSync writes them
// back into the units before anything reads a unit whole (the state check, a snapshot, the
// end of a frame); FinderIdxRebuild reads them out again after a snapshot's restore.
#ifndef OC117_FINDERIDX_H
#define OC117_FINDERIDX_H

#include "CUnit.h"
#include "poollimits.h"

#if !defined(OC_DLL_MODE) && !defined(_M_IX86)
#define HX_FINDER_DENSE 1
#endif

// The index as the unit holds it, k = 0 left, 1 right, 2 top, 3 bottom.
inline int &FinderIdxInUnit(const CUnit *pUnit, int k)
{
  return *reinterpret_cast<int *>(reinterpret_cast<BYTE *>(const_cast<CUnit *>(pUnit)) +
                                  offsetof(CUnit, _unmapped_138) + 4 + 4 * k);
}

#ifdef HX_FINDER_DENSE
extern CUnit sgUnitsMem[POOL_UNITS_STORE];
extern int g_finderIdx[4][POOL_UNITS_STORE];  // by index, then unit slot
extern bool g_bFinderIdxDirty;

inline int &FinderIdx(const CUnit *pUnit, int k)
{
  const size_t n = static_cast<size_t>(pUnit - sgUnitsMem);
  return n < POOL_UNITS_STORE ? g_finderIdx[k][n] : FinderIdxInUnit(pUnit, k);
}
#else
inline int &FinderIdx(const CUnit *pUnit, int k)
{
  return FinderIdxInUnit(pUnit, k);
}
#endif

// The units' own copies from the table, for the units in the finder.
void FinderIdxSync();
// The table from the units' copies and the orderings.
void FinderIdxRebuild();

#endif  // OC117_FINDERIDX_H
