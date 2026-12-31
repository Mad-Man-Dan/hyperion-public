// port_cells.cpp -- the movement walk in cells (h/cells.h).
#include "../../h/cells.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <mutex>
#include <vector>

#include "port_pathing.h"                // PathingChosenThisGame
#include "port_pathbatch.h"              // PathBatchCellJoin
#include "../loop/port_workers.h"        // PortWorkersFor
#include "../loop/port_clock.h"          // PortClockHarness
#include "../platform/port_settings.h"   // PortSettingString
#include "../platform/port_paths.h"      // PortCommandOptions
#include "../../h/CUnit.h"
#include "../../h/CFlingy.h"
#include "../../h/CSprite.h"
#include "../../h/CUnitBounds.h"         // FinderCellsSort, FinderLargeMost
#include "../../h/hxrules.h"             // HX_OPT_CELLS
#include "../../h/mask.h"                // MaskStampHxLowBegin
#include "../../h/playervision.h"        // VisionHxSprite
#include "../../h/poollimits.h"          // g_pools
#include "../../h/sai_Contours.h"        // contours_t
#include "../../h/sai_path.h"            // sai_path_recycle
#include "../../h/sai_PathCreate.h"      // ep_glob_t
#include "../../gen/globals117.h"

extern BYTE byte_6663EC;               // every unit's sight is stamped this frame
extern unsigned int oc_dwReplayFrame;  // the game's frame
extern unsigned int sgNetRandState_g;  // the game's generator's state
extern void *epGlob;
extern CUnit *gpImageUnit;
extern CUnit *gpImageTargeter;

thread_local CellScratch *t_pCell;
bool g_bCellsCheck = getenv("HYPERION_CELLS_CHECK") != NULL;

