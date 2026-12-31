// Under Hyperion's pathing, a re-path's local search is answered with the others after the
// movement walk, on the worker threads, instead of in the walk.
//
// A unit at a handler's PathFollow (the re-path handlers, PathFollowPath, PathStartPath and path
// state 0x16) makes its search's request as PathFollow and sai_path_waypoint would (the step
// through its path, its region search and blocker, its filters) without changing anything, and
// stands. After the walk every request is searched against the units as the walk
// left them, each in a storage of its own (port_pathwork.h), and the units that stood move again
// in the walk's order, each handler taking its answer where its search would run. Nothing waits
// past the frame, so a save, a snapshot or the state check never sees a request; the answers do
// not depend on the threads that made them.
#ifndef HX_PORT_PATHBATCH_H
#define HX_PORT_PATHBATCH_H

#include "port_pathwork.h"

class CUnit;
struct path_search_t;
struct point16_t;

// At a handler's PathFollow (CUnitPath.cpp), before anything it does first that would change
// the unit, with the filters it would search with and whether it gives its path back first:
// true when the unit's request waits for the batch and the handler returns at once.
bool PathBatchDefer(CUnit *pUnit, const PathFilter &filter, bool bKilled);
// A request a cell's walk took on its thread (cells.h) joins the batch, at the walk's end and
// in the walk's order.
void PathBatchCellJoin(void *pList, int nItem);
// The request being made in a cell would read past what its walk may (LocalPathAdvance): it
// is not taken.
void PathBatchRefuse();

// LocalPathAdvance at its local search: 0 to search, 1 when the request was taken (LocalPathAdvance
// returns FALSE), 2 when the answer is in *pSearch and *pbOk.
int PathBatchAtSearch(path_search_t *pSearch, int nRegion, const point16_t &pt, int *pbOk);

// The region search (sub_491300) depends on its two points and regions alone, the map's
// regions being fixed: the searches a request made while it was taken are kept, and the same
// searches as its unit moves again take their answers (PathBatchAreaKept, then
// PathBatchAreaUse) instead of searching again. PathBatchAreaKeep records one as it returns.
// HYPERION_PATH_AREA_CHECK=1 searches anyway and compares, to hyperion_path_area_check.log.
struct PathAreaKept;
const PathAreaKept *PathBatchAreaKept(const path_search_t *pSearch);
bool PathBatchAreaCheck();
int PathBatchAreaUse(const PathAreaKept *pKept, path_search_t *pSearch);
void PathBatchAreaKeep(const path_search_t *pSearch, int bOk, const PathAreaKept *pKept);
// The same search made again by a unit, in any pathing: each unit's last two region searches
// are kept by its slot, and one with the same points and regions takes its answer
// (PathAreaLast; PathAreaLastKeep records one). Not while the AI's choke search has regions
// out of the map's path lists (g_bAreaFixupsOpen, choke.h); cleared for a new game, whose
// map's regions differ. HYPERION_PATH_AREA_CHECK=1 searches anyway and compares.
const PathAreaKept *PathAreaLast(const path_search_t *pSearch);
void PathAreaLastKeep(const path_search_t *pSearch, int bOk);
void PathAreaGameStart();

// In the walk, after the unit's PathCalcMove (CUnit::UpdateMovement): true when the unit stood
// for the batch just now, so its turret waits too and moves once, with the unit, after it.
bool PathBatchStood(const CUnit *pUnit);

// Around the movement walk (CUnit::EntityUpdate): Begin lets re-paths wait; Answer searches
// what waits and returns how many units move again; Unit(i) arms the i-th unit's answer and
// returns it, to be moved; Done ends the frame's batch.
void PathBatchWalkBegin();
int PathBatchAnswer();
CUnit *PathBatchUnit(int i);
void PathBatchDone();

#endif  // HX_PORT_PATHBATCH_H
