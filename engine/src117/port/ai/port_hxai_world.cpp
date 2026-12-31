// port_hxai_world.cpp -- Hyperion AI's world: the types and their tree from the game's tables,
// the map's bases, and the seats' observations (port_hxai_world.h).
//
// Everything here runs on the game's thread or, for an observation, on a worker while the game's
// thread waits for it, reading the game and writing only the observation it makes.
#include <windows.h>
#include <string.h>
#include <stdio.h>
#include <algorithm>
#include <map>
#include <vector>

#include "port_hxai_world.h"
#include "port_hxai_seat.h"
#include "../data/port_modrules.h"  // ModRulesAddOnOffset
#include "../../h/hxseat.h"
#include "../../h/CUnit.h"
#include "../../h/CSprite.h"
#include "../../h/collide.h"        // mtx_query_place_bldg
#include "../../h/count.h"          // count_race, count_get_supplies_used and available
#include "../../h/net_cmds.h"       // PlayerData
#include "../../h/playervision.h"   // SpriteSeenBy, UnitDetectedBy, VisionHxHiddenRaw
#include "../../h/playerlimits.h"   // PLAYER_LOBBY_117
#include "../../h/playertables.h"
#include "../../h/poollimits.h"     // PoolsWideIds
#include "../../h/selectlimits.h"   // SelectionWide
#include "../../h/saveload.h"       // get_tech_researched, get_upgrade_level
#include "../../h/sai.h"            // GetRegionFromPx
#include "../../h/sai_PathCreate.h" // ep_glob_t, its regions' areas
#include "../../h/TechTree.h"       // TTRequirements
#include "../../h/pos.h"            // PosU
#include "../../h/typelimits.h"
#include "../../gen/globals117.h"

// guwUnitEnergy is units.dat's shields, the name 1.17's sheet gives it.

