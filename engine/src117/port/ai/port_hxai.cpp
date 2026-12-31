// port_hxai.cpp -- Hyperion AI's seats: their observations, think jobs and commands
// (port_hxai.h). The world and the observations are port_hxai_world.cpp's, a seat's mind
// port_hxai_think.cpp's.
//
// Every few frames the seats due are observed (on the pool, reading the game while its thread
// waits), their last placements answered on the game's thread, and their thoughts posted to the
// pool. A thought's commands are given a fixed number of frames later, the seats in slot order,
// so the game is the same at any number of threads.
#include <windows.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <algorithm>
#include <functional>
#include <list>
#include <map>
#include <vector>

#include "port_hxai.h"
#include "port_hxai_seat.h"
#include "../gameplay/port_ai.h"     // AiProfileOf
#include "../loop/port_workers.h"   // PortWorkersFor, PortWorkersPost, PortWorkersJoin
#include "../platform/port_log.h"   // PortLogger
#include "../../h/hxseat.h"         // g_hxSeat, SeatSource
#include "../../h/mask.h"           // MaskStampHxBeforeRead
#include "../../h/CUnit.h"
#include "../../h/CSprite.h"
#include "../../h/pos.h"            // PosU
#include "../../h/net_cmds.h"       // PlayerData
#include "../../h/net_mgr.h"        // net_process_game_turn
#include "../../h/net_rand.h"       // set_rand_enabled
#include "../../gen/globals117.h"
#include "../platform/port_globals117.h"  // oc_dwReplayFrame

extern BYTE gbInPacketProcess;  // 0x672984 (net_mgr.cpp)

