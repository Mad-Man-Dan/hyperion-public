// A thread's own storage for the local path search, so that searches can run on several
// threads at once. The game's thread uses the game's storage unless it is given another.
#ifndef HX_PORT_PATHWORK_H
#define HX_PORT_PATHWORK_H

struct PathStats;
struct PathLocalOwn;

PathLocalOwn *PathLocalOwnNew();
void PathLocalOwnUse(PathLocalOwn *p);  // NULL: the game's
PathStats &PathLocalOwnStats(PathLocalOwn *p);

// sai_PathFindUtil.cpp: the bin table's part of it
void *PathBinsOwnNew();
void PathBinsOwnUse(void *p);

// CUnitPathUtil.cpp: what IsIntersectable takes from sgpResolveCollisionUnit_g and
// dword_69B578 on the game's thread, given to a search on another (NULL: the two)
class CUnit;
struct PathFilter {
  CUnit *pResolve;
  unsigned long dwMovers;
};
void PathFilterUse(const PathFilter *p);

#endif  // HX_PORT_PATHWORK_H
