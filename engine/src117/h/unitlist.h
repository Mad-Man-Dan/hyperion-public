// Which of the unit lists each unit slot is in, the live units' or the carried ones', kept by the
// list primitives (CLists.cpp) so a walk of those lists can read their members by slot.
#ifndef OC117_UNITLIST_H
#define OC117_UNITLIST_H

#include "CUnit.h"
#include "CLink.h"
#include "poollimits.h"
#include "../gen/globals117.h"

#if !defined(OC_DLL_MODE) && !defined(_M_IX86)
#define HX_UNIT_LISTS 1

enum { UNIT_LIST_NONE = 0, UNIT_LIST_USED = 1, UNIT_LIST_TRANS = 2 };

extern CUnit sgUnitsMem[POOL_UNITS_STORE];
extern unsigned char g_unitList[POOL_UNITS_STORE];
// The changes to the live units' list, counted, so a copy of the list is known to hold while
// the count stands (CUnitUpdate2.cpp's walks)
extern unsigned g_nUsedListChanges;

// From CLink::PrependThis and CLink::Unlink: a unit joins or leaves one of the two lists.
inline void UnitListNote(CLink *pLink, CLink **ppHead, bool bIn)
{
  int nList;
  if (ppHead == reinterpret_cast<CLink **>(&sgpUsedHead))
    nList = UNIT_LIST_USED;
  else if (ppHead == reinterpret_cast<CLink **>(&sgpTransHead))
    nList = UNIT_LIST_TRANS;
  else
    return;
  if (nList == UNIT_LIST_USED)
    ++g_nUsedListChanges;
  const size_t n = static_cast<size_t>(reinterpret_cast<CUnit *>(pLink) - sgUnitsMem);
  if (n < POOL_UNITS_STORE)
    g_unitList[n] = static_cast<unsigned char>(bIn ? nList : UNIT_LIST_NONE);
}

// The lists were set some other way (a save loaded, a snapshot put back, the pools cleared):
// the table is read again from them when next wanted, as is the index of the units' references
// (port_unitrefs.h).
void UnitListDirty();
// From CLink's primitives: pLink was put in the list whose head or tail is at ppEnd, which may
// be a unit's order queue (port_unitrefs.h).
void UnitRefsQueueNote(const void *pLink, const void *ppEnd);
#else
inline void UnitListDirty() {}
#endif

#endif  // OC117_UNITLIST_H