namespace {

const unsigned kThinkEvery = 8;  // the frames between a seat's observations
const unsigned kReact = 4;       // the frames from an observation to its commands
const int kApm = 600;            // the actions a minute a seat may take, a fast player's
const unsigned kReportEvery = 24 * 60;  // the frames between a seat's lines in its log

struct Seat {
  int nSlot = 0;
  hxai::Obs obs;
  hxai::Mind *pMind = NULL;
  hxai::Thought thought;
  std::vector<hxai::PlaceAsk> asks;  // the last thought's, answered at the next observation
  bool bFlying = false;              // a thought of its is in flight
  int nLoggedStyle = -1;
  unsigned nReported = 0;
  long long qThinkTicks = 0, qThinkMax = 0;  // its thoughts' time, for the log
  int nThoughts = 0;
};

// The thoughts posted at one frame, and the frame their commands are given at.
struct Flight {
  unsigned nDue;
  std::vector<int> seats;  // indices into g_seats, in slot order
  std::function<void(int)> fn;
  PortWorkersBatch *pBatch;
};

std::vector<Seat> g_seats;
std::list<Flight> g_flights;
std::vector<hxai::BoardPost> g_board;  // each slot's last post to its team
bool g_bSeatsKnown;
bool g_bThinks;  // the seats think in this game; false where a replay holds their commands
unsigned g_nFedFrame = ~0u;
long long g_qActions, g_qThoughts;

const PortLogger Log("hyperion_hxai.log");

int ApmChosen(void) {
  const char *psz = getenv("HYPERION_HXAI_APM");
  const int n = psz != NULL ? atoi(psz) : 0;
  return n > 0 ? n : kApm;
}

// The game's seats, found at its first frame: a seat's level on a computer's slot. In a
// replay they think only where it is a game of computers alone, a benchmark's or a watched
// game's, which is played back as it is made and records no commands; a replay of a game a
// person played holds the seats' commands with the person's.
void FindSeats(void) {
  g_bSeatsKnown = true;
  g_bThinks = true;
  for (int s = 0; gPlayback != 0 && s < PlayerLobbySlots(); s++)
    if (gPlayerData[s].nType == 2)
      g_bThinks = false;
  const int nApm = ApmChosen();
  for (int s = 0; s < PlayerLobbySlots(); s++) {
    if (!PlayerIsSeat(s))
      continue;
    if (gPlayerData[s].nType != 1) {  // a person's slot plays as a person's
      g_hxSeat[s] = 0;
      continue;
    }
    g_seats.emplace_back();
    Seat &seat = g_seats.back();
    seat.nSlot = s;
    const int nStyle = AiProfileOf(s).bStyle;
    const unsigned long long qSeed = (static_cast<unsigned long long>(net_get_fixed_seed()) << 8) ^ static_cast<unsigned>(s);
    seat.pMind = hxai::MindNew(s, nStyle, qSeed, nApm);
    Log("a seat: slot %d, race %d, %s, %d actions a minute, %s", s, gPlayerData[s].nRace, hxai::StyleName(nStyle), nApm,
        g_bThinks ? "thinks" : "played by the replay's commands");
  }
  g_board.assign(PlayerLobbySlots() > PLAYER_NEUTRAL + 1 ? PlayerLobbySlots() : PLAYER_NEUTRAL + 1, hxai::BoardPost());
  if (!g_seats.empty() && g_bThinks)
    hxai::WorldMake();
  if (!g_seats.empty()) {
    const hxai::World &w = hxai::TheWorld();
    // the stretches of ground, and how many cells each covers, the largest first
    std::map<int, int> areas;
    for (WORD a : w.cellArea)
      if (a != 0)
        ++areas[a];
    std::vector<std::pair<int, int>> sizes;
    for (const auto &kv : areas)
      sizes.push_back({-kv.second, kv.first});
    std::sort(sizes.begin(), sizes.end());
    char szAreas[128] = "";
    size_t n = 0;
    for (size_t i = 0; i < sizes.size() && i < 6; i++)
      n += snprintf(szAreas + n, sizeof szAreas - n, " %d:%d", sizes[i].second, -sizes[i].first);
    n += snprintf(szAreas + n, sizeof szAreas - n, "; starts on");
    for (size_t s = 0; s < w.startX.size() && n + 8 < sizeof szAreas; s++) {
      const size_t c = static_cast<size_t>(w.startY[s] / 128) * w.nCellsX + w.startX[s] / 128;
      n += snprintf(szAreas + n, sizeof szAreas - n, " %d", c < w.cellArea.size() ? w.cellArea[c] : -1);
    }
    Log("the map: %dx%d tiles, %d bases, %d starts, %d stretches of ground (cells:%s)", w.nMapW, w.nMapH,
        static_cast<int>(w.bases.size()), static_cast<int>(w.startX.size()), static_cast<int>(areas.size()), szAreas);
  }
}

// A seat's commands given as a replay's are (net_mgr_replay_turns), under its source byte.
void Give(const Seat &seat) {
  const std::vector<BYTE> &cmds = seat.thought.cmds;
  if (cmds.empty())
    return;
  std::vector<BYTE> ab = cmds;  // the game may write what it is given
  set_rand_enabled(1);
  gbInPacketProcess = 1;
  g_ActiveHumanID = g_ActiveNationID = static_cast<DWORD>(seat.nSlot);
  g_ActiveStormID = SeatSource(seat.nSlot);
  net_process_game_turn(reinterpret_cast<char *>(ab.data()), static_cast<unsigned>(ab.size()), 1);
  g_ActiveNationID = g_LocalNationID;
  g_ActiveHumanID = g_LocalHumanID;
  g_ActiveStormID = g_LocalStormID;
  gbInPacketProcess = 0;
  set_rand_enabled(0);
}

// For the log alone, never a seat's thought: what the other players still have, their buildings
// by type and tile, a lifted one with a star.
void LogLeft(unsigned nFrame) {
  for (int s = 0; s < PlayerLobbySlots(); s++) {
    if (PlayerIsSeat(s) || CUnit::GetPlayerUnitList(s) == NULL)
      continue;
    int nUnits = 0, nBuildings = 0, n = 0;
    char sz[512];
    for (CUnit *p = CUnit::GetPlayerUnitList(s); p != NULL; p = p->pPlayerUnitNext) {
      if (p->IsDead() || p->pSprite == NULL)
        continue;
      ++nUnits;
      if ((gulUnitTypeFlags[p->wType] & 0x1) == 0)
        continue;
      ++nBuildings;
      if (nBuildings <= 12 && n >= 0 && static_cast<size_t>(n) + 24 < sizeof sz)
        n += snprintf(sz + n, sizeof sz - n, " %u@%d,%d%s", p->wType, static_cast<int>(PosU(p->pSprite->wPosX)) / 32,
                      static_cast<int>(p->pSprite->wPosY) / 32, (p->dwFlags & 0x4) != 0 ? "*" : "");
    }
    sz[n > 0 ? n : 0] = 0;
    Log("frame %u: slot %d has %d units, %d buildings:%s", nFrame, s, nUnits, nBuildings, sz);
  }
}

void FreeSeats(void) {
  for (Seat &seat : g_seats)
    hxai::MindFree(seat.pMind);
  g_seats.clear();
}

}  // namespace