namespace {

const int CELL_SHIFT = 9;            // cells of 512 pixels
const int CELL_SIZE = 1 << CELL_SHIFT;
const int CELL_UNIT_MOST = 48;       // a cell unit's box, the finder's small layer
const int CELL_SPEED_MOST = 32 << 8; // and its speed, pixels a frame in 24.8
const int CELL_LARGE_MOST = 192;     // the widest unit of the large layer a cells' walk allows
const int CELL_REACH = 232;          // how far from its home cell a step reads (cells.md)

enum { OP_PATH_FREE, OP_ANIMATION, OP_ROW, OP_SIGHT, OP_PATH_WAIT, OP_PATH_STEP };

struct op_t {
  int nKind;
  int a, b;
  void *p;
  CUnit *pUnit;
  CUnit *pTargeter;  // an animation's: the image scripts' targeter as it was put off
};

struct row_t {
  CSprite *pSprite;
  int nOld;
};

// a unit's sight as its step left it: the stamp, worked out on the cell's thread
struct sight_t {
  int nPixelX, nPixelY, bAir, nRange;
  PlayerSet q;
};

// a thread's own: its scratch, the finder's lists, what its cells put off
struct own_t {
  CellScratch s;
  std::vector<CUnit *> list;
  int nBegin;
  int aOpen[16];
  int nOpen;
  std::vector<op_t> ops;
  std::vector<sight_t> sights;  // the ops' of OP_SIGHT with b set, by their a
  contours_t contours;
  std::vector<row_t> rows;  // the sprites the step moved, the unit's and its turret's, and their rows before
  std::vector<int> joined;  // the units of its cells that joined the tail, by their place in the walk
  unsigned nSteps, nToTail;
};

struct cell_t {
  int nFirst, nCount;  // its units in g_units
  own_t *pOwn;         // the thread that walked it, and its ops there
  int nOpsBegin, nOpsEnd;
};

std::mutex g_ownsLock;
std::vector<own_t *> g_owns;

std::vector<cell_t> g_cells;
std::vector<CUnit *> g_units;   // the cell units, by cell, each cell's in the walk's order
std::vector<int> g_unitAt;      // and each one's place in the walk
std::vector<int> g_cellAt;      // by place in the walk: the unit's home cell, -1 a tail unit
std::vector<int> g_cellOf;      // by unit slot: its home cell, -1 a tail unit
std::vector<BYTE> g_tail;       // by unit slot: a cell unit that joined the tail
std::vector<BYTE> g_sightOwed;  // by unit slot: it crossed a tile before it joined
std::vector<BYTE> g_tailFacing; // by unit slot: the facing its step began with, when it joined
int g_nCols, g_nRows;
int g_nColour = -1;             // the colour being walked
unsigned g_nWalkSeed;           // the game's generator's state as the walk began, for the cells' draws

const bool g_bLog = getenv("HYPERION_CELLS_LOG") != NULL;
unsigned g_nFrames, g_nCellUnits, g_nTailUnits, g_nJoined, g_nCheckMisses;
unsigned g_anJoinedAt[0x40];
// the tail's units that were no cell's: their states, and why (kind, turret, size, speed, state)
unsigned g_anTailAt[0x40], g_anTailWhy[5];
unsigned g_anTailType[256];  // and the types of those kept out by their state
double g_amsTailJoined, g_amsTailOther;
// the walk's parts, summed: the cells' places, the cells, the orderings, the rest put off, the tail
double g_amsPart[5];

struct PartClock {
  std::chrono::steady_clock::time_point t;
  PartClock() : t(std::chrono::steady_clock::now()) {}
  // the time since the last part, to nPart
  void To(int nPart) {
    const std::chrono::steady_clock::time_point now = std::chrono::steady_clock::now();
    g_amsPart[nPart] += std::chrono::duration<double, std::milli>(now - t).count();
    t = now;
  }
};

own_t *OwnHere()
{
  static thread_local own_t *t_pOwn;
  if (t_pOwn == NULL) {
    t_pOwn = new own_t();
    std::lock_guard<std::mutex> lock(g_ownsLock);
    g_owns.push_back(t_pOwn);
  }
  return t_pOwn;
}

inline own_t *OwnOf(CellScratch *p)
{
  return reinterpret_cast<own_t *>(p);  // the scratch is its first member
}

inline int SlotOf(const CUnit *pUnit)
{
  return static_cast<int>(pUnit - CUnit::Head());
}

inline int ColourOf(int nCell)
{
  return ((nCell % g_nCols) & 1) | (((nCell / g_nCols) & 1) << 1);
}

int CellAt(const CUnit *pUnit)
{
  int cx = PosS(pUnit->pSprite->wPosX) >> CELL_SHIFT, cy = PosS(pUnit->pSprite->wPosY) >> CELL_SHIFT;
  cx = cx < 0 ? 0 : cx >= g_nCols ? g_nCols - 1 : cx;
  cy = cy < 0 ? 0 : cy >= g_nRows ? g_nRows - 1 : cy;
  return cy * g_nCols + cx;
}

// A unit a cell may step: of the finder's small layer, slow enough to stay within a cell's
// reach, at a state the cells walk, and its turret, when it has one, at a turret's state.
bool CellUnit(const CUnit *pUnit)
{
  if (pUnit->pSprite == NULL || (gulUnitTypeFlags[pUnit->wType] & 0x10) != 0)
    return false;
  if (pUnit->subunit != NULL && pUnit->subunit->bPathState != 0x03)
    return false;
  const rect16_t &box = gUnitBoundBox[pUnit->wType];
  if (box.left + box.right > CELL_UNIT_MOST || box.top + box.bottom > CELL_UNIT_MOST)
    return false;
  const CFlingy *pFlingy = reinterpret_cast<const CFlingy *>(pUnit);
  if (pFlingy->lTopSpeed > CELL_SPEED_MOST || pFlingy->lCurrentSpeed > CELL_SPEED_MOST)
    return false;
  return CellStateWalked(pUnit->bPathState);
}

// The log's count of why a unit was no cell's.
void TailWhy(const CUnit *pUnit)
{
  ++g_anTailAt[pUnit->bPathState & 0x3F];
  const rect16_t &box = gUnitBoundBox[pUnit->wType];
  const CFlingy *pFlingy = reinterpret_cast<const CFlingy *>(pUnit);
  if (pUnit->pSprite == NULL || (gulUnitTypeFlags[pUnit->wType] & 0x10) != 0)
    ++g_anTailWhy[0];
  else if (pUnit->subunit != NULL && pUnit->subunit->bPathState != 0x03)
    ++g_anTailWhy[1];
  else if (box.left + box.right > CELL_UNIT_MOST || box.top + box.bottom > CELL_UNIT_MOST)
    ++g_anTailWhy[2];
  else if (pFlingy->lTopSpeed > CELL_SPEED_MOST || pFlingy->lCurrentSpeed > CELL_SPEED_MOST)
    ++g_anTailWhy[3];
  else {
    ++g_anTailWhy[4];
    ++g_anTailType[pUnit->wType & 0xFF];
  }
}

void CellRun(int nCell)
{
  cell_t &c = g_cells[nCell];
  own_t *pOwn = OwnHere();
  c.pOwn = pOwn;
  c.nOpsBegin = static_cast<int>(pOwn->ops.size());
  memset(&pOwn->s, 0, sizeof pOwn->s);
  pOwn->s.nCell = nCell;
  pOwn->nBegin = 0;
  pOwn->nOpen = 0;
  if (pOwn->list.size() < static_cast<size_t>(g_pools.units) + 16)
    pOwn->list.resize(static_cast<size_t>(g_pools.units) + 16);
  pOwn->contours = *static_cast<ep_glob_t *>(epGlob)->pContours;
  t_pCell = &pOwn->s;
  for (int i = c.nFirst; i < c.nFirst + c.nCount; ++i) {
    CUnit *pUnit = g_units[i];
    CellScratch &s = pOwn->s;
    s.pUnit = pUnit;
    s.nDraws = 0;
    s.bToTail = false;
    s.pImageTargeter = pUnit;
    s.pImageUnit = pUnit;
    pOwn->rows.clear();
    pUnit->UpdateMovement();
    ++pOwn->nSteps;
    for (const row_t &r : pOwn->rows)
      pOwn->ops.push_back({OP_ROW, r.nOld, 0, r.pSprite, pUnit, NULL});
    const int nSlot = SlotOf(pUnit);
    if (s.bToTail) {
      g_tail[nSlot] = 1;
      g_sightOwed[nSlot] = s.bUpdateLos != 0 && byte_6663EC == 0;
      pOwn->joined.push_back(g_unitAt[i]);
      ++pOwn->nToTail;
    }
  }
  t_pCell = NULL;
  c.nOpsEnd = static_cast<int>(pOwn->ops.size());
}

// HYPERION_CELLS_CHECK: the stamp a unit's step worked out against the one the walk's end
// would, where classic's order stamps it.
void SightCheck(CUnit *pUnit, const sight_t &s)
{
  static unsigned s_nChecked, s_nDiffer;
  sight_t now;
  const bool bStamps = UnitSightStampHx(pUnit, &now.nPixelX, &now.nPixelY, &now.bAir, &now.q, &now.nRange);
  const bool bSame = bStamps && now.nPixelX == s.nPixelX && now.nPixelY == s.nPixelY && now.bAir == s.bAir &&
                     now.nRange == s.nRange && now.q == s.q;
  ++s_nChecked;
  if (bSame && (s_nChecked & 0xFFFFF) != 0)
    return;
  if (!bSame && ++s_nDiffer > 64)
    return;
  if (FILE *f = fopen("hyperion_cells_check.log", "a")) {
    if (!bSame)
      fprintf(f, "frame %u: unit %d's sight differs at the walk's end: %d,%d air %d range %d, then %d,%d air %d "
              "range %d%s\n", oc_dwReplayFrame, SlotOf(pUnit), s.nPixelX, s.nPixelY, s.bAir, s.nRange, now.nPixelX,
              now.nPixelY, now.bAir, now.nRange, bStamps ? "" : " (none)");
    else
      fprintf(f, "%u sights checked at the walk's end, %u differ\n", s_nChecked, s_nDiffer);
    fclose(f);
  }
}

void CellOps(const cell_t &c)
{
  for (int i = c.nOpsBegin; i < c.nOpsEnd; ++i) {
    const op_t &op = c.pOwn->ops[i];
    switch (op.nKind) {
    case OP_PATH_FREE:
      sai_path_recycle(static_cast<sai_path *>(op.p));
      break;
    case OP_ANIMATION:
      gpImageTargeter = op.pTargeter;
      gpImageUnit = op.pUnit;
      static_cast<CSprite *>(op.p)->SetAnimation(static_cast<BYTE>(op.a), op.b);
      break;
    case OP_ROW:
      SpriteRowMove(static_cast<CSprite *>(op.p), op.a);
      break;
    case OP_SIGHT:
      if (op.b != 0) {
        const sight_t &s = c.pOwn->sights[op.a];
        if (g_bCellsCheck)
          SightCheck(op.pUnit, s);
        if (MaskStampHxBoth(s.nPixelX, s.nPixelY, s.bAir, s.q, s.nRange))
          break;
      }
      op.pUnit->sub_423260();
      break;
    case OP_PATH_WAIT:
      PathBatchCellJoin(op.p, op.a);
      break;
    case OP_PATH_STEP: {
      mpoint_t pt;
      pt.x = op.a;
      pt.y = op.b;
      op.pUnit->PathOneStep(pt, pt);
      break;
    }
    }
  }
}

void QuietLog(FILE *f);

void Log()
{
  if (FILE *f = fopen("hyperion_cells.log", "a")) {
    unsigned nSteps = 0, nToTail = 0;
    for (own_t *p : g_owns) {
      nSteps += p->nSteps;
      nToTail += p->nToTail;
      p->nSteps = p->nToTail = 0;
    }
    fprintf(f, "%u frames: %u cell units, %u tail units a frame; %u steps in cells, %u joined the tail; "
            "%u reads past a cell's reach\n", g_nFrames, g_nCellUnits / 240, g_nTailUnits / 240, nSteps, nToTail,
            g_nCheckMisses);
    fprintf(f, "  joined at state:");
    for (int i = 0; i < 0x40; ++i)
      if (g_anJoinedAt[i] != 0)
        fprintf(f, " %02X:%u", i, g_anJoinedAt[i]);
    fprintf(f, "\n  ms a frame: places %.2f, cells %.2f, orderings %.2f, put off %.2f, tail %.2f\n", g_amsPart[0] / 240,
            g_amsPart[1] / 240, g_amsPart[2] / 240, g_amsPart[3] / 240, g_amsPart[4] / 240);
    g_nCellUnits = g_nTailUnits = 0;
    fprintf(f, "  tail: joined %.2f ms, the rest %.2f ms; the rest by kind %u, turret %u, size %u, speed %u, state %u;"
            " at state:", g_amsTailJoined / 240, g_amsTailOther / 240, g_anTailWhy[0], g_anTailWhy[1], g_anTailWhy[2],
            g_anTailWhy[3], g_anTailWhy[4]);
    for (int i = 0; i < 0x40; ++i)
      if (g_anTailAt[i] != 0)
        fprintf(f, " %02X:%u", i, g_anTailAt[i]);
    fprintf(f, "\n  tail by state, the types with most:");
    for (int k = 0; k < 10; ++k) {
      int nMost = 0;
      for (int i = 1; i < 256; ++i)
        if (g_anTailType[i] > g_anTailType[nMost])
          nMost = i;
      if (g_anTailType[nMost] == 0)
        break;
      fprintf(f, " %d:%u", nMost, g_anTailType[nMost]);
      g_anTailType[nMost] = 0;
    }
    fprintf(f, "\n");
    QuietLog(f);
    fclose(f);
    memset(g_anJoinedAt, 0, sizeof g_anJoinedAt);
    memset(g_anTailAt, 0, sizeof g_anTailAt);
    memset(g_anTailWhy, 0, sizeof g_anTailWhy);
    memset(g_anTailType, 0, sizeof g_anTailType);
    g_amsTailJoined = g_amsTailOther = 0;
    memset(g_amsPart, 0, sizeof g_amsPart);
  }
}

}  // namespace

