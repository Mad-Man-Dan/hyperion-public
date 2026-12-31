// port_unitrefs.cpp -- which unit fields and which queued orders refer to each unit
// (h/unitrefs.h), so that a death's RemoveTargetReferences visits only the units that may refer
// to it (CUnitInit.cpp, UnitRefsFind).
//
// Each field of each unit slot is a node, and so is each order of the pool; a node is listed
// under the slot of the unit its value is. A field's write moves its node; an order is listed
// when AllocOrder gives it its target and taken out when it is freed. An order's unit is the one
// whose queue it was last put in, which CLink's primitives see by the queue's head or tail they
// are handed. The lists are read again from the units and their queues when those were set
// some other way (a save loaded or written, a snapshot put back, the pools cleared), as the unit
// lists' table is (unitlist.h). A value that is not a unit's own address is in no list.
#include <string.h>

#include "port_unitrefs.h"
#include "../../h/CUnit.h"
#include "../../h/COrder.h"
#include "../../h/unitlist.h"
#include "../../h/poollimits.h"  // g_pools

#ifdef HX_UNIT_LISTS

extern COrder sgOrders[POOL_ORDERS_STORE] OC_UNALIGNED;
extern DWORD gulUnitTypeFlags[];

namespace {

const int F = UNIT_REF_FIELDS;
const int UNIT_NODES = POOL_UNITS_STORE * F;  // then one node an order
const int NODES = UNIT_NODES + POOL_ORDERS_STORE;

// slot + 1 or node + 1, 0 for none
int s_head[POOL_UNITS_STORE];             // the first node listed under the unit's slot
// A node's three together, 16 bytes: a field's write reads and writes all of them, and apart
// they were three lines of memory a write where this is one.
struct ref_node_t {
  int nNext;  // the node after, under the same slot
  int nPrev;
  int nOn;    // the slot the node is listed under
  int nUnused;
};
ref_node_t s_node[NODES];
int s_owner[POOL_ORDERS_STORE];           // the slot of the unit whose queue the order is in
bool s_bDirty = true;

// The slot of the unit at address n, or -1.
inline int SlotAt(uintptr_t n)
{
  const uintptr_t nOff = n - reinterpret_cast<uintptr_t>(sgUnitsMem);
  const uintptr_t nEnd = static_cast<uintptr_t>(g_pools.units) * sizeof(CUnit);
  if (nOff >= nEnd || nOff % sizeof(CUnit) != 0)
    return -1;
  return static_cast<int>(nOff / sizeof(CUnit));
}

// The slot of the unit the address p is inside, or -1.
inline int SlotHolding(const void *p)
{
  const uintptr_t nOff = reinterpret_cast<uintptr_t>(p) - reinterpret_cast<uintptr_t>(sgUnitsMem);
  const uintptr_t nEnd = static_cast<uintptr_t>(g_pools.units) * sizeof(CUnit);
  return nOff < nEnd ? static_cast<int>(nOff / sizeof(CUnit)) : -1;
}

// The order's index in the pool, or -1.
inline int OrderAt(const void *p)
{
  const uintptr_t nOff = reinterpret_cast<uintptr_t>(p) - reinterpret_cast<uintptr_t>(sgOrders);
  const uintptr_t nEnd = static_cast<uintptr_t>(g_pools.orders) * sizeof(COrder);
  if (nOff >= nEnd || nOff % sizeof(COrder) != 0)
    return -1;
  return static_cast<int>(nOff / sizeof(COrder));
}

void Unlink(int nNode)
{
  const int nOn = s_node[nNode].nOn - 1;
  if (nOn < 0)
    return;
  const int nPrev = s_node[nNode].nPrev, nNext = s_node[nNode].nNext;
  if (nPrev != 0)
    s_node[nPrev - 1].nNext = nNext;
  else
    s_head[nOn] = nNext;
  if (nNext != 0)
    s_node[nNext - 1].nPrev = nPrev;
  s_node[nNode].nOn = 0;
  s_node[nNode].nPrev = 0;
  s_node[nNode].nNext = 0;
}

void Link(int nNode, int nTo)
{
  const int nFirst = s_head[nTo];
  s_node[nNode].nNext = nFirst;
  s_node[nNode].nPrev = 0;
  if (nFirst != 0)
    s_node[nFirst - 1].nPrev = nNode + 1;
  s_head[nTo] = nNode + 1;
  s_node[nNode].nOn = nTo + 1;
}

void Move(int nNode, uintptr_t nValue)
{
  const int nTo = SlotAt(nValue);
  if (s_node[nNode].nOn - 1 == nTo)
    return;
  Unlink(nNode);
  if (nTo >= 0)
    Link(nNode, nTo);
}

uintptr_t FieldValue(const CUnit &u, int nField)
{
  switch (nField) {
  case UNIT_REF_EC: return u.dwUnionEC;
  case UNIT_REF_ORDER_TARGET: return reinterpret_cast<uintptr_t>(u.pOrderTarget.v);
  case UNIT_REF_MOVE_TARGET: return reinterpret_cast<uintptr_t>(u._unmapped_14_width.v);
  case UNIT_REF_7C: return u.dwUnion7C;
  case UNIT_REF_80: return reinterpret_cast<uintptr_t>(u.pUnion80.v);
  case UNIT_REF_IRRADIATE: return reinterpret_cast<uintptr_t>(u.pIrradiateSource.v);
  case UNIT_REF_C8: return reinterpret_cast<uintptr_t>(u.pUnionC8_SavedOrderTarget.v);
  case UNIT_REF_D0: return reinterpret_cast<uintptr_t>(u.pUnionD0.v);
  case UNIT_REF_C0: return reinterpret_cast<uintptr_t>(u.pUnionC0.v);
  default: return reinterpret_cast<uintptr_t>(u.pRallyUnit.v);
  }
}

// The orders of the unit's queue, listed as its own.
void RebuildQueue(int nSlot)
{
  int nLeft = g_pools.orders;  // a queue is never longer than the pool
  for (const COrder *pOrder = sgUnitsMem[nSlot].pOrderQueueHead; pOrder != NULL && nLeft > 0;
       pOrder = pOrder->pNext, --nLeft) {
    const int nOrder = OrderAt(pOrder);
    if (nOrder < 0)
      return;
    s_owner[nOrder] = nSlot + 1;
    const int nTo = SlotAt(reinterpret_cast<uintptr_t>(pOrder->target.pUnit));
    if (nTo >= 0 && s_node[UNIT_NODES + nOrder].nOn == 0)
      Link(UNIT_NODES + nOrder, nTo);
  }
}

void Rebuild()
{
  const int nSlots = g_pools.units;
  memset(s_head, 0, sizeof(int) * nSlots);
  memset(s_node, 0, sizeof s_node);
  memset(s_owner, 0, sizeof s_owner);
  for (int n = nSlots - 1; n >= 0; --n) {
    const CUnit &u = sgUnitsMem[n];
    for (int f = 0; f < F; ++f) {
      const int nTo = SlotAt(FieldValue(u, f));
      if (nTo >= 0)
        Link(n * F + f, nTo);
    }
  }
  // the queues of the units in the two lists, and of their turrets, which the walks reach
  // through their base
  for (int n = 0; n < nSlots; ++n) {
    const unsigned char nList = g_unitList[n];
    if (nList != UNIT_LIST_USED && nList != UNIT_LIST_TRANS)
      continue;
    RebuildQueue(n);
    const CUnit *pSub = sgUnitsMem[n].subunit;
    const int nSub = SlotAt(reinterpret_cast<uintptr_t>(pSub));
    if (nSub >= 0 && (gulUnitTypeFlags[pSub->wType] & 0x10))
      RebuildQueue(nSub);
  }
  s_bDirty = false;
}

}  // namespace

