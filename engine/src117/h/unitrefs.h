// unitrefs.h -- the unit fields that can hold another unit, which RemoveUnitReferences clears
// when that unit dies, kept by an index of which fields refer to each unit
// (port/gameplay/port_unitrefs.cpp), so a death visits only the units that refer to it rather
// than every unit slot.
//
// Each such field is a UnitRef: it reads as the plain value, and an assignment tells the index.
// Its copy assignment is deleted so a write from another UnitRef goes through the value, and so
// the compiler finds any write that would pass the index by; a cast takes the plain value, .v.
// A value written another way (memset, a save's records, a byte arm of a union) leaves the index
// wider than the fields, never narrower, and the units it names are tested again.
#ifndef OC117_UNITREFS_H
#define OC117_UNITREFS_H

#include <stdint.h>

class CUnit;

// The fields, in RemoveUnitReferences' order; the arms of a union that hold a unit share one.
enum {
  UNIT_REF_EC,            // dwUnionEC
  UNIT_REF_ORDER_TARGET,  // pOrderTarget
  UNIT_REF_MOVE_TARGET,   // +0x14: _unmapped_14_width, CFlingy::pMoveTargetUnit
  UNIT_REF_7C,            // dwUnion7C
  UNIT_REF_80,            // pUnion80
  UNIT_REF_IRRADIATE,     // pIrradiateSource
  UNIT_REF_C8,            // pUnionC8_SavedOrderTarget, pHangarPrev
  UNIT_REF_D0,            // pUnionD0
  UNIT_REF_C0,            // pUnionC0, pHangarDockedHead
  UNIT_REF_RALLY,         // pRallyUnit, pPsiLinkNext
  UNIT_REF_FIELDS
};

// A write of nValue to the field nField at pField; nothing when pField is not in a unit slot.
void UnitRefWrite(const void *pField, int nField, uintptr_t nValue);

template <int F, typename T>
struct UnitRefOf {
  T v;
  operator T() const { return v; }
  T operator->() const { return v; }
  UnitRefOf &operator=(T n) {
    if (n != v)
      UnitRefWrite(this, F, (uintptr_t)n);
    v = n;
    return *this;
  }
  UnitRefOf &operator=(const UnitRefOf &) = delete;
};

template <int F>
using UnitRef = UnitRefOf<F, CUnit *>;

#endif  // OC117_UNITREFS_H
