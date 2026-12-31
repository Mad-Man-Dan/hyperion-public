// port_hxai_cmd.h -- Hyperion AI's commands: the bytes a person's clicks and keys send, as
// net_cmds.cpp's senders write them, written by a think job into its answer.
//
// Every command costs one action, a selection too, and stops when the seat's actions run out
// (the actions a minute it may take). A selection that is already the selection is not sent
// again within one thought.
#pragma once
#include <windows.h>
#include <string.h>
#include <algorithm>
#include <vector>

#include "port_hxai_world.h"
#include "../../h/net_cmds.h"
#include "../../h/selectlimits.h"

namespace hxai {

// classic orders the seat gives with a target
enum : WORD {
  ORD_MOVE = 0x06,
  ORD_ATTACK_UNIT = 0x08,  // attack a unit
  ORD_ATTACK_MOVE = 0x0E,
  ORD_PATROL = 0x98,
  ORD_BUILD_ZERG = 0x19,
  ORD_BUILD_TERRAN = 0x1E,
  ORD_BUILD_PROTOSS = 0x1F,
  ORD_BUILD_ADDON = 0x24,
  ORD_CONSTRUCTING = 0x21,  // an SCV at its building
};

class Orders {
public:
  // selection: what the last thought left selected, which the game keeps but for units gone
  Orders(const Obs &obs, std::vector<BYTE> *pOut, int nActions, const std::vector<DWORD> &selection)
      : m_obs(obs), m_pOut(pOut), m_nLeft(nActions) {
    for (const ObsUnit &u : obs.own)
      if ((u.wFlags & OF_HIDDEN) == 0)
        m_selectable.push_back(u.dwId);
    std::sort(m_selectable.begin(), m_selectable.end());
    for (DWORD id : selection)
      if (Selectable(id))
        m_selection.push_back(id);
  }

  const std::vector<DWORD> &Selection() const { return m_selection; }
  int Left() const { return m_nLeft; }
  int Used() const { return m_nUsed; }
  bool Can(int n = 2) const { return m_nLeft >= n; }
  int SelectMax() const { return m_obs.bWideSelect ? SELECTION_WIDE : SELECTION_MAX; }

  // the selection: these units, as a person's box or clicks would make it
  bool Select(const std::vector<DWORD> &ids) {
    if (ids.empty())
      return false;
    std::vector<DWORD> sorted;
    for (DWORD id : ids)
      if (Selectable(id))
        sorted.push_back(id);
    std::sort(sorted.begin(), sorted.end());
    sorted.erase(std::unique(sorted.begin(), sorted.end()), sorted.end());
    if (sorted.empty())
      return false;
    const int nMax = SelectMax();
    if (static_cast<int>(sorted.size()) > nMax)
      sorted.resize(nMax);
    if (sorted == m_selection)
      return true;
    if (!Spend())
      return false;
    m_selection = sorted;
    const int nCount = static_cast<int>(sorted.size());
    if (m_obs.bWideSelect) {
      int nAt = 0;
      do {
        net_cmd_selectchunk_t cmd;
        const int n = nCount - nAt < SELECT_CHUNK_UNITS ? nCount - nAt : SELECT_CHUNK_UNITS;
        cmd.bOpcode = NET_CMD_SELECT_CHUNK;
        cmd.bCount = static_cast<BYTE>(n);
        cmd.bOp = static_cast<BYTE>(0x09 | (nAt != 0 ? SELECT_CHUNK_NEXT : 0) |
                                    (nAt + n < nCount ? SELECT_CHUNK_MORE : 0));
        for (int i = 0; i < n; i++)
          cmd.dwUnits[i] = sorted[nAt + i];
        Put(&cmd, n * 4 + 3);
        nAt += n;
      } while (nAt < nCount);
    } else if (m_obs.bWideIds) {
      net_cmd_selectdelta_w_t cmd;
      cmd.bOpcode = 0x09 | NET_CMD_WIDE_IDS;
      cmd.bCount = static_cast<BYTE>(nCount);
      for (int i = 0; i < nCount; i++)
        cmd.dwUnits[i] = sorted[i];
      Put(&cmd, nCount * 4 + 2);
    } else {
      net_cmd_selectdelta_t cmd = {0};
      cmd.bOpcode = 0x09;
      cmd.bCount = static_cast<BYTE>(nCount);
      for (int i = 0; i < nCount; i++)
        cmd.wUnits[i] = static_cast<WORD>(sorted[i]);
      Put(&cmd, nCount * 2 + 2);
    }
    return true;
  }
  bool Select1(DWORD dwId) { return Select(std::vector<DWORD>(1, dwId)); }

  // a right click on a unit (gather, follow, attack) or on the ground (move)
  bool RightClick(int nX, int nY, DWORD dwTarget, bool bQueued = false) {
    if (!Spend())
      return false;
    Clamp(&nX, &nY);
    if (m_obs.bWideIds) {
      net_cmd_rclick_w_t cmd;
      cmd.bOpcode = 0x14 | NET_CMD_WIDE_IDS;
      cmd.wX = static_cast<WORD>(nX);
      cmd.wY = static_cast<WORD>(nY);
      cmd.dwTargetID = dwTarget;
      cmd.wTargetType = TYPE_NONE;
      cmd.bQueued = bQueued ? 1 : 0;
      Put(&cmd, sizeof cmd);
    } else {
      net_cmd_rclick_t cmd;
      cmd.bOpcode = 0x14;
      cmd.wX = static_cast<WORD>(nX);
      cmd.wY = static_cast<WORD>(nY);
      cmd.wTargetID = static_cast<WORD>(dwTarget);
      cmd.wTargetType = TYPE_NONE;
      cmd.bQueued = bQueued ? 1 : 0;
      Put(&cmd, sizeof cmd);
    }
    return true;
  }
  bool RightClickUnit(const ObsUnit &u, bool bQueued = false) { return RightClick(u.nX, u.nY, u.dwId, bQueued); }

