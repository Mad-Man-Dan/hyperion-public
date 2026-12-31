// findclass.h -- what a unit's type says of it, kept by unit slot for the nearest-unit search.
//
// Classic's nearest-unit search (sub_442D90, find.cpp) walks the finder's two orderings out
// from a point and asks the caller's filter of every unit in the rectangle, so a search for a
// rare kind of unit reads every unit in two bands of the map: 37,000 entries for a dark
// archon's feedback target in a battle of 80,000 units. A filter whose first test is of the
// unit's type can name that class here, and the search then takes the units of the class near
// the rectangle from this table, tests them in the order the walk's scans meet their entries,
// and finds where each scan ends in its ordering (find.cpp, NearestOfClass). The answer is the
// walk's own.
//
// The units of a class are also kept by where they are, in cells of 256 pixels by the top left
// corner of the box the finder files them by, so a search takes those near its rectangle
// without reading every slot. The finder says where a unit is filed and when it is taken out.
#ifndef HX_FINDCLASS_H
#define HX_FINDCLASS_H

#include <stdint.h>
#include "poollimits.h"

class CUnit;

// The classes, bits of a slot's byte.
enum {
  FIND_CLASS_CASTER = 1,   // the type is a spellcaster's (gulUnitTypeFlags 0x200000)
  FIND_CLASS_ARBITER = 2,  // an arbiter (type 0x47), which a hit unit's owner looks for over the whole map
  // a missile turret, a bunker, a spore colony or a photon cannon: what a corsair's web is
  // cast on at any distance (ai_test_best_disruptor_target)
  FIND_CLASS_AIR_DEFENCE = 4,
};

// For a search's nAlso: the filter takes units of any kind anywhere in the rectangle, but few
// of them, and changes nothing, so each unit there is asked ahead and the walk made over
// those it takes.
enum { FIND_ALSO_RECT = -1 };

// A unit's type was written (its init, an infested command centre).
void FindClassType(const CUnit *pUnit);
// The units were written some other way (a save loaded, a snapshot put back, the pools
// cleared): the table is read again from them when next wanted.
void FindClassDirty();
// The table, a byte a unit slot, or NULL where the search walks as classic does: a game of
// under 4,096 unit slots, whose walks are short, and an EUD game, whose triggers may write a
// type or its flags. HYPERION_FIND_CLASS=1 or 0 says so for any game.
const unsigned char *FindClassTable();
// The nearest unit to a point over the whole map that the filter takes (sub_442D40's search),
// for a filter that takes units of the classes nClass alone.
CUnit *FindNearestOfClassOnMap(int x, int y, int(__fastcall *pfnFilter)(CUnit *, int), intptr_t nContext, int nClass);

// The finder's side: a unit filed in its grid at a corner, or moved to another square
// (FindClassFiled), and a unit taken out of the finder (FindClassTaken). A cell's walk calls
// these from its own thread for its own units.
#ifndef OC_DLL_MODE
extern unsigned char g_findClass[POOL_UNITS_STORE];  // a slot's classes
extern int g_findClassAt[POOL_UNITS_STORE];          // the cell a slot is kept in, and 1; 0 for none
void FindClassPut(int nSlot, int nLeft, int nTop);
void FindClassTake(int nSlot);
inline void FindClassFiled(int nSlot, int nLeft, int nTop)
{
  if (g_findClass[nSlot] != 0)
    FindClassPut(nSlot, nLeft, nTop);
}
inline void FindClassTaken(int nSlot)
{
  if (g_findClassAt[nSlot] != 0)
    FindClassTake(nSlot);
}
#else
inline void FindClassFiled(int, int, int) {}
inline void FindClassTaken(int) {}
#endif

#endif  // HX_FINDCLASS_H
