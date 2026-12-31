// CUnitBounds.h -- declarations for src117/lang/CUnitBounds.cpp: unit collision
// bounds tracking lists. Class members are in CUnit.h; the free functions are
// __fastcall through /Gr and are declared without the keyword.

#ifndef OC117_CUNITBOUNDS_H
#define OC117_CUNITBOUNDS_H

#include "platform.h"

class CUnit;

// An entry of the two position-sort arrays, `g_pos_sort_x` @0x5C99B8 and
// `g_pos_sort_y` @0x5D03F8. The first dword is a one-based unit id, not a
// `CUnit *`: NewTrackingX forms `CUnit::Head() + id - 1` from it. collide.cpp's
// own TU-local copy of this struct names the slot `CUnit *pUnit` and never
// dereferences it.
struct pos_sort_ent_t
{
  /*0x00*/ DWORD dwUnitId;
  /*0x04*/ int   nCoord;
};
static_assert(sizeof(pos_sort_ent_t) == 0x08, "pos_sort_ent_t size (the [idx*8] stride)");
static_assert(offsetof(pos_sort_ent_t, dwUnitId) == 0x00, "pos_sort_ent_t::dwUnitId [base+idx*8]");
static_assert(offsetof(pos_sort_ent_t, nCoord)   == 0x04, "pos_sort_ent_t::nCoord   [base+idx*8+4]");

// 0x419500 (85 B). ECX, EDX and one stack word; all 15 callers read the full
// EAX.
int SearchFinder(pos_sort_ent_t *pArr, int nCoord, int nFlag);

// 0x419560 (52 B). Nullary; it ends in a tail jump to cunitfind_init, so void.
void cunit_bounds_init();

// 0x419D00 (141 B). ECX, EDX and one stack word; no caller reads EAX.
void DeleteTrackingX(pos_sort_ent_t *pArr, int nLo, int nHi);

// 0x419D90 (141 B). ECX, EDX and one stack word; no caller reads EAX.
void DeleteTrackingY(pos_sort_ent_t *pArr, int nLo, int nHi);

// 0x419E20 (140 B). ECX, EDX and one stack word; EAX is never set.
void NewTrackingX(pos_sort_ent_t *pArr, int nLo, int nHi);

// 0x419EB0 (140 B). ECX, EDX and one stack word; EAX is never set.
void NewTrackingY(pos_sort_ent_t *pArr, int nLo, int nHi);

// 0x41A090 (114 B). ECX, EDX and one stack word; no caller reads EAX.
void TrackXShift(pos_sort_ent_t *pArr, int nLo, int nHi);

// 0x41A110 (114 B). ECX, EDX and one stack word; no caller reads EAX.
void TrackYShift(pos_sort_ent_t *pArr, int nLo, int nHi);

// 0x421BE0 (149 B), in CUnitFind.cpp. Nullary. Declared here for
// cunit_bounds_init's tail jump; CUnitFind.h does not declare it.
void cunitfind_init();

// Hyperion: beside each entry of the two orderings, its unit's extent on the other axis
// and whether the entry is the unit's high edge. The walks over the orderings
// (get_units_in_rect, the pathing's contour_workspace_t::sub_488910) read a unit's other
// extent through its bound indices, a load from the unit and one from the other ordering for
// each entry walked, thousands a search in a large game. The sides move with their entries
// (NewTracking, DeleteTracking, TrackShift) and a unit's are written again where its
// coordinates change (BeginTracking, CoordSort, FinderSideUnit); a snapshot's restore makes
// them all again (FinderSideRebuild). HYPERION_FINDER_CHECK=1 compares each one read with
// the unit's own and writes any difference to hyperion_finder_check.log.
struct finder_side_t
{
  int nLow, nHigh;  // beside g_pos_sort_x the unit's top and bottom; beside _y its left and right
  int bHigh;        // the entry is the unit's right (x) or bottom (y) edge
  int nWide;        // the box's extent along the entry's own axis: its other edge is this far off
};
extern finder_side_t g_finder_side_x[];
extern finder_side_t g_finder_side_y[];
extern bool g_bFinderSideCheck;
void FinderSideUnit(CUnit *pUnit);
void FinderSideRebuild();
void FinderSideVerify(int bY, int nIdx);
void FinderSideDiffer(const char *pszWhat, int nIdx);