bool CellsChosenThisGame()
{
  // with Hyperion's pathing, in a game on this machine alone
  if (gbMultiPlayerMode != 0 || !PathingChosenThisGame())
    return false;
  // as asked: HYPERION_CELLS=1 or 0, else --pathing, where "cells" asks, and "lanes", which
  // is cells with lanes (port_pathing.h)
  const char *psz = getenv("HYPERION_CELLS");
  if (psz != NULL)
    return psz[0] == '1';
  const char *pszOption = PortCommandOptions()->szPathing;
  if (pszOption[0] != 0)
    return _stricmp(pszOption, "cells") == 0 || _stricmp(pszOption, "lanes") == 0;
  // unasked: the "cells" setting, on or off; without it a game past classic's limits, more
  // than eight players or a map past 256 tiles a side, which is where one thread's walk falls
  // behind. A run under the replay harness says what it plays, and is not given cells unasked.
  char sz[16];
  if (PortSettingString("hyperion", "cells", sz, sizeof sz)) {
    if (_stricmp(sz, "on") == 0)
      return true;
    if (_stricmp(sz, "off") == 0)
      return false;
  }
  return !PortClockHarness() && HxLimits();
}

bool CellsGame()
{
  return g_hxRulesGame && (g_hxRuleOptions & HX_OPT_CELLS) != 0;
}