namespace hxai {
namespace {

World g_world;
const TypeInfo kNoType;

int WeaponDps(unsigned nWeapon, int *pnRange) {
  if (!WeaponTypeValid(nWeapon))
    return 0;
  const int nCooldown = gnWeapCooldown[nWeapon] >= 8 ? gnWeapCooldown[nWeapon] : 8;
  *pnRange = static_cast<int>(wpn_maxrange_g[nWeapon]);
  return wpn_dmgAmt_g[nWeapon] * 100 / nCooldown;
}

// A run of TTAllowed's script read into the type's builders and needs.
void ReadTree(WORD wType, TypeInfo *pInfo) {
  const WORD *p = TTRequirements(wType);
  if (p == NULL)
    return;
  for (int nGroups = 0; *p != 0xFFFF && nGroups < 16; nGroups++) {
    std::vector<WORD> group;
    bool bBuilder = false;
    for (int nOps = 0; nOps < 16; nOps++) {
      const WORD wOp = *p++;
      switch (wOp) {
      case 0xFF02:  // made by this type
        bBuilder = true;
        if (pInfo->nBuilders < 4)
          pInfo->awBuilders[pInfo->nBuilders++] = *p;
        ++p;
        break;
      case 0xFF03:  // this type, made or being made
        group.push_back(*p++);
        break;
      case 0xFF04:  // the builder's add-on
        pInfo->wAddonNeed = *p++;
        break;
      case 0xFF25:  // a tech researched
        pInfo->wTechNeed = *p++;
        break;
      default:
        if (wOp < 0xFF00)
          group.push_back(wOp);  // a unit of this type, made
        break;
      }
      if (*p != 0xFF01)
        break;
      ++p;
    }
    if (!bBuilder && !group.empty())
      pInfo->needs.push_back(group);
  }
}

void MakeTypes(void) {
  g_world.types.assign(UNIT_TYPES_MAX, TypeInfo());
  for (unsigned t = 0; UnitTypeValid(t); t = UnitTypeNext(t)) {
    TypeInfo &info = g_world.types[t];
    info.bValid = true;
    const BYTE bRace = count_race(static_cast<int>(t));
    info.bRace = bRace <= 2 ? bRace : RACE_OTHER;
    info.dwFlags = gulUnitTypeFlags[t];
    info.nMinerals = guwUnitMineralsCost[t];
    info.nGas = guwUnitGasesCost[t];
    info.nTime = guwUnitTimeToBuild[t];
    info.nSupplyUsed = gubUnitFoodUsed[t];
    info.nSupplyMade = gubUnitFoodMade[t];
    info.nLife = static_cast<int>(gxUnitLife[t] >> 8);
    info.nShields = gbUnitHasShields[t] ? guwUnitEnergy[t] : 0;
    info.nTileW = gUnitPlaceboxSize[t].x / 32;
    info.nTileH = gUnitPlaceboxSize[t].y / 32;
    unsigned nGround = gubUnitWeaponGnd[t], nAir = gubUnitWeaponAir[t];
    const unsigned nSub = guwAttachedUnit[t];
    if (UnitTypeValid(nSub) && nSub != t) {  // a turret's weapons (tanks, goliaths)
      nGround = gubUnitWeaponGnd[nSub];
      nAir = gubUnitWeaponAir[nSub];
    }
    info.nGroundDps = WeaponDps(nGround, &info.nGroundRange);
    info.nAirDps = WeaponDps(nAir, &info.nAirRange);
    // the classic types whose weapon hits more than once, or that fight by what they launch
    switch (t) {
    case T_ZEALOT: case T_FIREBAT: info.nGroundDps *= 2; break;
    case T_GOLIATH: case T_SCOUT: info.nAirDps *= 2; break;
    case T_VALKYRIE: info.nAirDps *= 8; break;
    case T_CARRIER: info.nGroundDps = info.nAirDps = 110; info.nGroundRange = info.nAirRange = 256; break;
    case T_REAVER: info.nGroundDps = 160; info.nGroundRange = 256; break;
    // the ones that die in their one hit: worth what it does once
    case T_SCOURGE: info.nAirDps = 60; break;
    case T_INFESTED: info.nGroundDps = 150; break;
    case T_SPIDER_MINE: case T_SCARAB: case T_INTERCEPTOR: info.nGroundDps = info.nAirDps = 0; break;
    default: break;
    }
    const int nDps = info.nGroundDps > info.nAirDps ? info.nGroundDps : info.nAirDps;
    info.nValue = (info.nLife + info.nShields) * (nDps + 20) / 100;
    if ((info.dwFlags & UF_CASTER) != 0)
      info.nValue += info.nMinerals / 2 + info.nGas;
    ReadTree(static_cast<WORD>(t), &info);
  }
  for (int s = 0; s < PlayerLobbySlots(); s++)
    for (unsigned t = 0; t < UNIT_TYPES_117; t++)
      if (PlayerUnitsAvailable[s][t] != 0)
        g_world.types[t].bAvailable = true;
  for (unsigned t = UNIT_TYPE_MOD_FIRST; UnitTypeValid(t); t = UnitTypeNext(t))
    g_world.types[t].bAvailable = true;
}

// The resource groups: mineral fields and geysers a few tiles apart are one base.
void MakeBases(void) {
  struct Res { int nX, nY; bool bGeyser; int nAmount; };
  std::vector<Res> res;
  for (CUnit *p = CUnit::GetPlayerUnitList(PLAYER_NEUTRAL); p != NULL; p = p->pPlayerUnitNext) {
    if (p->pSprite == NULL || p->IsDead())
      continue;
    const WORD t = p->wType;
    if ((t >= T_MINERALS_1 && t <= T_MINERALS_3) || t == T_GEYSER)
      res.push_back({PosU(p->pSprite->wPosX), static_cast<int>(p->pSprite->wPosY), t == T_GEYSER,
                     static_cast<int>(p->wResourceAmount)});
  }
  const int n = static_cast<int>(res.size());
  std::vector<int> group(n);
  for (int i = 0; i < n; i++)
    group[i] = i;
  auto find = [&group](int i) {
    while (group[i] != i)
      i = group[i] = group[group[i]];
    return i;
  };
  const long long kNear = 8LL * 32 * 8 * 32;
  for (int i = 0; i < n; i++)
    for (int j = i + 1; j < n; j++) {
      const long long dx = res[i].nX - res[j].nX, dy = res[i].nY - res[j].nY;
      if (dx * dx + dy * dy <= kNear) {
        const int a = find(i), b = find(j);
        if (a != b)
          group[a > b ? a : b] = a < b ? a : b;
      }
    }
  std::vector<int> roots;
  for (int i = 0; i < n; i++)
    if (find(i) == i)
      roots.push_back(i);
  for (int r : roots) {
    Base b;
    long long qX = 0, qY = 0;
    int nCount = 0;
    for (int i = 0; i < n; i++) {
      if (find(i) != r)
        continue;
      qX += res[i].nX;
      qY += res[i].nY;
      ++nCount;
      if (res[i].bGeyser) {
        ++b.nGeysers;
        b.geysers.push_back({res[i].nX, res[i].nY});
      } else {
        ++b.nMineralFields;
        b.nMinerals += res[i].nAmount;
      }
    }
    if (b.nMineralFields < 4 && !(b.nMineralFields >= 2 && b.nGeysers > 0))
      continue;
    b.nResX = static_cast<int>(qX / nCount);
    b.nResY = static_cast<int>(qY / nCount);
    g_world.bases.push_back(b);
  }
  // starts: a start location within 12 tiles of a group is its depot's place
  for (int s = 0; s < PlayerLobbySlots(); s++) {
    if (!PlayerIsLobby(static_cast<unsigned>(s)))
      continue;
    const int nX = gStartLocations[s].x, nY = gStartLocations[s].y;
    if (nX == 0 && nY == 0)
      continue;
    g_world.startX.push_back(nX);
    g_world.startY.push_back(nY);
    Base *pBest = NULL;
    long long qBest = 12LL * 32 * 12 * 32;
    for (Base &b : g_world.bases) {
      const long long dx = b.nResX - nX, dy = b.nResY - nY, q = dx * dx + dy * dy;
      if (q < qBest) {
        qBest = q;
        pBest = &b;
      }
    }
    if (pBest != NULL && !pBest->bStart) {
      pBest->bStart = true;
      pBest->nStartSlot = gPlayerData[s].nType == 1 || gPlayerData[s].nType == 2 ? s : -1;
      pBest->nX = nX;
      pBest->nY = nY;
      pBest->nTileX = (nX - 64) / 32;
      pBest->nTileY = (nY - 48) / 32;
      pBest->bPlaced = true;
    }
  }
  // the others: the nearest place a depot fits to the resources' middle
  for (Base &b : g_world.bases) {
    if (b.bPlaced)
      continue;
    const int cx = b.nResX / 32, cy = b.nResY / 32;
    long long qBest = -1;
    for (int dy = -10; dy <= 10; dy++)
      for (int dx = -10; dx <= 10; dx++) {
        const int tx = cx + dx - 2, ty = cy + dy - 1;
        if (tx < 0 || ty < 0 || tx + 4 > g_world.nMapW || ty + 3 > g_world.nMapH)
          continue;
        const long long q = static_cast<long long>(dx) * dx + static_cast<long long>(dy) * dy;
        if (qBest >= 0 && q >= qBest)
          continue;
        if (mtx_query_place_bldg(NULL, PLAYER_NEUTRAL, tx, ty, T_COMMAND_CENTER, 1, 0, 0, 0) != 0)
          continue;
        qBest = q;
        b.nTileX = tx;
        b.nTileY = ty;
      }
    if (qBest >= 0) {
      b.bPlaced = true;
      b.nX = b.nTileX * 32 + 64;
      b.nY = b.nTileY * 32 + 48;
    }
  }
}

ObsUnit Observed(CUnit *p) {
  ObsUnit u;
  u.dwId = static_cast<DWORD>(p->GetUnitID());
  u.wType = p->wType;
  u.bOwner = p->bPlayer;
  u.bOrder = static_cast<BYTE>(p->bOrderId);
  u.nOrderX = PosU(p->wOrderTargetX);
  u.nOrderY = PosU(p->wOrderTargetY);
  u.nX = PosU(p->pSprite->wPosX);
  u.nY = static_cast<int>(p->pSprite->wPosY);
  u.nLife = static_cast<int>(p->lHitPoints >> 8);
  u.nShields = static_cast<int>(p->lShields >> 8);
  u.nEnergy = p->wEnergy >> 8;
  const DWORD f = p->dwFlags;
  WORD w = 0;
  if (f & 0x1) w |= OF_COMPLETE;
  if (f & 0x4) w |= OF_AIR;
  if (f & 0x10) w |= OF_BURROWED;
  if (f & 0x300) w |= OF_CLOAKED;
  if (f & 0x60) w |= OF_LOADED;
  if ((f & 0x60) != 0 || (p->pSprite->flags.b & 0x20) != 0) w |= OF_HIDDEN;
  if (gulUnitTypeFlags[p->wType] & UF_BUILDING) w |= OF_BUILDING;
  if (p->bCarryResource != 0) w |= OF_CARRYING;
  const unsigned nOrder = p->bOrderId;
  if (nOrder >= ORDER_HARVEST_FIRST && nOrder <= ORDER_HARVEST_LAST) w |= OF_GATHERING;
  if (nOrder >= ORDER_GAS_FIRST && nOrder <= ORDER_GAS_LAST) w |= OF_GAS;
  if (p->wType == T_TANK_SIEGED) w |= OF_SIEGED;
  if (nOrder == 0x03 || nOrder == 0x02) w |= OF_IDLE;
  if (!(f & 0x1) || p->IsConstructing()) w |= OF_CONSTRUCTING;
  const DWORD dwType = gulUnitTypeFlags[p->wType];
  if (p->wType == T_EGG || p->wType == T_COCOON || p->wType == T_LURKER_EGG)
    u.wMaking = p->GetBuildUnit(0);
  if (p->wType == T_CARRIER || p->wType == T_REAVER) {
    u.wMaking = p->GetBuildUnit(0);
    u.nHangar = p->bHangarCount + p->bHangarCountBuilding;
  }
  if ((dwType & UF_BUILDING) != 0) {
    u.wMaking = p->GetBuildUnit(0);
    if (u.wMaking != TYPE_NONE || p->bTechType != TECH_NONE || p->bUpgradeType != UPGRADE_NONE)
      w |= OF_BUSY;
    // a terran building's +0xC0 is its add-on
    if (count_race(p->wType) == RACE_TERRAN && static_cast<CUnit *>(p->pUnionC0) != NULL)
      w |= OF_HAS_ADDON;
  }
  CUnit *pTarget = p->pOrderTarget;
  u.dwTarget = pTarget != NULL ? static_cast<DWORD>(pTarget->GetUnitID()) : 0;
  if ((gulUnitTypeFlags[p->wType] & UF_RESOURCE) != 0 || (p->wType >= T_MINERALS_1 && p->wType <= T_GEYSER))
    u.nResource = p->wResourceAmount;
  u.wFlags = w;
  return u;
}

// a unit a person sees as one of the units: not a turret, which is its unit's, and not what a
// unit fires or carries (a nuke in its silo, an interceptor, a scarab)
bool Observable(const CUnit *p) {
  if ((gulUnitTypeFlags[p->wType] & UF_SUBUNIT) != 0)
    return false;
  return p->wType != T_NUKE && p->wType != T_INTERCEPTOR && p->wType != T_SCARAB;
}

}  // namespace

const World &TheWorld() {
  return g_world;
}

const TypeInfo &Type(unsigned t) {
  return t < g_world.types.size() ? g_world.types[t] : kNoType;
}

// the ground areas by cell, from the game's region table: a cell takes the area of the first of
// five points in it that is on ground
void MakeAreas() {
  const int nCellsX = g_world.nMapW * 32 / 128 + 1, nCellsY = g_world.nMapH * 32 / 128 + 1;
  g_world.nCellsX = nCellsX;
  g_world.cellArea.assign(static_cast<size_t>(nCellsX) * nCellsY, 0);
  const ep_glob_t *g = static_cast<const ep_glob_t *>(epGlob);
  if (g == NULL)
    return;
  static const int kAt[5][2] = {{64, 64}, {32, 32}, {96, 32}, {32, 96}, {96, 96}};
  for (int cy = 0; cy < nCellsY; cy++)
    for (int cx = 0; cx < nCellsX; cx++)
      for (int k = 0; k < 5; k++) {
        const int x = cx * 128 + kAt[k][0], y = cy * 128 + kAt[k][1];
        if (x >= g_world.nMapW * 32 || y >= g_world.nMapH * 32)
          continue;
        const WORD r = GetRegionFromPx(x, y);
        if (r >= EP_REGION_RECS || g->aRegions[r].wGroup == 0x1FFD)
          continue;
        g_world.cellArea[static_cast<size_t>(cy) * nCellsX + cx] = g->aRegions[r].wArea;
        break;
      }
}

// for the log: the placement test's answers by type, the asks with none and the codes of their tiles
std::map<std::pair<WORD, int>, unsigned> g_placeCodes;

void WorldMake(void) {
  g_placeCodes.clear();
  g_world = World();
  g_world.nMapW = gwMapWidth;
  g_world.nMapH = gwMapHeight;
  MakeTypes();
  MakeBases();
  MakeAreas();
  for (int t = 0; t < TECH_TYPES_117; t++) {
    g_world.techMinerals.push_back(techdata_oreCost_g[t]);
    g_world.techGas.push_back(techdata_gasCost_g[t]);
  }
  for (int u = 0; u < UPGRADE_TYPES_117; u++) {
    g_world.upMinerals.push_back(upg_oreCostBase_g[u]);
    g_world.upMineralsStep.push_back(upg_oreCostFactor_g[u]);
    g_world.upGas.push_back(upg_gasCostBase_g[u]);
    g_world.upGasStep.push_back(upg_gasCostFactor_g[u]);
  }
  g_world.bExpansion = gbIsExpansion != 0;
  g_world.bReady = true;
}

void WorldClear(void) {
  g_world = World();
}

// The parts of an observation besides the players' units: the neutral's resources, then its
// sight in four bands of rows.
const int kSightBands = 4;

void ObserveBegin(Obs *pObs, int nSlot, unsigned nFrame) {
  Obs &o = *pObs;
  o.nFrame = nFrame;
  o.nSlot = nSlot;
  const int nRace = gPlayerData[nSlot].nRace;
  o.nRace = nRace <= 2 ? nRace : RACE_OTHER;
  o.nMinerals = gPlayerMinerals[nSlot];
  o.nGas = gPlayerGas[nSlot];
  const BYTE bRace = static_cast<BYTE>(o.nRace <= 2 ? o.nRace : 0);
  o.nSupplyUsed = count_get_supplies_used(bRace, static_cast<BYTE>(nSlot));
  o.nSupplyMax = count_get_supplies_available(bRace, static_cast<BYTE>(nSlot));
  o.bWideIds = PoolsWideIds();
  o.bWideSelect = SelectionWide();
  o.own.clear();
  o.seen.clear();
  o.resources.clear();
  for (CUnit *p = CUnit::GetPlayerUnitList(nSlot); p != NULL; p = p->pPlayerUnitNext)
    if (p->pSprite != NULL && !p->IsDead() && Observable(p))
      o.own.push_back(Observed(p));
  const int nSlots = PlayerLobbySlots();
  o.players.assign(nSlots > PLAYER_NEUTRAL + 1 ? nSlots : PLAYER_NEUTRAL + 1, ObsPlayer());
  for (int s = 0; s < static_cast<int>(o.players.size()); s++) {
    ObsPlayer &pl = o.players[s];
    if (s == PLAYER_NEUTRAL || !PlayerIsLobby(static_cast<unsigned>(s)))
      continue;
    const int nType = gPlayerData[s].nType;
    if (nType != 1 && nType != 2)
      continue;
    pl.bRace = gPlayerData[s].nRace <= 2 ? gPlayerData[s].nRace : RACE_OTHER;
    pl.bPlaying = CUnit::GetPlayerUnitList(s) != NULL;
    pl.bSeat = PlayerIsSeat(s);
    pl.bRelation = s == nSlot ? REL_SELF
                   : sgbAlliances_g[nSlot][s] != 0 && sgbAlliances_g[s][nSlot] != 0 ? REL_ALLY
                   : REL_ENEMY;
  }
  o.seenBy.resize(o.players.size());
  const int nTiles = static_cast<int>(gwMapWidth) * static_cast<int>(gwMapHeight);
  o.sight.resize(static_cast<size_t>(nTiles));
  o.techs.assign(TECH_TYPES_117, 0);
  for (int t = 0; t < TECH_TYPES_117; t++)
    o.techs[t] = get_tech_researched(nSlot, static_cast<WORD>(t));
  o.upgrades.assign(UPGRADE_TYPES_117, 0);
  for (int u = 0; u < UPGRADE_TYPES_117; u++)
    o.upgrades[u] = get_upgrade_level(nSlot, static_cast<WORD>(u));
}

void ObserveSeen(Obs *const *ppObs, int nObs, int s) {
  struct Looker {
    std::vector<ObsUnit> *pOut;
    int nSlot;
    bool bAlly;  // an ally's buildings alone: its army is not the seat's to think about
  };
  std::vector<Looker> lookers;
  bool bAnyEnemy = false;
  for (int k = 0; k < nObs; k++) {
    Obs &o = *ppObs[k];
    std::vector<ObsUnit> &out = o.seenBy[static_cast<size_t>(s)];
    out.clear();
    const ObsPlayer &pl = o.players[static_cast<size_t>(s)];
    if (s == o.nSlot || pl.bRelation == REL_NONE)
      continue;
    lookers.push_back({&out, o.nSlot, pl.bRelation == REL_ALLY});
    bAnyEnemy = bAnyEnemy || pl.bRelation != REL_ALLY;
  }
  if (lookers.empty())
    return;
  for (CUnit *p = CUnit::GetPlayerUnitList(s); p != NULL; p = p->pPlayerUnitNext) {
    if (p->pSprite == NULL || p->IsDead() || !Observable(p))
      continue;
    const bool bBuilding = (gulUnitTypeFlags[p->wType] & UF_BUILDING) != 0;
    if (!bBuilding && !bAnyEnemy)
      continue;
    const PlayerSet seen = SpriteSeenSet(p->pSprite);
    const bool bHidden = (p->dwFlags & 0x10) != 0 || (p->dwFlags & 0x100) != 0;
    bool bMade = false;
    ObsUnit u;
    for (const Looker &l : lookers) {
      if ((l.bAlly && !bBuilding) || !seen.Has(l.nSlot))
        continue;
      const bool bDetected = !bHidden || UnitDetectedBy(p, l.nSlot);
      if ((p->dwFlags & 0x10) != 0 && !bDetected)
        continue;  // a burrowed unit no detector sees is not seen at all
      if (!bMade) {
        u = Observed(p);
        bMade = true;
      }
      l.pOut->push_back(u);
      if (!bDetected)
        l.pOut->back().wFlags |= OF_UNDETECTED;
    }
  }
}

int ObserveParts(const Obs *) {
  return 1 + kSightBands;
}

void ObservePart(Obs *pObs, int nPart) {
  Obs &o = *pObs;
  const int nSlot = o.nSlot;
  if (nPart == 0) {
    for (CUnit *p = CUnit::GetPlayerUnitList(PLAYER_NEUTRAL); p != NULL; p = p->pPlayerUnitNext) {
      const WORD t = p->wType;
      if (p->pSprite == NULL || p->IsDead() || !((t >= T_MINERALS_1 && t <= T_MINERALS_3) || t == T_GEYSER))
        continue;
      if (SpriteSeenBy(p->pSprite, nSlot))
        o.resources.push_back(Observed(p));
    }
    return;
  }
  // the tiles in its sight, as the fog shows them to the player: VisionHxTileSeen's test, read
  // from the fog itself, whose stamps HxAiFrameEnd made first on the game's thread; a band of
  // rows a part
  const int nBand = nPart - 1;
  const int nW = static_cast<int>(gwMapWidth), nH = static_cast<int>(gwMapHeight);
  const int t0 = nW * (nH * nBand / kSightBands), t1 = nW * (nH * (nBand + 1) / kSightBands);
  if (nSlot < PLAYER_LOBBY_117) {
    const DWORD *pSquares = gpSquareMap;
    const DWORD dwBit = 1u << nSlot;
    for (int t = t0; t < t1; t++)
      o.sight[t] = (pSquares[t] & dwBit) == 0 ? 1 : 0;
  } else {
    const PlayerSet *pHidden = VisionHxHiddenRaw();
    for (int t = t0; t < t1; t++)
      o.sight[t] = pHidden != NULL && !pHidden[t].Has(nSlot) ? 1 : 0;
  }
}

// the parts joined: what it sees in the players' order
void ObserveEnd(Obs *pObs) {
  Obs &o = *pObs;
  size_t n = 0;
  for (const std::vector<ObsUnit> &v : o.seenBy)
    n += v.size();
  o.seen.reserve(n);
  for (std::vector<ObsUnit> &v : o.seenBy) {
    o.seen.insert(o.seen.end(), v.begin(), v.end());
    v.clear();
  }
}

void Observe(Obs *pObs, int nSlot, unsigned nFrame) {
  ObserveBegin(pObs, nSlot, nFrame);
  for (int s = 0; s < static_cast<int>(pObs->players.size()); s++)
    ObserveSeen(&pObs, 1, s);
  for (int k = 0; k < ObserveParts(pObs); k++)
    ObservePart(pObs, k);
  ObserveEnd(pObs);
}

void PlaceCodes(char *psz, size_t nSize) {
  size_t n = static_cast<size_t>(snprintf(psz, nSize, "placement tests (type/code: count):"));
  for (const auto &kv : g_placeCodes)
    if (n + 24 < nSize)
      n += static_cast<size_t>(snprintf(psz + n, nSize - n, " %u/%d:%u", kv.first.first, kv.first.second, kv.second));
}

void AnswerPlaces(Obs *pObs, const std::vector<PlaceAsk> &asks) {
  pObs->places.clear();
  const int nSlot = pObs->nSlot;
  for (const PlaceAsk &a : asks) {
    PlaceAnswer ans;
    ans.ask = a;
    if (!UnitTypeValid(a.wType)) {
      pObs->places.push_back(ans);
      continue;
    }
    CUnit *pBuilder = NULL;
    for (CUnit *p = CUnit::GetPlayerUnitList(nSlot); p != NULL && a.dwBuilder != 0; p = p->pPlayerUnitNext)
      if (static_cast<DWORD>(p->GetUnitID()) == a.dwBuilder) {
        pBuilder = p;
        break;
      }
    const TypeInfo &info = Type(a.wType);
    const int nW = info.nTileW > 0 ? info.nTileW : 1, nH = info.nTileH > 0 ? info.nTileH : 1;
    // candidates on a lattice a tile wider than the building, so neighbours keep a lane; a
    // building that takes an add-on keeps the add-on's tiles beside it too
    int nLaneW = nW + 1;
    const World &w = TheWorld();
    for (size_t t = 0; t < w.types.size(); t++) {
      const TypeInfo &ti = w.types[t];
      if (ti.bValid && (ti.dwFlags & UF_ADDON) != 0 && ti.nBuilders > 0 && ti.awBuilders[0] == a.wType) {
        nLaneW = nW + ti.nTileW + 1;
        break;
      }
    }
    // pylons apart, with room between them for what they power
    int nRowH = nH + 1;
    if (a.wType == T_PYLON) {
      nLaneW = 6;
      nRowH = 5;
    }
    struct Cand { long long q; int x, y; };
    std::vector<Cand> cands;
    const int r = a.nRadius;
    for (int dy = -r; dy <= r; dy++)
      for (int dx = -r; dx <= r; dx++) {
        const int tx = a.nTileX + dx, ty = a.nTileY + dy;
        if (r > 1 && ((tx % nLaneW) != 0 || (ty % nRowH) != 0))
          continue;
        cands.push_back({static_cast<long long>(dx) * dx + static_cast<long long>(dy) * dy, tx, ty});
      }
    std::stable_sort(cands.begin(), cands.end(), [](const Cand &x, const Cand &y) { return x.q < y.q; });
    for (const Cand &c : cands) {
      if (ans.tiles.size() >= 8)
        break;
      if (c.x < 0 || c.y < 0 || c.x + nW > static_cast<int>(gwMapWidth) || c.y + nH > static_cast<int>(gwMapHeight))
        continue;
      const int nCode = mtx_query_place_bldg(pBuilder, static_cast<BYTE>(nSlot), c.x, c.y, a.wType, 1, 0, 0, 0);
      ++g_placeCodes[{a.wType, nCode}];
      if (nCode != 0)
        continue;
      ans.tiles.push_back(c.x);
      ans.tiles.push_back(c.y);
    }
    if (ans.tiles.empty())
      ++g_placeCodes[{a.wType, a.dwBuilder != 0 && pBuilder == NULL ? -2 : -1}];
    pObs->places.push_back(ans);
  }
}

int AddonTileDX(WORD wAddon) {
  return ModRulesAddOnOffset(wAddon).x / 32;
}
int AddonTileDY(WORD wAddon) {
  return ModRulesAddOnOffset(wAddon).y / 32;
}

}  // namespace hxai