// Hyperion: the finder's units in a grid by their top left corner, squares of 128
// pixels, kept where their sides are, so a box search need not walk the x ordering
// over the map's whole height. FinderGridRect gives the units get_units_in_rect's walk keeps
// for a box, each with the index of the entry the walk meets it at first, so that in that
// order they are the walk's answer: a unit is kept when one of its x edges is in the box's x
// range and its y extent meets the box's, and its edges are within the widest and tallest
// unit seen of its corner. Exact while the orderings are in order, which they are between
// CoordSort's calls; HYPERION_FINDER_CHECK=1 compares it with the walk.
struct finder_kept_t
{
  int nKey;  // the x ordering's index the walk meets the unit at first
  int nId;   // its one-based id
};
// The owners a search keeps, for FinderGridRect to pass over the squares and units of the
// others without reading them: one owner alone (nOnly, 0 or more) or each owner's byte in
// abKeep, the same owners folded as the squares fold them (FinderOwnersOf), and bits of dwFlags
// a kept unit has one of (0 for any).
struct finder_owners_t
{
  unsigned long long qFold;
  int nOnly;
  unsigned dwFlags;
  unsigned char abKeep[256];
};
int FinderGridRect(int nLeft, int nTop, int nRight, int nBottom, finder_kept_t *pOut,
                   const finder_owners_t *pOwners = 0);
// CUnit::GetUnitsInRectangle's answer for pSelf from the grid: the units its four walks out from
// pSelf's entries keep, each once for every entry of its own a walk passes, in the walks' order.
// Writes them to ppOut and returns how many. Exact while the orderings are in order.
int FinderGridAround(CUnit *pSelf, int nArg0, int nArg1, CUnit **ppOut);
// The index of the x entry get_units_in_rect's walk over the columns nLeft to before nRight
// meets pUnit at first: FinderGridRect's key for it.
int FinderWalkKey(CUnit *pUnit, int nLeft, int nRight);
// Whether a y entry lies from nTop to before nBottom: get_units_in_rect finds nothing when none
// does, whatever the grid holds.
bool FinderRowsMeet(int nTop, int nBottom);
// FinderGridRectEach's units that also reach into the clip box (inclusive), walking only the
// squares the clip box needs: for a caller that would refuse every unit outside it. A square
// none of whose owners is in qOwners (FinderOwnersOf, ORed) is passed over: for a caller that
// would refuse every unit of the other owners.
void FinderGridRectEachClip(int nLeft, int nTop, int nRight, int nBottom, const int anClip[4],
                            unsigned long long qOwners, void (*pfn)(CUnit *, void *), void *pv);
// An owner as the grid's squares fold them, to be ORed into FinderGridRectEachClip's qOwners.
unsigned long long FinderOwnersOf(int nSlot);
// The unit's owner again, after CUnit::SetPlayer: its square's owners take it.
void FinderGridOwner(CUnit *pUnit);
// The same units, each handed to pfn as the grid meets it, in no order, for a caller to whom
// the order makes no difference.
void FinderGridRectEach(int nLeft, int nTop, int nRight, int nBottom, void (*pfn)(CUnit *, void *), void *pv,
                        const finder_owners_t *pOwners = 0);