void CellsWalk(CUnit *const *ppWalk, int nWalk)
{
  PartClock clock;
  g_nWalkSeed = sgNetRandState_g;
  g_nCols = (gwMapPixWidth + CELL_SIZE - 1) >> CELL_SHIFT;
  g_nRows = (gwMapPixHeight + CELL_SIZE - 1) >> CELL_SHIFT;
  const int nCells = g_nCols * g_nRows;
  if (g_cellOf.size() < static_cast<size_t>(g_pools.units)) {
    g_cellOf.assign(g_pools.units, -1);
    g_tail.assign(g_pools.units, 0);
    g_sightOwed.assign(g_pools.units, 0);
    g_tailFacing.assign(g_pools.units, 0);
  }
  g_cells.assign(nCells, cell_t());
  for (own_t *p : g_owns) {
    p->ops.clear();
    p->sights.clear();
    p->joined.clear();
  }

  // each unit's home cell; none when a unit of the large layer is too wide for the reach
  const bool bCells = FinderLargeMost() <= CELL_LARGE_MOST && nCells >= 4;
  // (each unit's is its own, so the threads find them a stretch of the list each, and count
  // the stretch's units in each cell and list its tail units)
  enum { PLACES_STRETCH = 4096 };
  const int nStretches = (nWalk + PLACES_STRETCH - 1) / PLACES_STRETCH;
  static std::vector<std::vector<int> > s_counts, s_tails;
  if (s_counts.size() < static_cast<size_t>(nStretches)) {
    s_counts.resize(nStretches);
    s_tails.resize(nStretches);
  }
  g_cellAt.resize(nWalk);
  PortWorkersFor(nStretches, [=](int k) {
    std::vector<int> &counts = s_counts[k];
    std::vector<int> &tails = s_tails[k];
    counts.assign(nCells, 0);
    tails.clear();
    const int nEnd = (std::min)(nWalk, (k + 1) * PLACES_STRETCH);
    for (int i = k * PLACES_STRETCH; i < nEnd; ++i) {
      const int nCell = bCells && CellUnit(ppWalk[i]) ? CellAt(ppWalk[i]) : -1;
      g_cellOf[SlotOf(ppWalk[i])] = nCell;
      g_cellAt[i] = nCell;
      if (nCell >= 0)
        ++counts[nCell];
      else
        tails.push_back(i);
    }
  });
  // each cell's units lie together in the walk's order: a stretch's units of a cell after
  // those of the stretches before it, so each stretch's count becomes its first place there
  int nCellUnits = 0;
  for (int c = 0; c < nCells; ++c) {
    g_cells[c].nFirst = nCellUnits;
    for (int k = 0; k < nStretches; ++k) {
      const int nHere = s_counts[k][c];
      s_counts[k][c] = nCellUnits;
      nCellUnits += nHere;
    }
    g_cells[c].nCount = nCellUnits - g_cells[c].nFirst;
  }
  g_units.resize(nCellUnits);
  g_unitAt.resize(nCellUnits);
  PortWorkersFor(nStretches, [=](int k) {
    int *pAt = s_counts[k].data();
    const int nEnd = (std::min)(nWalk, (k + 1) * PLACES_STRETCH);
    for (int i = k * PLACES_STRETCH; i < nEnd; ++i) {
      const int nCell = g_cellAt[i];
      if (nCell >= 0) {
        const int j = pAt[nCell]++;
        g_units[j] = ppWalk[i];
        g_unitAt[j] = i;
      }
    }
  });

  // the cells, a colour at a time, the cells of one colour on every thread: the fullest
  // first, each thread taking the next there is, so the threads end together
  static std::vector<int> s_colour[4], s_run;
  for (std::vector<int> &v : s_colour)
    v.clear();
  for (int k = 0; k < nCells; ++k)
    if (g_cells[k].nCount != 0)
      s_colour[ColourOf(k)].push_back(k);
  clock.To(0);
  for (int c = 0; c < 4; ++c) {
    if (s_colour[c].empty())
      continue;
    s_run = s_colour[c];
    std::sort(s_run.begin(), s_run.end(), [](int a, int b) {
      return g_cells[a].nCount != g_cells[b].nCount ? g_cells[a].nCount > g_cells[b].nCount : a < b;
    });
    g_nColour = c;
    const int n = static_cast<int>(s_run.size());
    std::atomic<int> next(0);
    PortWorkersFor((std::min)(PortWorkersCount(), n), [&next, n](int) {
      for (int i; (i = next.fetch_add(1, std::memory_order_relaxed)) < n;)
        CellRun(s_run[i]);
    });
  }
  g_nColour = -1;
  clock.To(1);

  // what they put off, in their order: the orderings first, which the rest may search
  if (nCellUnits != 0) {
    PortWorkersFor(2, [](int bY) { FinderCellsSort(bY); });
    clock.To(2);
    // the sight among them is kept as it comes and made at the end on every thread (mask.h)
    MaskStampHxLowBegin();
    for (int c = 0; c < 4; ++c)
      for (int k : s_colour[c])
        CellOps(g_cells[k]);
    MaskStampHxLowEnd();
    clock.To(3);
  }

  // the tail, in the walk's order: the units no cell took, as the stretches listed them, and
  // those of the cells that joined it
  static std::vector<int> s_tail;
  s_tail.clear();
  for (int k = 0; k < nStretches; ++k)
    s_tail.insert(s_tail.end(), s_tails[k].begin(), s_tails[k].end());
  const size_t nNoCell = s_tail.size();
  for (own_t *p : g_owns)
    s_tail.insert(s_tail.end(), p->joined.begin(), p->joined.end());
  const size_t nTailUnits = s_tail.size();
  if (nTailUnits != nNoCell) {
    std::sort(s_tail.begin() + nNoCell, s_tail.end());
    std::inplace_merge(s_tail.begin(), s_tail.begin() + nNoCell, s_tail.end());
  }
  int nTail = 0;
  for (size_t t = 0; t < nTailUnits; ++t) {
    CUnit *pUnit = ppWalk[s_tail[t]];
    const int nSlot = SlotOf(pUnit);
    std::chrono::steady_clock::time_point t0;
    const bool bJoined = g_cellOf[nSlot] >= 0;
    if (g_bLog) {
      if (bJoined)
        ++g_anJoinedAt[pUnit->bPathState & 0x3F];
      else
        TailWhy(pUnit);
      t0 = std::chrono::steady_clock::now();
    }
    gpImageTargeter = pUnit;
    gpImageUnit = pUnit;
    pUnit->UpdateMovement();
    if (g_bLog)
      (bJoined ? g_amsTailJoined : g_amsTailOther) +=
          std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count();
    g_sightOwed[nSlot] = 0;
    ++nTail;
  }
  for (size_t t = 0; t < nTailUnits; ++t)
    g_tail[SlotOf(ppWalk[s_tail[t]])] = 0;
  PortWorkersFor(nStretches, [=](int k) {
    const int nEnd = (std::min)(nWalk, (k + 1) * PLACES_STRETCH);
    for (int i = k * PLACES_STRETCH; i < nEnd; ++i)
      g_cellOf[SlotOf(ppWalk[i])] = -1;
  });
  clock.To(4);
  if (g_bLog) {
    g_nCellUnits += nCellUnits;
    g_nTailUnits += nTail;
    if (++g_nFrames % 240 == 0)
      Log();
  }
}