void UnitRefWrite(const void *pField, int nField, uintptr_t nValue)
{
  if (s_bDirty)
    return;
  const int nSlot = SlotHolding(pField);
  if (nSlot >= 0)
    Move(nSlot * F + nField, nValue);
}

void UnitRefsOrderMade(const COrder *pOrder)
{
  if (s_bDirty)
    return;
  const int nOrder = OrderAt(pOrder);
  if (nOrder < 0)
    return;
  s_owner[nOrder] = 0;
  Move(UNIT_NODES + nOrder, reinterpret_cast<uintptr_t>(pOrder->target.pUnit));
}

void UnitRefsOrderFreed(const COrder *pOrder)
{
  if (s_bDirty)
    return;
  const int nOrder = OrderAt(pOrder);
  if (nOrder < 0)
    return;
  s_owner[nOrder] = 0;
  Unlink(UNIT_NODES + nOrder);
}

void UnitRefsQueueNote(const void *pLink, const void *ppEnd)
{
  if (s_bDirty)
    return;
  const int nSlot = SlotHolding(ppEnd);
  if (nSlot < 0)
    return;
  const CUnit &u = sgUnitsMem[nSlot];
  if (ppEnd != static_cast<const void *>(&u.pOrderQueueHead) && ppEnd != static_cast<const void *>(&u.pOrderQueueTail))
    return;
  const int nOrder = OrderAt(pLink);
  if (nOrder >= 0)
    s_owner[nOrder] = nSlot + 1;
}

void UnitRefsDirty()
{
  s_bDirty = true;
}

bool UnitRefsOf(const CUnit *pTarget, std::vector<int> *pSlots)
{
  if (s_bDirty)
    Rebuild();
  pSlots->clear();
  const int nTarget = SlotAt(reinterpret_cast<uintptr_t>(pTarget));
  if (nTarget < 0)
    return false;
  for (int nNode = s_head[nTarget]; nNode != 0; nNode = s_node[nNode - 1].nNext) {
    const int n = nNode - 1;
    if (n < UNIT_NODES) {
      pSlots->push_back(n / F);
    } else {
      // an order made for it and not yet seen put in a queue: whose it is is not known
      const int nOwner = s_owner[n - UNIT_NODES];
      if (nOwner == 0)
        return false;
      pSlots->push_back(nOwner - 1);
    }
  }
  return true;
}

#else

void UnitRefWrite(const void *, int, uintptr_t) {}
void UnitRefsOrderMade(const COrder *) {}
void UnitRefsOrderFreed(const COrder *) {}
void UnitRefsQueueNote(const void *, const void *) {}
void UnitRefsDirty() {}

#endif
