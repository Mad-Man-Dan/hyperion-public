// cells.h -- the movement walk in cells (port/gameplay/port_cells.cpp).
//
// A game with HX_OPT_CELLS cuts the map into squares of 512 pixels and walks its units' movement
// a cell at a time: the cells of one colour (a cell's column and row, odd or even), then the
// next colour's. Two cells of one colour have a cell between them, and a unit's step reaches
// under half a cell from where it began, so nothing one of them touches is touched by the
// other. That order is the game's, whatever the number of threads; cells of one colour are
// then walked by several threads at once.
//
// While a thread walks a cell, t_pCell is its scratch: the step's own globals (the staged
// position, the resolver's unit, the image's unit) are that thread's, and what must be done in
// one order (the finder's orderings, draw rows, animations, path nodes, sight) is put off to
// the walk's end. A classic game never sets it.
#ifndef HX_CELLS_H
#define HX_CELLS_H

#include "pos.h"

class CUnit;
class CSprite;
struct sai_path;
struct contours_t;

struct CellScratch {
  // the flingy's staged step (CFlingy.cpp)
  upos_t wStagedX, wStagedY, wOldX, wOldY;
  LONG nStagedDX, nStagedDY, nStagedSpeed;
  BYTE bOldMoveFlags, bStagedMoveFlags, bMoving, bStopping;
  // the walk machine's (CUnitPath.cpp)
  CUnit *pResolve;
  DWORD dwMovers;
  DWORD bUpdateLos;
  // the image scripts' (CImage.cpp)
  CUnit *pImageUnit;
  CUnit *pImageTargeter;
  // the unit stepping, and its draws of a random number this step
  CUnit *pUnit;
  unsigned nDraws;
  int nCell;      // the cell being walked
  bool bToTail;   // the unit stopped for the tail
  bool bFarRead;  // a search past the cell's reach, over a box CellMayReadBox allowed
  bool bQuiet;    // the quiet part of the units' order steps is being made (CellsQuietSteps)
  bool bScriptStopped;  // an image's script stopped before an opcode that is not quiet
  bool bSearch;   // the orders' walk's target searches are being made ahead (CellsQuietSteps)
  // the target survey's lists and ranges (CUnitSearches.cpp)
  DWORD anTargets[6];
  CUnit *apTargets[6][16];
  DWORD dwSearchRange, dwSearchMin;
};

extern thread_local CellScratch *t_pCell;

// A step global: the thread's own while it walks a cell, the game's otherwise.
#define HX_CELL(field, global) (*(t_pCell != NULL ? &t_pCell->field : &(global)))

inline bool CellsWalking()
{
  return t_pCell != NULL;
}

// Whether the game walks its movement in cells (HX_OPT_CELLS).
bool CellsGame();
// RulesForGame, for a new game: whether it is to walk in cells. With Hyperion's pathing, in a
// game on this machine alone: as HYPERION_CELLS=1 or 0 says, else as --pathing says ("cells"
// asks), else the "cells" setting (on, off), else a game past classic's limits.
bool CellsChosenThisGame();

// The walk of the frame's units (CUnit::EntityUpdate): the cells, what they put off, then the
// tail. ppWalk is the used list in its order.
void CellsWalk(CUnit *const *ppWalk, int nWalk);

// Whether a cell's walk steps a unit at this path state (CUnitPath.cpp); at the others the
// unit joins the tail.
bool CellStateWalked(int nPathState);
// The unit's step stops here for the tail: its state is as a classic step would find it.
void CellToTail();
// Whether the unit stepping has stopped for the tail.
bool CellStopped();
// Whether the unit crossed a tile in a cell before it joined the tail, so its sight is owed.
bool CellSightOwed(const CUnit *pUnit);
// The facing a unit's step began with, kept when it joins the tail, and given to its step
// there in place of nNow: its turret turns by the whole step's turn.
void CellTailFacing(const CUnit *pUnit, int nFacing);
int CellFacingOwed(const CUnit *pUnit, int nNow);
// The unit stepping crossed a tile: its sight is stamped at the walk's end (sub_423260).
void CellSight(CUnit *pUnit);
// The map's contours for a search of the unit stepping: the thread's copy in a cell's walk,
// whose search parameters are its own, the game's otherwise.
contours_t *CellContours(contours_t *pGame);
// A sprite from the draw row it was in to the one it stands in (CSprite.cpp).
void SpriteRowMove(CSprite *pSprite, int nOldRow);
// Whether pOther may be read by the unit stepping: its home cell is this one or one of
// another colour. A step that would read any other unit goes to the tail first.
bool CellMayRead(const CUnit *pOther);
// Whether the unit stepping may search the finder over a box: no unit another cell of this
// colour may be moving reaches it.
bool CellMayReadBox(int nLeft, int nTop, int nRight, int nBottom);

// Put off to the walk's end, in the walk's order.
void CellPathFree(sai_path *pPath);                    // sai_path_recycle
void CellPathStep(int nX, int nY);                     // CUnit::PathOneStep to the point, of the unit stepping
void CellAnimation(CSprite *pSprite, int bAnim, int bForce);  // CSprite::SetAnimation
void CellSpriteRow(CSprite *pSprite, int nOldRow);     // CSprite::SetPosition's draw rows
void CellPathWaits(void *pList, int nItem);            // a re-path's request joins the batch (PathBatchCellJoin)