// The quiet steps' records, by slot: the stage each unit's step stopped before, and where in
// its sprite's update.
namespace {
struct quiet_t {
  CImage *pImage;
  BYTE nStage;
  BYTE bGeneration;    // the unit's: another unit made in its slot has no record
  bool bScript;
  bool bFlash, bView;  // the view's part, owed
};
std::vector<quiet_t> g_quiet;
unsigned g_anQuietStage[QUIET_DONE + 1];
// For the orders' walk (cells.h): by a unit's place in the quiet steps' list, a bit where the
// walk owes it anything; by slot, that place, and whether a unit was made there since.
std::vector<unsigned long long> g_quietOwed;
std::vector<int> g_quietPlace;
std::vector<unsigned char> g_slotMade;

// The detection searches made ahead, by the unit's slot: of this walk when the stamp is its.
struct detect_t {
  PlayerSet q;
  unsigned nStamp;
  BYTE bGeneration;
};
std::vector<detect_t> g_detect;
unsigned g_nDetectStamp;
bool g_bDetectOpen;  // the circle walk is on

// A thread's scratch for a search made outside any cell: its own lists, and no cell's reach.
own_t *OwnForSearch()
{
  own_t *pOwn = OwnHere();
  memset(&pOwn->s, 0, sizeof pOwn->s);
  pOwn->s.nCell = -1;
  pOwn->s.bSearch = true;
  pOwn->nBegin = 0;
  pOwn->nOpen = 0;
  if (pOwn->list.size() < static_cast<size_t>(g_pools.units) + 16)
    pOwn->list.resize(static_cast<size_t>(g_pools.units) + 16);
  return pOwn;
}

// The searches made ahead, by the searcher's slot: of this walk when the stamp is its.
struct search_t {
  CUnit *pTarget;
  unsigned nStamp;
  BYTE bGeneration;  // the searcher's, so another unit made in its slot takes none
};
std::vector<search_t> g_search;
unsigned g_nSearchStamp;
bool g_bSearchOpen;  // the orders' walk is on
unsigned g_nSearchesMade, g_nSearchesTaken;
}  // namespace

void CellsQuietSteps(CUnit *const *ppUnits, int nUnits)
{
  if (g_quiet.size() < static_cast<size_t>(g_pools.units))
    g_quiet.resize(g_pools.units);
  // a unit made after this has no record: its step is whole
  memset(g_quiet.data(), 0, g_quiet.size() * sizeof(quiet_t));
  enum { QUIET_STRETCH = 512 };
  if (g_slotMade.size() < static_cast<size_t>(g_pools.units)) {
    g_slotMade.resize(g_pools.units);
    g_quietPlace.resize(g_pools.units);
  }
  memset(g_slotMade.data(), 0, g_slotMade.size());
  g_quietOwed.assign(static_cast<size_t>((nUnits + QUIET_STRETCH - 1) / QUIET_STRETCH) * (QUIET_STRETCH / 64), 0);
  PortWorkersFor((nUnits + QUIET_STRETCH - 1) / QUIET_STRETCH, [=](int k) {
    unsigned long long aOwed[QUIET_STRETCH / 64] = {};
    own_t *pOwn = OwnHere();
    const size_t nOps = pOwn->ops.size();
    memset(&pOwn->s, 0, sizeof pOwn->s);
    pOwn->s.nCell = -1;
    pOwn->s.bQuiet = true;
    t_pCell = &pOwn->s;
    const int nEnd = (std::min)(nUnits, (k + 1) * QUIET_STRETCH);
    for (int i = k * QUIET_STRETCH; i < nEnd; ++i) {
      CUnit *pUnit = ppUnits[i];
      CellScratch &s = pOwn->s;
      s.pUnit = pUnit;
      s.nDraws = 0;
      s.pImageTargeter = pUnit;
      s.pImageUnit = pUnit;
      quiet_t &q = g_quiet[SlotOf(pUnit)];
      q.bGeneration = pUnit->bIdGeneration;
      q.nStage = static_cast<BYTE>(pUnit->UpdatePrimaryQuiet(&q.pImage, &q.bScript, &q.bFlash, &q.bView));
      g_quietPlace[SlotOf(pUnit)] = i;
      if (q.nStage != QUIET_DONE || q.bFlash || q.bView)
        aOwed[(i - k * QUIET_STRETCH) >> 6] |= 1ull << (i & 63);
    }
    memcpy(&g_quietOwed[static_cast<size_t>(k) * (QUIET_STRETCH / 64)], aOwed, sizeof aOwed);
    t_pCell = NULL;
    // nothing a quiet step does is put off; an op here is a step that was not quiet
    if (pOwn->ops.size() != nOps) {
      static std::atomic<int> s_nLogged(0);
      if (s_nLogged.fetch_add(1) < 20)
        if (FILE *f = fopen("hyperion_cells_check.log", "a")) {
          fprintf(f, "frame %u: a quiet step put off %d ops, the first of kind %d\n", oc_dwReplayFrame,
                  static_cast<int>(pOwn->ops.size() - nOps), pOwn->ops[nOps].nKind);
          fclose(f);
        }
      pOwn->ops.resize(nOps);
    }
  });
  if (g_bLog)
    for (int i = 0; i < nUnits; ++i)
      ++g_anQuietStage[g_quiet[SlotOf(ppUnits[i])].nStage];

  // the target searches of the steps that stopped before their order, and of their turrets:
  // nothing is written now but each thread's own lists and the searchers' records
  if (g_search.size() < static_cast<size_t>(g_pools.units))
    g_search.resize(g_pools.units);
  if (++g_nSearchStamp == 0) {
    memset(g_search.data(), 0, g_search.size() * sizeof(search_t));
    g_nSearchStamp = 1;
  }
  const unsigned nStamp = g_nSearchStamp;
  std::atomic<unsigned> nMade(0);
  PortWorkersFor((nUnits + QUIET_STRETCH - 1) / QUIET_STRETCH, [=, &nMade](int k) {
    own_t *pOwn = OwnHere();
    memset(&pOwn->s, 0, sizeof pOwn->s);
    pOwn->s.nCell = -1;
    pOwn->s.bSearch = true;
    t_pCell = &pOwn->s;
    unsigned n = 0;
    const int nEnd = (std::min)(nUnits, (k + 1) * QUIET_STRETCH);
    for (int i = k * QUIET_STRETCH; i < nEnd; ++i) {
      CUnit *pUnit = ppUnits[i];
      const int nStage = g_quiet[SlotOf(pUnit)].nStage;
      if (nStage < QUIET_ORDERS || nStage > QUIET_TURRET)
        continue;
      // the unit when its step stopped before its order; its turret when the turret's own
      // did, or when the turret's is still whole
      CUnit *pTurret = pUnit->subunit != NULL && !(gulUnitTypeFlags[pUnit->wType] & 0x10) ? pUnit->subunit : NULL;
      if (pTurret != NULL && nStage == QUIET_TURRET && g_quiet[SlotOf(pTurret)].nStage != QUIET_ORDERS)
        pTurret = NULL;
      CUnit *apSearch[2] = {nStage == QUIET_ORDERS ? pUnit : NULL, pTurret};
      for (CUnit *pSearch : apSearch) {
        if (pSearch == NULL || !pSearch->SearchesAhead())
          continue;
        pOwn->s.pUnit = pSearch;
        search_t &r = g_search[SlotOf(pSearch)];
        r.pTarget = pSearch->FindAttackTarget();
        r.bGeneration = pSearch->bIdGeneration;
        r.nStamp = nStamp;
        ++n;
      }
    }
    t_pCell = NULL;
    nMade.fetch_add(n, std::memory_order_relaxed);
  });
  g_nSearchesMade += nMade.load();
  g_bSearchOpen = true;
}

