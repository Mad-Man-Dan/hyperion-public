// port_hxai_seat.h -- the parts of Hyperion AI port_hxai.cpp joins: the world and observations
// (port_hxai_world.cpp) and a seat's mind (port_hxai_think.cpp).
#pragma once
#include <windows.h>
#include <vector>

#include "port_hxai_world.h"

namespace hxai {

// The world, made as the first frame of a game with seats ends; cleared as a game starts.
void WorldMake(void);
void WorldClear(void);
// A seat's observation at this frame (any thread, while the game's waits): ObserveBegin; then
// on any threads ObserveSeen for each player and each of its ObserveParts parts; then
// ObserveEnd. Observe makes them all for one seat.
void Observe(Obs *pObs, int nSlot, unsigned nFrame);
void ObserveBegin(Obs *pObs, int nSlot, unsigned nFrame);
// What each of nObs observations sees of player nPlayer's units: one walk of them for all.
void ObserveSeen(Obs *const *ppObs, int nObs, int nPlayer);
int ObserveParts(const Obs *pObs);
void ObservePart(Obs *pObs, int nPart);
void ObserveEnd(Obs *pObs);
// The placements its last thought asked, answered on the game's thread.
void AnswerPlaces(Obs *pObs, const std::vector<PlaceAsk> &asks);
void PlaceCodes(char *psz, size_t nSize);  // for the log
// An add-on's tile from its building's top left (port_modrules.h).
int AddonTileDX(WORD wAddon);
int AddonTileDY(WORD wAddon);

// The styles a seat plays (AiStyle in port_gameplay/port_ai.h, from AI_STYLE_OWN on).
enum Style {
  STYLE_ADAPTIVE,  // chooses from the matchup and changes with what it scouts
  STYLE_BALANCED,
  STYLE_RUSH,      // everything into an early attack
  STYLE_TURTLE,    // defences and a late, full army
  STYLE_BOOM,      // bases first
  STYLE_TECH,      // to the strongest units
  STYLE_AIR,
  STYLE_SWARM,     // the cheapest units, attacking in waves
  STYLE_RAIDER,    // fast units at the workers, several places at once
  // the extremes, each a style above taken as far as it goes (Family)
  STYLE_FORTRESS,  // Turtle's: defences everywhere, out only with a full army
  STYLE_HORDE,     // Swarm's: the first units only, attacking without end
  STYLE_GREED,     // Boom's: bases before anything, an army late
  STYLE_ARMADA,    // Air's: nothing but flyers, to the capital ships
  STYLES
};

// What a thought gives back: its commands, the placements to ask, its post to its team.
struct Thought {
  std::vector<BYTE> cmds;
  std::vector<PlaceAsk> asks;
  BoardPost post;
  int nActions = 0;
};

struct Mind;
Mind *MindNew(int nSlot, int nStyle, unsigned long long qSeed, int nApm);
void MindFree(Mind *pMind);
// A seat's thought: reads its observation and its mind, writes its mind and the thought.
void Think(Mind *pMind, const Obs &obs, Thought *pOut);
// What the seat plays as now, for its log.
int MindStyle(const Mind *pMind);
const char *StyleName(int nStyle);
// The style an extreme is taken from, any other style itself: what its openings, mix and
// timings follow.
int Family(int nStyle);
// A line on how the seat stands at its last thought, for its log; its actions are those since
// the last line.
void MindReport(Mind *pMind, char *psz, size_t nSize);
void MindBases(Mind *pMind, unsigned nFrame, char *psz, size_t nSize);  // for the log

}  // namespace hxai