void HxAiGameBegin(void) {
  HxAiSettle();
  g_flights.clear();
  if (!g_seats.empty())
    Log("the game's end: %lld thoughts, %lld actions", g_qThoughts, g_qActions);
  FreeSeats();
  g_board.clear();
  hxai::WorldClear();
  g_bSeatsKnown = false;
  g_nFedFrame = ~0u;
  g_qActions = g_qThoughts = 0;
}

void HxAiSettle(void) {
  for (Flight &f : g_flights) {
    if (f.pBatch != NULL)
      PortWorkersJoin(f.pBatch);
    f.pBatch = NULL;
  }
}

void HxAiFeed(void) {
  if (g_flights.empty())
    return;
  const unsigned nFrame = oc_dwReplayFrame;
  if (nFrame == g_nFedFrame)
    return;
  g_nFedFrame = nFrame;
  while (!g_flights.empty() && g_flights.front().nDue <= nFrame) {
    Flight &f = g_flights.front();
    if (f.pBatch != NULL)
      PortWorkersJoin(f.pBatch);
    for (int i : f.seats) {
      Seat &seat = g_seats[i];
      seat.bFlying = false;
      seat.asks = seat.thought.asks;
      if (seat.thought.post.nFrame >= 0 && seat.nSlot < static_cast<int>(g_board.size()))
        g_board[seat.nSlot] = seat.thought.post;
      g_qActions += seat.thought.nActions;
      ++g_qThoughts;
      const int nStyle = hxai::MindStyle(seat.pMind);
      if (nStyle != seat.nLoggedStyle) {
        seat.nLoggedStyle = nStyle;
        Log("frame %u: slot %d plays %s", nFrame, seat.nSlot, hxai::StyleName(nStyle));
      }
      if (nFrame / kReportEvery != seat.nReported) {  // a line a game minute
        seat.nReported = nFrame / kReportEvery;
        char sz[1024];
        hxai::MindReport(seat.pMind, sz, sizeof sz);
        LARGE_INTEGER freq;
        QueryPerformanceFrequency(&freq);
        const double dMs = 1000.0 / static_cast<double>(freq.QuadPart);
        Log("slot %d, %s; thoughts %.3f ms, at most %.3f", seat.nSlot, sz,
            seat.nThoughts > 0 ? static_cast<double>(seat.qThinkTicks) * dMs / seat.nThoughts : 0.0,
            static_cast<double>(seat.qThinkMax) * dMs);
        seat.qThinkTicks = seat.qThinkMax = 0;
        seat.nThoughts = 0;
      }
      // a seat whose slot left the game gives nothing
      if (gPlayerData[seat.nSlot].nType == 1)
        Give(seat);
    }
    g_flights.pop_front();
  }
}