void CellsSearchesEnd()
{
  g_bSearchOpen = false;
}

const unsigned long long *CellsQuietOwed()
{
  return g_quietOwed.data();
}

const unsigned char *CellsSlotsMade()
{
  return g_slotMade.data();
}

void CellsUnitMade(int nSlot)
{
  if (static_cast<size_t>(nSlot) < g_slotMade.size())
    g_slotMade[nSlot] = 1;
}

int CellsQuietPlace(const CUnit *pUnit)
{
  const size_t nSlot = static_cast<size_t>(SlotOf(pUnit));
  return nSlot < g_quietPlace.size() ? g_quietPlace[nSlot] : -1;
}

void CellsDetectAhead(CUnit *const *ppUnits, int nUnits, const unsigned char *pbOwed)
{
  if (!g_hxPlayers || PortWorkersCount() <= 1)
    return;
  if (g_detect.size() < static_cast<size_t>(g_pools.units))
    g_detect.resize(g_pools.units);
  if (++g_nDetectStamp == 0) {
    for (detect_t &d : g_detect)
      d.nStamp = 0;
    g_nDetectStamp = 1;
  }
  const unsigned nStamp = g_nDetectStamp;
  // cloaked units stand together, so short stretches
  const int DETECT_STRETCH = 256;
  PortWorkersFor((nUnits + DETECT_STRETCH - 1) / DETECT_STRETCH, [=](int k) {
    own_t *pOwn = NULL;
    const int nEnd = (std::min)(nUnits, (k + 1) * DETECT_STRETCH);
    for (int i = k * DETECT_STRETCH; i < nEnd; ++i) {
      // owed its count and no step of its sprite, and the count at its end
      if (pbOwed[i] != 2 || ppUnits[i]->bUnion91 != 0)
        continue;
      CUnit *pUnit = ppUnits[i];
      if (pOwn == NULL) {
        pOwn = OwnForSearch();
        t_pCell = &pOwn->s;
      }
      pOwn->s.pUnit = pUnit;
      detect_t &d = g_detect[SlotOf(pUnit)];
      DetectionAheadHx(pUnit, &d.q);
      d.bGeneration = pUnit->bIdGeneration;
      d.nStamp = nStamp;
    }
    t_pCell = NULL;
  });
  g_bDetectOpen = true;
}

void CellsDetectEnd()
{
  g_bDetectOpen = false;
}

bool CellsDetectTake(const CUnit *pUnit, PlayerSet *pq)
{
  if (!g_bDetectOpen)
    return false;
  const size_t nSlot = static_cast<size_t>(SlotOf(pUnit));
  if (nSlot >= g_detect.size() || g_detect[nSlot].nStamp != g_nDetectStamp ||
      g_detect[nSlot].bGeneration != pUnit->bIdGeneration)
    return false;
  g_detect[nSlot].nStamp = 0;  // one search a walk
  *pq = g_detect[nSlot].q;
  return true;
}

