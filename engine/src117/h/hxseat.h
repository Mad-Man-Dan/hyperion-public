// hxseat.h -- command seats: computer slots played by commands (port/ai/port_hxai.h).
//
// A command seat is a computer's slot (type 1) that classic's AI leaves alone: no script, no
// town, no captain, no record on its units, no answer to a hit. Its units idle and react as a
// person's, and what plays it sends the commands a person's clicks send, which the replay
// records under the seat's source byte. Only a game that records HX_OPT_SEATS has any, so
// every test here is false in every other game.
#ifndef HXSEAT_H
#define HXSEAT_H

#include "hxrules.h"
#include "playerlimits.h"

// A slot's seat kind in the game being played, 0 for none (AiForGame sets them).
extern unsigned char g_hxSeat[PLAYER_SLOTS_MAX];

static inline bool PlayerIsSeat(int nSlot) {
  return nSlot >= 0 && nSlot < PLAYER_SLOTS_MAX && g_hxSeat[nSlot] != 0;
}

// Classic's `gPlayerData[p].nType == 1` where it asks whether classic's AI plays the slot.
static inline bool PlayerTypeClassicAi(int nSlot, int nType) {
  return nType == 1 && !PlayerIsSeat(nSlot);
}

// The byte a seat's commands are recorded under, where a person's have their network id
// (0 to 7), and the slot such a byte names, -1 for a network id.
static inline unsigned SeatSource(int nSlot) { return 0x80u | static_cast<unsigned>(nSlot); }
static inline int SeatOfSource(unsigned nSource) {
  const int nSlot = static_cast<int>(nSource & 0x7Fu);
  return (g_hxRuleOptions & HX_OPT_SEATS) != 0 && (nSource & 0x80u) != 0 && nSource <= 0xFFu && PlayerIsSeat(nSlot)
             ? nSlot : -1;
}

#endif