// The units with an x entry at an index from nX0 to before nX1 and a y entry from nY0 to before
// nY1, each with the first of its x entries in that span as its key: find_units_in_rect's
// answer, in its order once sorted by the key (CUnitFind.cpp). The spans must hold an entry each.
int FinderGridEntries(int nX0, int nX1, int nY0, int nY1, finder_kept_t *pOut);
// The entries of one kind of edge (bY: the y ordering's, else the x's; bHigh: bottom or right)
// at nFrom to nTo, both included, of the units whose other extent may reach from nOtherLo to
// nOtherHi (its high end at nOtherLo or past it, its low end at nOtherHi or before it), as
// indices in the ordering, in order. The contour walks' grid (sai_Contours.cpp).
int FinderGridEdges(int bY, int bHigh, int nFrom, int nTo, int nOtherLo, int nOtherHi, int *pOut);
// Several FinderGridEdges at once, each answer the same: the squares the queries cover walked
// once, then each query's entries taken from its own squares (a contour scan's four walks).
// pnOut[q] entries go to ppOut[q], which must hold an entry for every unit.
struct finder_edges_t {
  int bY, bHigh, nFrom, nTo, nOtherLo, nOtherHi;
};
void FinderGridEdgesSet(const finder_edges_t *pQuery, int nQueries, int *const *ppOut, int *pnOut);
// finderidx.h: the units' own copies of their finder indices from the table, before a unit
// is read whole.
void FinderIdxSync();

// The largest magnitude of any unit's edge since the map began.
int FinderMostAbs();

// The finder while the movement walk is in cells (cells.h): the searches' answers from the grid,
// in the order of an entry's coordinate and then its index as the walk began, each written to
// ppOut with its count returned. Sweep is CUnit::GetUnitsInMoveSweep's, Around
// CUnit::GetUnitsInRectangle's, Rect get_units_in_rect's and Find find_units_in_rect's (nMostW
// and nMostH the widest and tallest unit's sizes, as it takes them).
int FinderCellSweep(CUnit *pSelf, int nDx, int nDy, CUnit **ppOut);
int FinderCellAround(CUnit *pSelf, int nArg0, int nArg1, CUnit **ppOut);
int FinderCellRect(int nLeft, int nTop, int nRight, int nBottom, CUnit **ppOut);
int FinderCellFind(int nLeft, int nTop, int nRight, int nBottom, int nMostW, int nMostH, CUnit **ppOut);
// One ordering (bY: the y one) put back in order after the cells, each moved entry's index with it.
void FinderCellsSort(int bY);
// The widest or tallest unit of the grid's large layer since the map began.
int FinderLargeMost();
// The widest or tallest of every unit filed since the map began: no box's extent is more.
int FinderWidest();
// FinderGridRectEach's units whose pathing region (GetRegion_CUnit) is nRegion, for a caller
// that keeps those alone. Each square of the grid keeps the regions its units' positions can
// lie in, made when first asked for: a square with none of them the region is passed over, and
// in one that lies whole in the region no unit's region is looked up.
void FinderGridRegionEach(int nLeft, int nTop, int nRight, int nBottom, int nRegion, void (*pfn)(CUnit *, void *),
                          void *pv, const finder_owners_t *pOwners = 0);
// The squares' regions made again when next asked for: the regions' map was written.
// g_dwRegionsWritten counts the calls, for whatever else keeps an answer read from the map.
void FinderRegionTagsForget();
extern unsigned g_dwRegionsWritten;
// The regions of the map's tiles under the pixels from (nX0, nY0) to (nX1, nY1), each folded to
// a bit in *pqFold: the region when there is one alone, or -1 (sai.cpp).
int GetRegionsOfRect(int nX0, int nY0, int nX1, int nY1, unsigned long long *pqFold);
// The top left corner the grid files a unit by (nId one-based); false for a unit not filed.
bool FinderGridCorner(int nId, int *pnLeft, int *pnTop);

inline const finder_side_t &FinderSideX(int nIdx)
{
  if (g_bFinderSideCheck)
    FinderSideVerify(0, nIdx);
  return g_finder_side_x[nIdx];
}

inline const finder_side_t &FinderSideY(int nIdx)
{
  if (g_bFinderSideCheck)
    FinderSideVerify(1, nIdx);
  return g_finder_side_y[nIdx];
}

#endif  // OC117_CUNITBOUNDS_H