void CellsCheckAhead(const char *pszWhat, const CUnit *pUnit, bool bSame)
{
  static unsigned s_nChecked, s_nDiffer;
  ++s_nChecked;
  if (bSame && (s_nChecked & 0xFFFF) != 0)
    return;
  if (!bSame && ++s_nDiffer > 64)
    return;
  if (FILE *f = fopen("hyperion_cells_check.log", "a")) {
    if (!bSame)
      fprintf(f, "frame %u: unit %d's %s made ahead differs from the walk's\n", oc_dwReplayFrame, SlotOf(pUnit),
              pszWhat);
    else
      fprintf(f, "%u answers made ahead checked in the walk, %u differ\n", s_nChecked, s_nDiffer);
    fclose(f);
  }
}

bool CellsSearchTake(const CUnit *pUnit, CUnit **ppTarget)
{
  if (!g_bSearchOpen)
    return false;
  const size_t nSlot = static_cast<size_t>(SlotOf(pUnit));
  if (nSlot >= g_search.size() || g_search[nSlot].nStamp != g_nSearchStamp ||
      g_search[nSlot].bGeneration != pUnit->bIdGeneration)
    return false;
  g_search[nSlot].nStamp = 0;  // one search a walk
  *ppTarget = g_search[nSlot].pTarget;
  ++g_nSearchesTaken;
  return true;
}

namespace {
void QuietLog(FILE *f)
{
  fprintf(f, "  quiet steps a frame, by the stage they stopped before: none %u, step %u, orders %u, background %u, "
          "turret %u, sprite %u, done %u\n", g_anQuietStage[QUIET_NONE] / 240, g_anQuietStage[QUIET_STEP] / 240,
          g_anQuietStage[QUIET_ORDERS] / 240, g_anQuietStage[QUIET_BG] / 240, g_anQuietStage[QUIET_TURRET] / 240,
          g_anQuietStage[QUIET_SPRITE_REST] / 240, g_anQuietStage[QUIET_DONE] / 240);
  memset(g_anQuietStage, 0, sizeof g_anQuietStage);
  fprintf(f, "  target searches a frame: %u made ahead, %u taken\n", g_nSearchesMade / 240, g_nSearchesTaken / 240);
  g_nSearchesMade = g_nSearchesTaken = 0;
}
}  // namespace

void CellCheckCircle(CUnit *pUnit)
{
  if (pUnit->pSprite == NULL)
    return;
  const BYTE bWas = pUnit->pSprite->bVisibilityFlags;
  const PlayerSet qWas = VisionHxSprite(pUnit->pSprite);
  pUnit->CircleUpdate();
  if (pUnit->pSprite->bVisibilityFlags == bWas && VisionHxSprite(pUnit->pSprite) == qWas)
    return;
  static unsigned s_nLogged;
  if (s_nLogged++ < 64)
    if (FILE *f = fopen("hyperion_cells_check.log", "a")) {
      fprintf(f, "circle walk: unit %d was owed no step and its sprite's seen byte went %02X to %02X\n",
              SlotOf(pUnit), bWas, pUnit->pSprite->bVisibilityFlags);
      fclose(f);
    }
}

bool CellsQuietTurret(CUnit *pTurret)
{
  CellScratch &s = *t_pCell;
  CUnit *const pBase = s.pImageUnit;
  s.pImageUnit = pTurret;
  quiet_t &q = g_quiet[SlotOf(pTurret)];
  q.bGeneration = pTurret->bIdGeneration;
  q.nStage = static_cast<BYTE>(pTurret->UpdatePrimaryQuiet(&q.pImage, &q.bScript, &q.bFlash, &q.bView));
  s.pImageUnit = pBase;
  return q.nStage == QUIET_DONE && !q.bFlash && !q.bView;
}

int CellsQuietStage(const CUnit *pUnit, CImage **ppImage, bool *pbScript, bool *pbFlash, bool *pbView)
{
  const size_t nSlot = static_cast<size_t>(SlotOf(pUnit));
  *pbFlash = *pbView = false;
  if (nSlot >= g_quiet.size())
    return QUIET_NONE;
  quiet_t &q = g_quiet[nSlot];
  if (q.bGeneration != pUnit->bIdGeneration)
    q.nStage = QUIET_NONE, q.bFlash = q.bView = false;
  const int nStage = q.nStage;
  *ppImage = q.pImage;
  *pbScript = q.bScript;
  *pbFlash = q.bFlash;
  *pbView = q.bView;
  q.nStage = QUIET_NONE;
  q.bFlash = q.bView = false;
  return nStage;
}

void CellToTail()
{
  t_pCell->bToTail = true;
}

bool CellSightOwed(const CUnit *pUnit)
{
  const size_t nSlot = static_cast<size_t>(SlotOf(pUnit));
  return nSlot < g_sightOwed.size() && g_sightOwed[nSlot] != 0;
}

bool CellStopped()
{
  return t_pCell->bToTail;
}

void CellTailFacing(const CUnit *pUnit, int nFacing)
{
  g_tailFacing[SlotOf(pUnit)] = static_cast<BYTE>(nFacing);
}

int CellFacingOwed(const CUnit *pUnit, int nNow)
{
  const size_t nSlot = static_cast<size_t>(SlotOf(pUnit));
  return nSlot < g_tail.size() && g_tail[nSlot] != 0 ? g_tailFacing[nSlot] : nNow;
}

void CellSight(CUnit *pUnit)
{
  own_t *pOwn = OwnOf(t_pCell);
  // In a game with slots past 7 the stamp is worked out here, on the cell's thread: it is of
  // the unit's own records, its owner's sight and its type's, and the unit's step is the last
  // thing to write them before the walk's end, where the stamp is kept in the walk's order.
  // At the walk's end the unit's records are another thread's, and 85,000 units' were 2 ms.
  if (g_hxPlayers) {
    sight_t s;
    if (!UnitSightStampHx(pUnit, &s.nPixelX, &s.nPixelY, &s.bAir, &s.q, &s.nRange))
      return;
    pOwn->ops.push_back({OP_SIGHT, static_cast<int>(pOwn->sights.size()), 1, NULL, pUnit, NULL});
    pOwn->sights.push_back(s);
    return;
  }
  pOwn->ops.push_back({OP_SIGHT, 0, 0, NULL, pUnit, NULL});
}