  // an order with a target, as a command card's button and then a click
  bool Target(WORD wOrder, int nX, int nY, DWORD dwTarget = 0, bool bQueued = false) {
    if (!Spend())
      return false;
    Clamp(&nX, &nY);
    if (m_obs.bWideIds) {
      net_cmd_action_w_t cmd;
      cmd.bOpcode = 0x15 | NET_CMD_WIDE_IDS;
      cmd.wX = static_cast<WORD>(nX);
      cmd.wY = static_cast<WORD>(nY);
      cmd.dwTargetID = dwTarget;
      cmd.wTargetType = TYPE_NONE;
      cmd.bOrderID = static_cast<BYTE>(wOrder);
      cmd.bQueued = bQueued ? 1 : 0;
      Put(&cmd, sizeof cmd);
    } else {
      net_cmd_action_t cmd;
      cmd.bOpcode = 0x15;
      cmd.wX = static_cast<WORD>(nX);
      cmd.wY = static_cast<WORD>(nY);
      cmd.wTargetID = static_cast<WORD>(dwTarget);
      cmd.wTargetType = TYPE_NONE;
      cmd.bOrderID = static_cast<BYTE>(wOrder);
      cmd.bQueued = bQueued ? 1 : 0;
      Put(&cmd, sizeof cmd);
    }
    return true;
  }

  // a building's place: its top left tile
  bool Placebox(WORD wOrder, WORD wType, int nTileX, int nTileY) {
    if (!Spend())
      return false;
    net_cmd_placebox_t cmd;
    cmd.bOpcode = 0x0C;
    cmd.bOrderID = static_cast<BYTE>(wOrder);
    cmd.pos.x = static_cast<short>(nTileX);
    cmd.pos.y = static_cast<short>(nTileY);
    cmd.wUnitType = wType;
    Put(&cmd, sizeof cmd);
    return true;
  }

  bool Train(WORD wType) { return Word(0x1F, wType); }
  bool Morph(WORD wType) { return Word(0x23, wType); }          // larvae, hydralisks, mutalisks
  bool MorphBuilding(WORD wType) { return Word(0x35, wType); }  // a hatchery's, a creep colony's
  bool Research(WORD wTech) { return wTech < 0x100 ? Byte(0x30, static_cast<BYTE>(wTech)) : Word(0x97, wTech); }
  bool Upgrade(WORD wUpgrade) { return wUpgrade < 0x100 ? Byte(0x32, static_cast<BYTE>(wUpgrade)) : Word(0x98, wUpgrade); }
  bool Stop() { return Byte(0x1A, 0); }
  bool Hold() { return Byte(0x2B, 0); }
  bool Siege() { return Byte(0x26, 0); }
  bool Unsiege() { return Byte(0x25, 0); }
  bool Burrow() { return Byte(0x2C, 0); }
  bool Unburrow() { return Byte(0x2D, 0); }
  bool Stim() { return Bare(0x36); }
  bool BuildFighter() { return Bare(0x27); }
  bool SummonArchon() { return Bare(0x2A); }

private:
  // one of its own a person could click on now
  bool Selectable(DWORD dwId) const { return std::binary_search(m_selectable.begin(), m_selectable.end(), dwId); }
  bool Spend() {
    if (m_nLeft <= 0)
      return false;
    --m_nLeft;
    ++m_nUsed;
    return true;
  }
  void Put(const void *p, size_t n) {
    const BYTE *pb = static_cast<const BYTE *>(p);
    m_pOut->insert(m_pOut->end(), pb, pb + n);
  }
  void Clamp(int *pnX, int *pnY) const {
    const int nW = TheWorld().nMapW * 32 - 1, nH = TheWorld().nMapH * 32 - 1;
    *pnX = *pnX < 0 ? 0 : *pnX > nW ? nW : *pnX;
    *pnY = *pnY < 0 ? 0 : *pnY > nH ? nH : *pnY;
  }
  bool Word(BYTE bOpcode, WORD wArg) {
    if (!Spend())
      return false;
    net_cmd_word_t cmd;
    cmd.bOpcode = bOpcode;
    cmd.wArg = wArg;
    Put(&cmd, sizeof cmd);
    return true;
  }
  bool Byte(BYTE bOpcode, BYTE bArg) {
    if (!Spend())
      return false;
    const BYTE ab[2] = {bOpcode, bArg};
    Put(ab, 2);
    return true;
  }
  bool Bare(BYTE bOpcode) {
    if (!Spend())
      return false;
    Put(&bOpcode, 1);
    return true;
  }

  const Obs &m_obs;
  std::vector<BYTE> *m_pOut;
  int m_nLeft;
  int m_nUsed = 0;
  std::vector<DWORD> m_selection;
  std::vector<DWORD> m_selectable;  // sorted
};

}  // namespace hxai
