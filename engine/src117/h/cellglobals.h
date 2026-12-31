// cellglobals.h -- the movement step's globals as a cell's walk sees them (cells.h).
//
// Include after the globals' own declarations: each name below then reads the thread's scratch
// while it walks a cell and the game's global otherwise. They are the step's working values,
// set and read within one unit's step. A build of the payload keeps the game's own.
#ifndef HX_CELLGLOBALS_H
#define HX_CELLGLOBALS_H

#include "cells.h"

#ifndef OC_DLL_MODE
#define sgwStagedX_g HX_CELL(wStagedX, sgwStagedX_g)
#define sgwStagedY_g HX_CELL(wStagedY, sgwStagedY_g)
#define sgwOldX_g HX_CELL(wOldX, sgwOldX_g)
#define sgwOldY_g HX_CELL(wOldY, sgwOldY_g)
#define sgnStagedDX_g HX_CELL(nStagedDX, sgnStagedDX_g)
#define sgnStagedDY_g HX_CELL(nStagedDY, sgnStagedDY_g)
#define sgnStagedSpeed_g HX_CELL(nStagedSpeed, sgnStagedSpeed_g)
#define sgbOldMoveFlags HX_CELL(bOldMoveFlags, sgbOldMoveFlags)
#define sgbStagedMoveFlags_g HX_CELL(bStagedMoveFlags, sgbStagedMoveFlags_g)
#define sgbMoving_g HX_CELL(bMoving, sgbMoving_g)
#define sgbStopping_g HX_CELL(bStopping, sgbStopping_g)
#define sgpResolveCollisionUnit_g HX_CELL(pResolve, sgpResolveCollisionUnit_g)
#define dword_69B578 HX_CELL(dwMovers, dword_69B578)
#define sgbUpdateLos_g HX_CELL(bUpdateLos, sgbUpdateLos_g)
#define gpImageUnit HX_CELL(pImageUnit, gpImageUnit)
#define gpImageTargeter HX_CELL(pImageTargeter, gpImageTargeter)
#endif

#endif  // HX_CELLGLOBALS_H