contours_t *CellContours(contours_t *pGame)
{
  return t_pCell != NULL ? &OwnOf(t_pCell)->contours : pGame;
}

bool CellMayReadBox(int nLeft, int nTop, int nRight, int nBottom)
{
  // a unit of another cell stands within its box and a step of that cell
  const int nReach = CELL_UNIT_MOST + (CELL_SPEED_MOST >> 8);
  int cx0 = (nLeft - nReach) >> CELL_SHIFT, cx1 = (nRight + nReach) >> CELL_SHIFT;
  int cy0 = (nTop - nReach) >> CELL_SHIFT, cy1 = (nBottom + nReach) >> CELL_SHIFT;
  cx0 = cx0 < 0 ? 0 : cx0;
  cy0 = cy0 < 0 ? 0 : cy0;
  cx1 = cx1 >= g_nCols ? g_nCols - 1 : cx1;
  cy1 = cy1 >= g_nRows ? g_nRows - 1 : cy1;
  for (int cy = cy0; cy <= cy1; ++cy)
    for (int cx = cx0; cx <= cx1; ++cx) {
      const int nCell = cy * g_nCols + cx;
      if (nCell != t_pCell->nCell && ColourOf(nCell) == g_nColour)
        return false;
    }
  return true;
}

bool CellMayRead(const CUnit *pOther)
{
  const size_t nSlot = static_cast<size_t>(SlotOf(pOther));
  if (nSlot >= g_cellOf.size())
    return true;
  const int nCell = g_cellOf[nSlot];
  return nCell < 0 || nCell == t_pCell->nCell || ColourOf(nCell) != g_nColour;
}

void CellCheckRead(const CUnit *pOther, const char *pszWhere)
{
  if (pOther == NULL || t_pCell == NULL)
    return;
  // within the reach of the home cell, and no unit of another cell of this colour
  const int nCell = t_pCell->nCell;
  const int x0 = (nCell % g_nCols) << CELL_SHIFT, y0 = (nCell / g_nCols) << CELL_SHIFT;
  const int x = PosS(pOther->pSprite->wPosX), y = PosS(pOther->pSprite->wPosY);
  const bool bNear = x >= x0 - CELL_REACH && x < x0 + CELL_SIZE + CELL_REACH && y >= y0 - CELL_REACH &&
                     y < y0 + CELL_SIZE + CELL_REACH;
  if ((bNear || t_pCell->bFarRead) && CellMayRead(pOther))
    return;
  static std::mutex s_lock;
  std::lock_guard<std::mutex> lock(s_lock);
  if (++g_nCheckMisses <= 200)
    if (FILE *f = fopen("hyperion_cells_check.log", "a")) {
      fprintf(f, "frame %u, %s: unit %d of cell %d (colour %d) read unit %d at %d,%d of cell %d\n", oc_dwReplayFrame,
              pszWhere, SlotOf(t_pCell->pUnit), nCell, g_nColour, SlotOf(pOther), x, y,
              g_cellOf[SlotOf(pOther)]);
      fclose(f);
    }
}

void CellPathWaits(void *pList, int nItem)
{
  OwnOf(t_pCell)->ops.push_back({OP_PATH_WAIT, nItem, 0, pList, t_pCell->pUnit, NULL});
}

void CellPathFree(sai_path *pPath)
{
  own_t *pOwn = OwnOf(t_pCell);
  pOwn->ops.push_back({OP_PATH_FREE, 0, 0, pPath, t_pCell->pUnit, NULL});
}

void CellPathStep(int nX, int nY)
{
  OwnOf(t_pCell)->ops.push_back({OP_PATH_STEP, nX, nY, NULL, t_pCell->pUnit, NULL});
}

void CellAnimation(CSprite *pSprite, int bAnim, int bForce)
{
  own_t *pOwn = OwnOf(t_pCell);
  pOwn->ops.push_back({OP_ANIMATION, bAnim, bForce, pSprite, t_pCell->pImageUnit, t_pCell->pImageTargeter});
}

void CellSpriteRow(CSprite *pSprite, int nOldRow)
{
  // the row the sprite was in as its unit's step began: it may cross more than one
  own_t *pOwn = OwnOf(t_pCell);
  for (const row_t &r : pOwn->rows)
    if (r.pSprite == pSprite)
      return;
  pOwn->rows.push_back({pSprite, nOldRow});
}

int CellRand(int nTag)
{
  // the unit's own draw: the game's generator's state as the walk began (a replay and a save
  // bring it back, where a loaded game's seed is a new one), the frame, the unit's slot and the
  // draw's count, mixed (splitmix64's finalizer); 15 bits, as the game's generator gives
  CellScratch &s = *t_pCell;
  unsigned long long x = (static_cast<unsigned long long>(g_nWalkSeed) << 32) ^
                         (static_cast<unsigned long long>(oc_dwReplayFrame) * 0x9E3779B97F4A7C15ull) ^
                         (static_cast<unsigned long long>(SlotOf(s.pUnit)) << 20) ^ (s.nDraws++ * 0xD1B54A32D192ED03ull) ^
                         static_cast<unsigned>(nTag);
  x ^= x >> 30;
  x *= 0xBF58476D1CE4E5B9ull;
  x ^= x >> 27;
  x *= 0x94D049BB133111EBull;
  x ^= x >> 31;
  return static_cast<int>((x >> 16) & 0x7FFF);
}

CUnit **CellListOpen()
{
  own_t *pOwn = OwnOf(t_pCell);
  pOwn->aOpen[pOwn->nOpen++] = pOwn->nBegin;
  return pOwn->list.data() + pOwn->nBegin;
}

void CellListClose(CUnit **ppEnd)
{
  own_t *pOwn = OwnOf(t_pCell);
  *ppEnd = NULL;
  pOwn->nBegin = static_cast<int>(ppEnd + 1 - pOwn->list.data());
}

void CellListPop()
{
  own_t *pOwn = OwnOf(t_pCell);
  pOwn->nBegin = pOwn->aOpen[--pOwn->nOpen];
}