// A draw of a random number in a cell: the unit's own, from the game's seed, the frame, the
// unit's slot and the draw's count.
int CellRand(int nTag);

// The finder's lists while a cell is walked (CUnitFind.cpp's nested-iteration stack): the
// thread's own. Open gives where to write a list, Close ends it after its last unit, Pop is
// finish_unit_iteration.
CUnit **CellListOpen();
void CellListClose(CUnit **ppEnd);
void CellListPop();

// The quiet part of the units' order steps, made ahead on the threads: the part of
// CUnit::UpdatePrimary that changes nothing but the unit and its sprite (its timers, an order
// that only counts down, its images' frames), which is most units' whole step on most frames.
// The orders' walk after it does the rest of each step in the walk's order
// (CUnit::UpdatePrimaryFrom). ppUnits is the used list in its order.
class CImage;
//
// What is quiet is told from the game's state alone, never from the view's (the selection, a
// circle's flash, the circles' and bars' own images): a quiet step is made at the frame's
// start, before the steps a whole one would follow, so a choice by the view would give a
// game and its replay different steps. The view's part of a step is owed to the orders' walk.
enum { QUIET_NONE = 0, QUIET_STEP, QUIET_ORDERS, QUIET_BG, QUIET_TURRET, QUIET_SPRITE, QUIET_SPRITE_REST, QUIET_DONE };
void CellsQuietSteps(CUnit *const *ppUnits, int nUnits);
// How far a unit's step went there (CUnit::UpdatePrimaryQuiet's stages), with the image its
// sprite's update stopped at and whether inside that image's script, and the view's part
// owed: its circle's flash, and the update of its sprite's circle and bar images. The
// record is taken.
int CellsQuietStage(const CUnit *pUnit, CImage **ppImage, bool *pbScript, bool *pbFlash, bool *pbView);
// Whether the thread is making quiet steps.
inline bool CellsQuiet()
{
  return t_pCell != NULL && t_pCell->bQuiet;
}
// A turret's step within its base's quiet step, on the base's thread: its quiet part, with a
// record of its own for the walk. True when the whole of it was made, so the base's goes on.
bool CellsQuietTurret(CUnit *pTurret);

// The orders' walk's target searches, made ahead on the threads after the quiet steps: a unit
// whose order's handler is to run this frame (its step stopped before its order, or before
// its turret's) has its attack target looked for among the units as they stand then, before
// any whole step. CUnit::FindAttackTarget takes the answer in the walk: none is none, and a
// target is the unit's while the survey would still file it; otherwise it looks again. So a
// search sees the frame's start, as a quiet step does. False when no search was made.
bool CellsSearchTake(const CUnit *pUnit, CUnit **ppTarget);
// The orders' walk is over: a search made ahead and not taken is dropped.
void CellsSearchesEnd();

// The circle walk's detection searches made ahead. A cloaked or burrowed unit's turn at the
// walk asks, every thirtieth frame, which players' detectors are near it (DetectionUpdateHx):
// a search of the finder and nothing written. After the threads have said which units the
// walk owes a step (VisionHxCirclesOwed), they make that search for each unit due one whose
// sprite the walk will not write: the search reads the unit's own sprite's seen slots, which
// only its own turn writes, and the units near it, which the walk leaves alone. In the walk
// the unit takes the answer. ppUnits and pbOwed are the walk's list and what each is owed.
struct PlayerSet;
void CellsDetectAhead(CUnit *const *ppUnits, int nUnits, const unsigned char *pbOwed);
bool CellsDetectTake(const CUnit *pUnit, PlayerSet *pq);
void CellsDetectEnd();
void DetectionAheadHx(CUnit *pUnit, PlayerSet *pq);  // CUnitSearches.cpp: the search itself
// HYPERION_CELLS_CHECK: an answer made ahead compared where it is taken; bSame as it was.
void CellsCheckAhead(const char *pszWhat, const CUnit *pUnit, bool bSame);

// The orders' walk passing over the units whose whole step was quiet, without a read of their
// records, which the threads wrote: a bit for each place in the list CellsQuietSteps was given,
// set where the walk owes the unit anything, and a byte for each unit slot, set when a unit is
// made in it after the quiet steps (CellsUnitMade), whose record is then another unit's.
const unsigned long long *CellsQuietOwed();
const unsigned char *CellsSlotsMade();
void CellsUnitMade(int nSlot);
// A unit's place in that list, -1 when it has none.
int CellsQuietPlace(const CUnit *pUnit);

// HYPERION_CELLS_CHECK=1: pOther, read in pszWhere, is within a cell's reach of the unit stepping.
extern bool g_bCellsCheck;
void CellCheckRead(const CUnit *pOther, const char *pszWhere);
// With it: the circle walk's step of a unit the threads said was owed none, which must leave
// its sprite seen as it was (playervision.h, VisionHxCirclesOwed).
void CellCheckCircle(CUnit *pUnit);

#endif  // HX_CELLS_H
