// port_unitrefs.h -- the index of which units' fields and queued orders refer to each unit
// (port_unitrefs.cpp, h/unitrefs.h).
#pragma once
#include <vector>

#include "../../h/unitrefs.h"

class COrder;

// From AllocOrder, once the order has its target, and from FreeOrder.
void UnitRefsOrderMade(const COrder *pOrder);
void UnitRefsOrderFreed(const COrder *pOrder);
// From CLink's primitives: pLink was put in the list whose head or tail is at ppEnd; when that
// is a unit's order queue, the order is that unit's.
void UnitRefsQueueNote(const void *pLink, const void *ppEnd);
// The units and orders were set some other way; the index is read again when next wanted.
void UnitRefsDirty();
// The slots whose fields or queued orders may hold pTarget, each at least once, in no order;
// false when that is not known (an order whose queue was not seen), and the caller walks.
bool UnitRefsOf(const CUnit *pTarget, std::vector<int> *pSlots);