void HxAiFrameEnd(void) {
  if ((g_hxRuleOptions & HX_OPT_SEATS) == 0)
    return;
  if (!g_bSeatsKnown)
    FindSeats();
  if (g_seats.empty() || !g_bThinks)
    return;
  const unsigned nFrame = oc_dwReplayFrame;
  if (nFrame == 50 * 60 * 24) {
    LogLeft(nFrame);
    HxAiSettle();  // the thoughts in flight joined, so their minds can be read
    for (Seat &seat : g_seats) {
      char sz[2048];
      hxai::MindBases(seat.pMind, nFrame, sz, sizeof sz);
      Log("frame %u: slot %d %s", nFrame, seat.nSlot, sz);
    }
  }
  if (nFrame == 50 * 60 * 24 || nFrame == 15 * 60 * 24) {
    char szCodes[4096];
    hxai::PlaceCodes(szCodes, sizeof szCodes);
    Log("frame %u: %s", nFrame, szCodes);
  }
  std::vector<int> due;
  for (size_t i = 0; i < g_seats.size(); i++) {
    const Seat &seat = g_seats[i];
    if (seat.bFlying || (nFrame + static_cast<unsigned>(seat.nSlot)) % kThinkEvery != 0 ||
        gPlayerData[seat.nSlot].nType != 1)
      continue;
    due.push_back(static_cast<int>(i));
  }
  if (due.empty())
    return;
  // the observations, read on the pool while this thread waits, the fog's stamps made first so
  // that they read it as it is; the placements here
  MaskStampHxBeforeRead();
  std::vector<hxai::Obs *> obs;
  for (int i : due) {
    hxai::ObserveBegin(&g_seats[i].obs, g_seats[i].nSlot, nFrame);
    obs.push_back(&g_seats[i].obs);
  }
  // on every thread: each player's units walked once for all the seats due, then each seat's
  // resources and sight
  const int nPlayers = obs.empty() ? 0 : static_cast<int>(obs[0]->players.size());
  std::vector<std::pair<int, int>> parts;  // seat, or -1 for a player's walk; part or player
  for (int s = 0; s < nPlayers; s++)
    parts.push_back({-1, s});
  for (int i : due)
    for (int k = 0; k < hxai::ObserveParts(&g_seats[i].obs); k++)
      parts.push_back({i, k});
  PortWorkersFor(static_cast<int>(parts.size()), [&parts, &obs](int j) {
    if (parts[j].first < 0)
      hxai::ObserveSeen(obs.data(), static_cast<int>(obs.size()), parts[j].second);
    else
      hxai::ObservePart(&g_seats[parts[j].first].obs, parts[j].second);
  });
  for (int i : due)
    hxai::ObserveEnd(&g_seats[i].obs);
  for (int i : due) {
    Seat &seat = g_seats[i];
    hxai::AnswerPlaces(&seat.obs, seat.asks);
    seat.obs.board = g_board;
    seat.bFlying = true;
  }
  g_flights.emplace_back();
  Flight &f = g_flights.back();
  f.nDue = nFrame + kReact;
  f.seats = due;
  const std::vector<int> *pSeats = &f.seats;
  f.fn = [pSeats](int k) {
    Seat &seat = g_seats[(*pSeats)[k]];
    LARGE_INTEGER begin, end;
    QueryPerformanceCounter(&begin);
    hxai::Think(seat.pMind, seat.obs, &seat.thought);
    QueryPerformanceCounter(&end);
    const long long q = end.QuadPart - begin.QuadPart;  // the log's alone: no thought reads it
    seat.qThinkTicks += q;
    seat.qThinkMax = q > seat.qThinkMax ? q : seat.qThinkMax;
    ++seat.nThoughts;
  };
  f.pBatch = PortWorkersPost(static_cast<int>(f.seats.size()), f.fn);
}
