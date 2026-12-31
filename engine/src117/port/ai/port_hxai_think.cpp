// port_hxai_think.cpp -- a Hyperion AI seat's mind: what it remembers between thoughts, and a
// thought, from one observation to its commands (port_hxai_seat.h).
//
// A thought reads its observation, its mind and the world, and nothing of the game. It works in
// whole numbers, takes random numbers from its own stream, breaks every tie by unit id, and its
// work is bounded by counts, so it gives the same commands wherever and whenever it runs.
//
// The parts of a thought, in the order they spend the seat's actions:
//   survey     counts, lists, its bases, the enemy it remembers
//   strategy   its style for now, the army's mix, what it counters
//   defence    an enemy at its bases: the army, or the workers when nothing else
//   economy    idle workers to minerals, gas, workers spread over the bases
//   production workers, supply, the army's units, research
//   building   what the tree needs, more production, bases, defences
//   army       squads in formation, attacks, several at once, retreats, joining allies
//   micro      siege, burrow, stim, interceptors and scarabs
//   scouting   a worker or an overlord to the starts, later a fast unit to the bases
#include <windows.h>
#include <stdio.h>
#include <string.h>
#include <algorithm>
#include <map>
#include <vector>

#include "port_hxai_seat.h"
#include "port_hxai_cmd.h"

namespace hxai {

namespace {

const unsigned kMinute = 24 * 60;  // frames at the fastest speed

long long D2(int ax, int ay, int bx, int by) {
  const long long dx = ax - bx, dy = ay - by;
  return dx * dx + dy * dy;
}

int ISqrt(long long v) {
  if (v <= 0)
    return 0;
  long long r = 0, bit = 1LL << 62;
  while (bit > v)
    bit >>= 2;
  while (bit != 0) {
    if (v >= r + bit) {
      v -= r + bit;
      r = (r >> 1) + bit;
    } else {
      r >>= 1;
    }
    bit >>= 2;
  }
  return static_cast<int>(r);
}

// ---- the races ----

struct Kit {
  WORD worker, depot, supply, gas, larva;
  WORD buildOrder;  // the placebox order its worker builds with
  WORD defenceGround, defenceAir, detector;
};

Kit KitOf(int nRace) {
  switch (nRace) {
  case RACE_TERRAN:
    return {T_SCV, T_COMMAND_CENTER, T_DEPOT_T, T_REFINERY, TYPE_NONE, ORD_BUILD_TERRAN, T_BUNKER, T_TURRET, T_TURRET};
  case RACE_PROTOSS:
    return {T_PROBE, T_NEXUS, T_PYLON, T_ASSIMILATOR, TYPE_NONE, ORD_BUILD_PROTOSS, T_CANNON, T_CANNON, T_CANNON};
  case RACE_ZERG:
    return {T_DRONE, T_HATCHERY, T_OVERLORD, T_EXTRACTOR, T_LARVA, ORD_BUILD_ZERG, T_SUNKEN, T_SPORE, T_SPORE};
  default:
    return {TYPE_NONE, TYPE_NONE, TYPE_NONE, TYPE_NONE, TYPE_NONE, ORD_BUILD_TERRAN, TYPE_NONE, TYPE_NONE, TYPE_NONE};
  }
}

bool IsDepot(WORD t) {
  return (Type(t).dwFlags & UF_DEPOT) != 0;
}
bool IsGasBuilding(WORD t) {
  return t == T_REFINERY || t == T_EXTRACTOR || t == T_ASSIMILATOR;
}
bool IsBuilding(WORD t) {
  return (Type(t).dwFlags & UF_BUILDING) != 0;
}
bool IsWorker(WORD t) {
  return (Type(t).dwFlags & UF_WORKER) != 0;
}
bool IsSupport(WORD t) {  // army units that do not fight in the line
  return t == T_OVERLORD || t == T_OBSERVER || t == T_DROPSHIP || t == T_SHUTTLE || t == T_MEDIC ||
         t == T_VESSEL || t == T_LARVA || t == T_EGG || t == T_COCOON || t == T_LURKER_EGG || t == T_INTERCEPTOR ||
         t == T_SCARAB || t == T_SPIDER_MINE || t == T_NUKE || t == T_QUEEN || t == T_DEFILER;
}
bool Fights(WORD t) {
  const TypeInfo &i = Type(t);
  return i.nGroundDps > 0 || i.nAirDps > 0 || t == T_HIGH_TEMPLAR || t == T_DARK_ARCHON;
}
bool IsArmy(const ObsUnit &u) {
  return !IsBuilding(u.wType) && !IsWorker(u.wType) && !IsSupport(u.wType) && Fights(u.wType);
}
bool IsMelee(WORD t) {
  const TypeInfo &i = Type(t);
  return i.nGroundDps > 0 && i.nGroundRange <= 64 && (i.dwFlags & UF_FLYER) == 0;
}
bool IsBackRow(WORD t) {
  return t == T_TANK || t == T_TANK_SIEGED || t == T_REAVER || t == T_HIGH_TEMPLAR || t == T_LURKER ||
         t == T_ARCHON || t == T_GUARDIAN || t == T_CARRIER || t == T_BATTLECRUISER;
}
bool IsFast(WORD t) {
  return t == T_VULTURE || t == T_ZERGLING || t == T_MUTALISK || t == T_DARK_TEMPLAR || t == T_WRAITH ||
         t == T_CORSAIR || t == T_SCOUT;
}

// ---- the styles ----

struct StyleKnobs {
  const char *pszName;
  int nWorkersPerField;   // tenths
  int nWorkersMax;
  int nExpandFirst;       // supply (whole) at which the first expansion is taken, 0 never early
  int nBasesMax;
  int nAttackSupply;      // army supply (whole) for the first attack
  int nAttackRatio;       // percent of the enemy's worth the army needs to attack
  int nRetreatRatio;      // percent below which a fighting squad falls back
  int nDefencesPerBase;   // static defences a base
  int nTierMax;           // 1 to 3
  int nAirPercent;        // of the mix
  bool bHarass;
  bool bAllIn;            // never falls back
  bool bWaves;            // attacks with what it has, again and again
};

const StyleKnobs kStyles[STYLES] = {
    // name        w/f  wmax exp bases asup ratio retr def tier air harass allin waves
    {"Adaptive",   25,  60,  22,  5,   40,  110,  60,  0,  3,   10, true,  false, false},
    {"Balanced",   25,  60,  26,  5,   44,  110,  60,  0,  3,   10, false, false, false},
    {"Rush",       15,  16,   0,  1,    6,   40,   0,  0,  1,    0, false, true,  true},
    {"Turtle",     25,  56,  34,  4,   90,  130,  70,  4,  3,   15, false, false, false},
    {"Boom",       28,  80,  14,  8,   70,  120,  65,  1,  3,   10, false, false, false},
    {"Tech",       25,  56,  30,  4,   60,  110,  60,  1,  3,   20, false, false, false},
    {"Air",        25,  56,  30,  4,   40,  100,  60,  1,  3,   80, true,  false, false},
    {"Swarm",      22,  50,  24,  5,   16,   70,  40,  0,  2,    0, false, false, true},
    {"Raider",     25,  60,  26,  5,   36,  100,  70,  0,  2,   20, true,  false, false},
    {"Fortress",   25,  50,  60,  3,  160,  160,  80,  8,  3,   20, false, false, false},
    {"Horde",      20,  40,  20,  4,    8,   50,  20,  0,  1,    0, false, false, true},
    {"Greed",      30, 100,  10, 10,  120,  140,  70,  2,  3,   10, false, false, false},
    {"Armada",     25,  56,  30,  4,   60,  110,  60,  1,  3,  100, true,  false, false},
};

}  // namespace

int Family(int nStyle) {
  switch (nStyle) {
  case STYLE_FORTRESS: return STYLE_TURTLE;
  case STYLE_HORDE: return STYLE_SWARM;
  case STYLE_GREED: return STYLE_BOOM;
  case STYLE_ARMADA: return STYLE_AIR;
  default: return nStyle;
  }
}

namespace {

// an opening's step: at this supply (whole), have this many of a type
struct Step { int nSupply; WORD wType; int nCount; };

std::vector<Step> Opening(int nRace, int nStyle, int nVsRace) {
  nStyle = Family(nStyle);
  switch (nRace) {
  case RACE_TERRAN:
    // against protoss: a factory early for tanks, a bunker, then a second factory
    if (nVsRace == RACE_PROTOSS && (nStyle == STYLE_BALANCED || nStyle == STYLE_TECH))
      return {{9, T_DEPOT_T, 1}, {11, T_BARRACKS, 1}, {12, T_REFINERY, 1}, {15, T_FACTORY, 1},
              {17, T_BUNKER, 1}, {20, T_FACTORY, 2}};
    switch (nStyle) {
    case STYLE_RUSH: return {{8, T_BARRACKS, 1}, {9, T_DEPOT_T, 1}, {10, T_BARRACKS, 2}, {12, T_BARRACKS, 3}};
    case STYLE_TURTLE: return {{9, T_DEPOT_T, 1}, {11, T_BARRACKS, 1}, {12, T_REFINERY, 1}, {14, T_BUNKER, 1},
                               {16, T_FACTORY, 1}, {18, T_ENGINEERING_BAY, 1}};
    case STYLE_BOOM: return {{9, T_DEPOT_T, 1}, {13, T_COMMAND_CENTER, 2}, {14, T_BARRACKS, 1}, {15, T_REFINERY, 1}};
    case STYLE_TECH: return {{9, T_DEPOT_T, 1}, {11, T_BARRACKS, 1}, {12, T_REFINERY, 1}, {15, T_FACTORY, 1},
                             {18, T_STARPORT, 1}};
    case STYLE_AIR: return {{9, T_DEPOT_T, 1}, {11, T_BARRACKS, 1}, {12, T_REFINERY, 1}, {14, T_FACTORY, 1},
                            {16, T_STARPORT, 1}, {20, T_STARPORT, 2}};
    case STYLE_SWARM: return {{9, T_DEPOT_T, 1}, {10, T_BARRACKS, 1}, {12, T_BARRACKS, 2}, {14, T_BARRACKS, 3}};
    case STYLE_RAIDER: return {{9, T_DEPOT_T, 1}, {11, T_BARRACKS, 1}, {12, T_REFINERY, 1}, {15, T_FACTORY, 1},
                               {19, T_FACTORY, 2}};
    default: return {{9, T_DEPOT_T, 1}, {11, T_BARRACKS, 1}, {13, T_BARRACKS, 2}, {15, T_REFINERY, 1}};
    }
  case RACE_PROTOSS:
    switch (nStyle) {
    case STYLE_RUSH: return {{8, T_PYLON, 1}, {9, T_GATEWAY, 1}, {10, T_GATEWAY, 2}, {13, T_GATEWAY, 3}};
    case STYLE_TURTLE: return {{8, T_PYLON, 1}, {10, T_FORGE, 1}, {11, T_CANNON, 1}, {12, T_GATEWAY, 1},
                               {13, T_ASSIMILATOR, 1}, {14, T_CANNON, 2}};
    case STYLE_BOOM: return {{8, T_PYLON, 1}, {11, T_FORGE, 1}, {12, T_NEXUS, 2}, {13, T_CANNON, 1},
                             {14, T_GATEWAY, 1}};
    case STYLE_TECH: return {{8, T_PYLON, 1}, {10, T_GATEWAY, 1}, {11, T_ASSIMILATOR, 1}, {13, T_CYBERNETICS, 1},
                             {16, T_CITADEL, 1}, {18, T_ARCHIVES, 1}};
    case STYLE_AIR: return {{8, T_PYLON, 1}, {10, T_GATEWAY, 1}, {11, T_ASSIMILATOR, 1}, {13, T_CYBERNETICS, 1},
                            {16, T_STARGATE, 1}, {20, T_STARGATE, 2}};
    case STYLE_SWARM: return {{8, T_PYLON, 1}, {10, T_GATEWAY, 1}, {12, T_GATEWAY, 2}, {14, T_GATEWAY, 3}};
    default: return {{8, T_PYLON, 1}, {10, T_GATEWAY, 1}, {12, T_ASSIMILATOR, 1}, {13, T_CYBERNETICS, 1},
                     {17, T_GATEWAY, 2}};
    }
  case RACE_ZERG:
    switch (nStyle) {
    case STYLE_RUSH: return {{5, T_SPAWNING_POOL, 1}};
    case STYLE_TURTLE: return {{9, T_OVERLORD, 2}, {12, T_SPAWNING_POOL, 1}, {12, T_HATCHERY, 2},
                               {13, T_EXTRACTOR, 1}};
    case STYLE_BOOM: return {{9, T_OVERLORD, 2}, {12, T_HATCHERY, 2}, {12, T_SPAWNING_POOL, 1},
                             {13, T_HATCHERY, 3}, {14, T_EXTRACTOR, 1}};
    case STYLE_TECH:
    case STYLE_AIR: return {{9, T_OVERLORD, 2}, {10, T_SPAWNING_POOL, 1}, {10, T_EXTRACTOR, 1}};
    case STYLE_SWARM: return {{9, T_SPAWNING_POOL, 1}, {9, T_OVERLORD, 2}, {11, T_HATCHERY, 2}};
    // the pool before the second hatchery: zerglings in time for an early attack
    default: return {{9, T_OVERLORD, 2}, {10, T_SPAWNING_POOL, 1}, {12, T_HATCHERY, 2}, {13, T_EXTRACTOR, 1}};
    }
  default:
    return {};
  }
}

struct Mix { WORD wType; int nWeight; };

// The army's mix for a race, style and tier, before counters.
std::vector<Mix> MixOf(int nRace, int nStyle, int nTier, int nVsRace) {
  // Armada: past its first tier a fleet of flyers alone
  if (nStyle == STYLE_ARMADA && nTier >= 2) {
    if (nRace == RACE_TERRAN)
      return nTier < 3 ? std::vector<Mix>{{T_WRAITH, 5}, {T_VALKYRIE, 2}}
                       : std::vector<Mix>{{T_BATTLECRUISER, 5}, {T_WRAITH, 2}, {T_VALKYRIE, 2}};
    if (nRace == RACE_PROTOSS)
      return nTier < 3 ? std::vector<Mix>{{T_CORSAIR, 3}, {T_SCOUT, 3}}
                       : std::vector<Mix>{{T_CARRIER, 6}, {T_CORSAIR, 2}, {T_ARBITER, 1}};
    if (nRace == RACE_ZERG)
      return nTier < 3 ? std::vector<Mix>{{T_MUTALISK, 6}, {T_SCOURGE, 2}}
                       : std::vector<Mix>{{T_MUTALISK, 4}, {T_GUARDIAN, 4}, {T_DEVOURER, 2}};
  }
  nStyle = Family(nStyle);
  switch (nRace) {
  case RACE_TERRAN:
    // against protoss: tanks and vultures, marines a few
    if (nVsRace == RACE_PROTOSS && (nStyle == STYLE_BALANCED || nStyle == STYLE_TURTLE || nStyle == STYLE_BOOM ||
                                    nStyle == STYLE_TECH))
      return nTier < 2 ? std::vector<Mix>{{T_MARINE, 5}, {T_VULTURE, 2}}
           : nTier < 3 ? std::vector<Mix>{{T_TANK, 4}, {T_VULTURE, 3}, {T_MARINE, 3}, {T_GOLIATH, 1}}
                       : std::vector<Mix>{{T_TANK, 4}, {T_VULTURE, 3}, {T_GOLIATH, 3}, {T_MARINE, 2}, {T_VESSEL, 1}};
    if (nStyle == STYLE_RUSH || nStyle == STYLE_SWARM)
      return nTier < 2 ? std::vector<Mix>{{T_MARINE, 8}} : std::vector<Mix>{{T_MARINE, 8}, {T_MEDIC, 2}, {T_FIREBAT, 1}};
    if (nStyle == STYLE_AIR)
      return nTier < 2 ? std::vector<Mix>{{T_MARINE, 4}, {T_WRAITH, 4}}
           : nTier < 3 ? std::vector<Mix>{{T_WRAITH, 4}, {T_GOLIATH, 2}, {T_VALKYRIE, 1}}
                       : std::vector<Mix>{{T_BATTLECRUISER, 4}, {T_WRAITH, 2}, {T_GOLIATH, 2}, {T_VALKYRIE, 1}};
    if (nStyle == STYLE_RAIDER)
      return nTier < 2 ? std::vector<Mix>{{T_MARINE, 3}, {T_VULTURE, 4}}
                       : std::vector<Mix>{{T_VULTURE, 5}, {T_TANK, 2}, {T_GOLIATH, 2}, {T_WRAITH, 1}};
    return nTier < 2 ? std::vector<Mix>{{T_MARINE, 6}, {T_FIREBAT, 1}}
         : nTier < 3 ? std::vector<Mix>{{T_MARINE, 5}, {T_MEDIC, 1}, {T_TANK, 3}, {T_GOLIATH, 2}, {T_VULTURE, 1}}
                     : std::vector<Mix>{{T_TANK, 3}, {T_GOLIATH, 3}, {T_MARINE, 3}, {T_MEDIC, 1},
                                        {T_BATTLECRUISER, 1}, {T_VESSEL, 1}};
  case RACE_PROTOSS:
    if (nStyle == STYLE_RUSH || nStyle == STYLE_SWARM)
      return nTier < 2 ? std::vector<Mix>{{T_ZEALOT, 8}} : std::vector<Mix>{{T_ZEALOT, 6}, {T_DRAGOON, 3}};
    if (nStyle == STYLE_AIR)
      return nTier < 2 ? std::vector<Mix>{{T_ZEALOT, 2}, {T_DRAGOON, 2}, {T_CORSAIR, 3}}
           : nTier < 3 ? std::vector<Mix>{{T_CORSAIR, 2}, {T_SCOUT, 2}, {T_DRAGOON, 2}}
                       : std::vector<Mix>{{T_CARRIER, 5}, {T_CORSAIR, 2}, {T_DRAGOON, 2}, {T_ARBITER, 1}};
    if (nStyle == STYLE_RAIDER || nStyle == STYLE_TECH)
      return nTier < 2 ? std::vector<Mix>{{T_ZEALOT, 3}, {T_DRAGOON, 3}}
           : nTier < 3 ? std::vector<Mix>{{T_ZEALOT, 3}, {T_DRAGOON, 3}, {T_DARK_TEMPLAR, 2}, {T_REAVER, 1}}
                       : std::vector<Mix>{{T_ZEALOT, 3}, {T_DRAGOON, 3}, {T_HIGH_TEMPLAR, 2}, {T_DARK_TEMPLAR, 1},
                                          {T_REAVER, 1}, {T_CARRIER, 1}};
    return nTier < 2 ? std::vector<Mix>{{T_ZEALOT, 4}, {T_DRAGOON, 3}}
         : nTier < 3 ? std::vector<Mix>{{T_ZEALOT, 3}, {T_DRAGOON, 4}, {T_REAVER, 1}, {T_HIGH_TEMPLAR, 1}}
                     : std::vector<Mix>{{T_ZEALOT, 3}, {T_DRAGOON, 3}, {T_HIGH_TEMPLAR, 2}, {T_CARRIER, 2},
                                        {T_ARBITER, 1}};
  case RACE_ZERG:
    if (nStyle == STYLE_RUSH)
      return {{T_ZERGLING, 10}};
    if (nStyle == STYLE_SWARM)
      return nTier < 2 ? std::vector<Mix>{{T_ZERGLING, 10}} : std::vector<Mix>{{T_ZERGLING, 8}, {T_HYDRALISK, 4}};
    if (nStyle == STYLE_AIR || nStyle == STYLE_RAIDER)
      return nTier < 2 ? std::vector<Mix>{{T_ZERGLING, 6}, {T_HYDRALISK, 2}}
           : nTier < 3 ? std::vector<Mix>{{T_MUTALISK, 6}, {T_SCOURGE, 2}, {T_ZERGLING, 3}}
                       : std::vector<Mix>{{T_MUTALISK, 4}, {T_GUARDIAN, 3}, {T_DEVOURER, 1}, {T_SCOURGE, 1}};
    return nTier < 2 ? std::vector<Mix>{{T_ZERGLING, 6}, {T_HYDRALISK, 3}}
         : nTier < 3 ? std::vector<Mix>{{T_HYDRALISK, 5}, {T_ZERGLING, 4}, {T_LURKER, 2}, {T_MUTALISK, 2}}
                     : std::vector<Mix>{{T_ULTRALISK, 2}, {T_HYDRALISK, 3}, {T_ZERGLING, 4}, {T_LURKER, 2},
                                        {T_GUARDIAN, 1}};
  default:
    return {};
  }
}

// What a StarCraft game makes in place of a unit of the expansion's; any other unit itself.
WORD WithoutExpansion(WORD wType) {
  switch (wType) {
  case T_MEDIC: return T_FIREBAT;
  case T_VALKYRIE: return T_WRAITH;
  case T_CORSAIR: return T_SCOUT;
  case T_DARK_TEMPLAR: return T_DRAGOON;
  case T_LURKER: return T_HYDRALISK;
  case T_DEVOURER: return T_MUTALISK;
  default: return wType;
  }
}

// the first upgrade of the expansion's
const WORD kUpgradeExpansion = 47;

// research and upgrades: what, where, what else it needs, for which unit
struct Study { BYTE bRace; bool bTech; WORD wId; WORD wAt; WORD wNeed; WORD wFor; BYTE bTier; BYTE bMax; };
const Study kStudies[] = {
    {RACE_TERRAN, true, 0, T_ACADEMY, TYPE_NONE, T_MARINE, 1, 1},          // stim packs
    {RACE_TERRAN, false, 16, T_ACADEMY, TYPE_NONE, T_MARINE, 1, 1},        // U-238 shells
    {RACE_TERRAN, true, 5, T_MACHINE_SHOP, TYPE_NONE, T_TANK, 1, 1},       // siege mode
    {RACE_TERRAN, false, 17, T_MACHINE_SHOP, TYPE_NONE, T_VULTURE, 2, 1},  // ion thrusters
    {RACE_TERRAN, true, 3, T_MACHINE_SHOP, TYPE_NONE, T_VULTURE, 2, 1},    // spider mines
    {RACE_TERRAN, false, 54, T_MACHINE_SHOP, T_ARMORY, T_GOLIATH, 2, 1},   // charon boosters
    {RACE_TERRAN, false, 7, T_ENGINEERING_BAY, TYPE_NONE, T_MARINE, 2, 3}, // infantry weapons
    {RACE_TERRAN, false, 0, T_ENGINEERING_BAY, TYPE_NONE, T_MARINE, 3, 3}, // infantry armour
    {RACE_TERRAN, false, 8, T_ARMORY, TYPE_NONE, T_TANK, 2, 3},            // vehicle weapons
    {RACE_TERRAN, false, 1, T_ARMORY, TYPE_NONE, T_GOLIATH, 3, 3},         // vehicle plating
    {RACE_TERRAN, false, 9, T_ARMORY, TYPE_NONE, T_WRAITH, 2, 3},          // ship weapons
    {RACE_PROTOSS, false, 33, T_CYBERNETICS, TYPE_NONE, T_DRAGOON, 1, 1},  // singularity charge
    {RACE_PROTOSS, false, 34, T_CITADEL, TYPE_NONE, T_ZEALOT, 2, 1},       // leg enhancements
    {RACE_PROTOSS, false, 13, T_FORGE, TYPE_NONE, T_ZEALOT, 2, 3},         // ground weapons
    {RACE_PROTOSS, false, 5, T_FORGE, TYPE_NONE, T_DRAGOON, 3, 3},         // ground armour
    {RACE_PROTOSS, false, 15, T_FORGE, TYPE_NONE, TYPE_NONE, 3, 3},        // plasma shields
    {RACE_PROTOSS, true, 19, T_ARCHIVES, TYPE_NONE, T_HIGH_TEMPLAR, 2, 1}, // psionic storm
    {RACE_PROTOSS, false, 43, T_FLEET_BEACON, TYPE_NONE, T_CARRIER, 2, 1}, // carrier capacity
    {RACE_PROTOSS, false, 36, T_SUPPORT_BAY, TYPE_NONE, T_REAVER, 2, 1},   // reaver capacity
    {RACE_PROTOSS, false, 14, T_CYBERNETICS, TYPE_NONE, T_CORSAIR, 2, 3},  // air weapons
    {RACE_ZERG, false, 27, T_SPAWNING_POOL, TYPE_NONE, T_ZERGLING, 1, 1},  // metabolic boost
    {RACE_ZERG, false, 29, T_HYDRA_DEN, T_LAIR, T_HYDRALISK, 2, 1},        // muscular augments
    {RACE_ZERG, false, 30, T_HYDRA_DEN, TYPE_NONE, T_HYDRALISK, 2, 1},     // grooved spines
    {RACE_ZERG, true, 32, T_HYDRA_DEN, T_LAIR, T_LURKER, 2, 1},            // lurker aspect
    {RACE_ZERG, false, 10, T_EVO_CHAMBER, TYPE_NONE, T_ZERGLING, 2, 3},    // melee attacks
    {RACE_ZERG, false, 11, T_EVO_CHAMBER, TYPE_NONE, T_HYDRALISK, 2, 3},   // missile attacks
    {RACE_ZERG, false, 3, T_EVO_CHAMBER, TYPE_NONE, TYPE_NONE, 3, 3},      // carapace
    {RACE_ZERG, false, 12, T_SPIRE, TYPE_NONE, T_MUTALISK, 2, 3},          // flyer attacks
    {RACE_ZERG, false, 28, T_SPAWNING_POOL, T_HIVE, T_ZERGLING, 3, 1},     // adrenal glands
    {RACE_ZERG, false, 52, T_ULTRA_CAVERN, TYPE_NONE, T_ULTRALISK, 3, 1},  // chitinous plating
    {RACE_ZERG, false, 53, T_ULTRA_CAVERN, TYPE_NONE, T_ULTRALISK, 3, 1},  // anabolic synthesis
};

// ---- the mind ----

struct Seen {
  WORD wType;
  BYTE bOwner;
  int nX, nY;
  unsigned nFrame;
  bool bBuilding;
  bool bAir;  // a flyer, or a building lifted off
};

enum SquadState { SQ_GATHER, SQ_ADVANCE, SQ_ENGAGE, SQ_RETREAT, SQ_DEFEND, SQ_CONTAIN };
enum SquadKind { SK_MAIN, SK_SECOND, SK_HARASS };

struct Squad {
  int nKind = SK_MAIN;
  int nState = SQ_GATHER;
  std::vector<DWORD> units;
  int nTargetX = -1, nTargetY = -1;
  unsigned nSince = 0;     // the frame the state began
  unsigned nOrdered = 0;   // the frame it was last ordered
  int nCenterX = 0, nCenterY = 0, nValue = 0, nCount = 0;
  bool bHunt = false;      // its target a place to look at, no enemy known there
  int nViaX = -1, nViaY = -1;  // a way round to its target, taken first; -1 none
};

struct Pending {
  WORD wType;
  int nTileX, nTileY;
  DWORD dwWorker;
  unsigned nFrame;
};

}  // namespace

struct Mind {
  int nSlot = 0;
  int nChosenStyle = STYLE_ADAPTIVE;
  int nStyle = STYLE_BALANCED;  // what it plays as now
  unsigned long long qRand = 1;
  int nApm = 600;
  long long qTokens = 40000;    // actions, in thousandths
  unsigned nLastFrame = 0;
  bool bStarted = false;
  int nMainBase = -1;
  std::vector<BYTE> owned;      // by world base: it has a depot there
  std::map<DWORD, Seen> enemy;  // the others' units it saw, by id
  std::vector<BYTE> startChecked;
  int nEnemyMainX = -1, nEnemyMainY = -1;
  DWORD dwScout = 0;
  unsigned nScoutSince = 0;
  unsigned nNextLateScout = 0;
  int nWorkerScouts = 0;  // workers sent to scout: one or two a game, not one after another
  int nSiteTurn = 0;      // which held base buildings go to, see SiteBase
  int nPowerTurn = 0;     // which pylon a building that needs power goes by, the next when one had no room
  int nPowerMissed = 0;   // its asks with no room since one was placed: four, and a pylon more
  bool bPylonWanted = false;
  bool bHolding = false;  // the last thought held for the first waves, see Produce
  unsigned nGasSince = 0;  // the frame it last had 150 gas or more
  // by bunker, the infantry sent into it and the frame each was sent
  std::map<DWORD, std::vector<std::pair<DWORD, unsigned>>> bunkered;
  unsigned nSiteSince = 0;
  unsigned nReserveOrdered = 0;  // new units last sent to the rally while the army is out
  unsigned nResumed = 0;         // a worker last sent to an unfinished building
  // morphs and add-ons ordered in the last ten seconds, counted as being made: a building
  // mutating is not always told from one that is not
  std::vector<std::pair<WORD, unsigned>> morphs;
  int nBadGasX = -1, nBadGasY = -1;  // a geyser's tile it could not build on, until then
  unsigned nBadGasUntil = 0;
  std::vector<unsigned> baseSeen;  // by world base: the frame its units last had it in sight
  std::vector<unsigned> cellSeen;  // the same by cell of 4 by 4 tiles, nCellsX a row
  int nCellsX = 0;
  bool bEnemyFloats = false;       // an enemy building it knows of is lifted off
  unsigned nGroundTarget = 0;  // the frame an enemy building its ground army can reach was last known
  bool bNeedAir = false;       // flyers wanted: islands to look at, or the rest out of the ground's reach
  int nAirWeight = 0;          // their share of the mix: a few to look, many to hunt
  struct GaveUp { int nX, nY; unsigned nFrame; };
  std::vector<GaveUp> givenUp;  // targets out of reach, kept three minutes
  std::vector<Pending> pending;
  int nTag = 0;
  Squad squads[3];
  size_t nOpeningStep = 0;
  int nVsRace = -1;  // the enemy's race its openings and mix answer, -1 not yet known
  int nTier = 1;
  // what it learned of its enemies
  int nEnemyAir = 0, nEnemyGround = 0, nEnemyArmy = 0;
  int nEnemyPeak = 0;          // the most it has seen the enemy's army worth
  unsigned nEnemyPeakFrame = 0;
  int nEnemyGuess = 0;         // what it guesses the enemy has by now, see Remember
  int nEnemyPerMinute = 0;     // and what it guesses the enemy adds a minute
  bool bEnemyCloak = false;
  bool bEnemyRushed = false;
  int nAttacks = 0;
  int nPincers = 0;
  int nLostFights = 0;
  unsigned nLastStyleCheck = 0;
  unsigned nStyleSince = 0;
  int nWantStyle = -1;
  // its placements: asked, answered with no place, given to a worker
  int nAsked = 0, nNoPlace = 0, nPlaced = 0;
  int nLapsed = 0;          // placed, and never begun
  WORD wLastLapsed = 0;
  WORD wLastNoPlace = TYPE_NONE;
  int nNoPlaceX = -1, nNoPlaceY = -1;  // its ask's tile
  std::map<WORD, unsigned> noPlaceUntil;  // a type with no place is asked again a second later
  std::vector<unsigned> badBaseUntil;  // by world base: no place for its depot until then
  int nShort = 0;  // thoughts that came to production with no action left
  int nHelpX = -1, nHelpY = -1;
  std::vector<DWORD> selection;  // what its last command was given to, sorted
  long long qActions = 0;        // every action it took
  long long qReportActions = 0;  // and at the log's last line, at this frame
  unsigned nReportFrame = 0;
  // how it stood at its last thought, for the log
  struct Report {
    unsigned nFrame = 0;
    int nMinerals = 0, nGas = 0, nSupplyUsed = 0, nSupplyMax = 0;
    int nWorkers = 0, nArmy = 0, nArmyValue = 0, nBases = 0, nThreat = 0, nActions = 0;
    int nFreeMinerals = 0, nFreeGas = 0;  // what the thought left after it spent and kept back
    int nIdle = 0, nProducers = 0;        // army producers done, and those with nothing to make
    int nArmyMade = 0, nArmyWhy = 0;      // units of the mix ordered, and why the first one tried was not
    int nTargetX = -1, nTargetY = -1;     // the main squad's, in tiles
    int nKnown = 0, nKnownAir = 0;        // enemy buildings it remembers, and those lifted off
    int nAirWeight = 0;                   // flyers' share of the mix it wants
    int anState[3] = {}, anCount[3] = {};
    std::vector<WORD> wants;
    std::vector<std::pair<WORD, int>> buildings;  // type, made and being made
  } report;
};

namespace {

unsigned Rand(Mind *m) {
  m->qRand = m->qRand * 6364136223846793005ULL + 1442695040888963407ULL;
  return static_cast<unsigned>(m->qRand >> 33);
}

// One thought's working state.
class Thinker {
public:
  Thinker(Mind *pMind, const Obs &obs, Thought *pOut, int nActions)
      : m(*pMind), o(obs), out(*pOut), ord(obs, &pOut->cmds, nActions, pMind->selection), kit(KitOf(obs.nRace)),
        style(kStyles[pMind->nStyle]) {}

  void Run() {
    Survey();
    Strategy();
    Defend();
    // production has first claim on the actions, then the workers, then the army
    if (!ord.Can())
      ++m.nShort;
    Produce();
    Build();
    Resume();
    Economy();
    Bunkers();
    Army();
    Micro();
    Scout();
    Post();
  }

  Orders &Ord() { return ord; }

private:
  Mind &m;
  const Obs &o;
  Thought &out;
  Orders ord;
  Kit kit;
  const StyleKnobs &style;

  // the survey's
  std::map<WORD, int> have, making;  // complete; being made, placed or queued
  std::vector<const ObsUnit *> workers, army, larvae, depots, gases, buildings, idleWorkers;
  // the army by id, and the enemy it remembers by 256-pixel cell: made at their first use in a
  // thought, after which neither changes
  mutable std::vector<std::pair<DWORD, const ObsUnit *>> armyById;
  struct Near { int nX, nY, nValue; };
  mutable std::vector<Near> nearList;
  mutable std::vector<int> nearStart;  // by cell, its first in nearList; one more at the end
  mutable int nNearCellsX = 0, nNearCellsY = 0;
  mutable bool bNearMade = false;
  int nSupplyFree = 0, nSupplyComing = 0;
  int nArmySupply = 0, nArmyValue = 0;
  // why MakeUnits made nothing: WHY_ names; and the army's count and reason this thought
  int nWhy = 0, nArmyMade = 0, nArmyWhy = 0;
  int nMinerals = 0, nGas = 0;  // what is left to spend this thought
  int nHomeX = 0, nHomeY = 0;   // the main depot
  int nRallyX = 0, nRallyY = 0;
  int nFrontX = 0, nFrontY = 0;  // its base nearest the enemy
  std::vector<int> threatX, threatY;
  int nThreatValue = 0, nThreatX = -1, nThreatY = -1;
  bool bAskedPlace = false;

  int Have(WORD t) const { auto i = have.find(t); return i == have.end() ? 0 : i->second; }
  int Making(WORD t) const { auto i = making.find(t); return i == making.end() ? 0 : i->second; }
  int Total(WORD t) const { return Have(t) + Making(t); }

  // what is kept for other things can leave a balance below nothing: a cost of nothing is met
  bool Has(int nMin, int nG) const {
    return (nMin == 0 || nMinerals >= nMin) && (nG == 0 || nGas >= nG);
  }
  bool Afford(WORD t) const {
    const TypeInfo &i = Type(t);
    return Has(i.nMinerals, i.nGas) && (i.nSupplyUsed == 0 || nSupplyFree >= i.nSupplyUsed);
  }
  void Spend(WORD t) {
    const TypeInfo &i = Type(t);
    nMinerals -= i.nMinerals;
    nGas -= i.nGas;
    nSupplyFree -= i.nSupplyUsed * ((i.dwFlags & UF_TWO_IN_EGG) != 0 ? 2 : 1);
  }
  void Reserve(int nMin, int nG) {
    nMinerals -= nMin;
    nGas -= nG;
  }

  // ---- survey ----

  void Survey() {
    nMinerals = o.nMinerals;
    nGas = o.nGas;
    const World &w = TheWorld();
    if (m.owned.size() != w.bases.size())
      m.owned.assign(w.bases.size(), 0);
    if (m.startChecked.size() != w.startX.size())
      m.startChecked.assign(w.startX.size(), 0);
    for (const ObsUnit &u : o.own) {
      const bool bDone = (u.wFlags & OF_COMPLETE) != 0;
      if (u.wType == T_EGG || u.wType == T_COCOON || u.wType == T_LURKER_EGG) {
        if (u.wMaking != TYPE_NONE)
          making[u.wMaking] += (Type(u.wMaking).dwFlags & UF_TWO_IN_EGG) != 0 ? 2 : 1;
        continue;
      }
      if (bDone)
        ++have[u.wType];
      else
        ++making[u.wType];
      if (u.wMaking != TYPE_NONE && IsBuilding(u.wType) && !IsBuilding(u.wMaking))
        ++making[u.wMaking];
      if (u.wType == kit.larva) {
        larvae.push_back(&u);
      } else if (IsWorker(u.wType)) {
        if (bDone && (u.wFlags & OF_LOADED) == 0) {
          workers.push_back(&u);
          if ((u.wFlags & OF_IDLE) != 0 && !Building(u.dwId))
            idleWorkers.push_back(&u);
        }
      } else if (IsBuilding(u.wType)) {
        buildings.push_back(&u);
        // a lair or a hive mutating is still its hatchery
        if (IsDepot(u.wType) && (bDone || u.wType == T_LAIR || u.wType == T_HIVE))
          depots.push_back(&u);
        if (bDone && IsGasBuilding(u.wType))
          gases.push_back(&u);
        if (!bDone)
          nSupplyComing += Type(u.wType).nSupplyMade;
      } else if (bDone && IsArmy(u)) {
        if ((u.wFlags & OF_LOADED) == 0)  // in a bunker or a transport: no squad's
          army.push_back(&u);
        nArmySupply += Type(u.wType).nSupplyUsed;
        nArmyValue += Type(u.wType).nValue;
      }
      if (!bDone && !IsBuilding(u.wType))
        nSupplyComing += Type(u.wType).nSupplyMade;
    }
    for (const auto &kv : making)
      if (kv.first == kit.supply && !IsBuilding(kit.supply))
        nSupplyComing += 0;  // overlords in eggs are counted below
    if (kit.supply == T_OVERLORD)
      nSupplyComing += Making(T_OVERLORD) * Type(T_OVERLORD).nSupplyMade;
    // placed but not yet begun: count them as being made, and forget what is overdue
    std::vector<Pending> keep;
    for (const Pending &p : m.pending) {
      bool bBegun = false;
      for (const ObsUnit *b : buildings)
        if (b->wType == p.wType && (b->nX / 32) >= p.nTileX - 1 && (b->nX / 32) <= p.nTileX + 5 &&
            (b->nY / 32) >= p.nTileY - 1 && (b->nY / 32) <= p.nTileY + 4)
          bBegun = true;
      if (bBegun)
        continue;
      // never begun: overdue, or its worker gone, idle or back at work a while after it was sent
      const ObsUnit *pWorker = NULL;
      for (const ObsUnit &u : o.own)
        if (u.dwId == p.dwWorker)
          pWorker = &u;
      const bool bLapsed = o.nFrame - p.nFrame > 24 * 40 ||
                           (o.nFrame - p.nFrame > 24 * 3 &&
                            (pWorker == NULL || (pWorker->wFlags & (OF_IDLE | OF_GATHERING | OF_GAS)) != 0));
      if (bLapsed) {
        ++m.nLapsed;
        m.wLastLapsed = p.wType;
        if (!IsDepot(p.wType) && p.wType != kit.gas && o.nFrame >= m.nSiteSince + 40 * 24) {
          ++m.nSiteTurn;  // the site may be in the way of the army or out of reach: the next one
          m.nSiteSince = o.nFrame;
        }
        continue;
      }
      keep.push_back(p);
      ++making[p.wType];
      if (!IsBuilding(kit.supply) || p.wType != kit.supply)
        ;
      else
        nSupplyComing += Type(p.wType).nSupplyMade;
      Reserve(Type(p.wType).nMinerals, Type(p.wType).nGas);
    }
    m.pending.swap(keep);
    std::vector<std::pair<WORD, unsigned>> morphs;
    for (const auto &e : m.morphs)
      if (o.nFrame - e.second < 24 * 10) {
        morphs.push_back(e);
        ++making[e.first];
      }
    m.morphs.swap(morphs);
    nSupplyFree = o.nSupplyMax - o.nSupplyUsed;
    if (o.nGas >= 150)
      m.nGasSince = o.nFrame;
    // an ally's start is not looked for: its depot there, seen
    for (const ObsUnit &u : o.seen)
      if (IsDepot(u.wType) && u.bOwner < o.players.size() && o.players[u.bOwner].bRelation == REL_ALLY)
        for (size_t s = 0; s < w.startX.size() && s < m.startChecked.size(); s++)
          if (D2(u.nX, u.nY, w.startX[s], w.startY[s]) < 10LL * 32 * 10 * 32)
            m.startChecked[s] = 1;
    // the bases it holds
    for (size_t b = 0; b < w.bases.size(); b++) {
      m.owned[b] = 0;
      for (const ObsUnit *d : buildings)
        if (IsDepot(d->wType) && D2(d->nX, d->nY, w.bases[b].nX, w.bases[b].nY) < 6LL * 32 * 6 * 32)
          m.owned[b] = 1;
    }
    if (!m.bStarted) {
      m.bStarted = true;
      long long qBest = -1;
      for (const ObsUnit *d : buildings)
        if (IsDepot(d->wType))
          for (size_t b = 0; b < w.bases.size(); b++) {
            const long long q = D2(d->nX, d->nY, w.bases[b].nX, w.bases[b].nY);
            if (qBest < 0 || q < qBest) {
              qBest = q;
              m.nMainBase = static_cast<int>(b);
            }
          }
      for (size_t s = 0; s < w.startX.size(); s++)
        for (const ObsUnit *d : buildings)
          if (IsDepot(d->wType) && D2(d->nX, d->nY, w.startX[s], w.startY[s]) < 10LL * 32 * 10 * 32)
            m.startChecked[s] = 1;
    }
    if (m.nMainBase >= 0 && m.nMainBase < static_cast<int>(w.bases.size())) {
      nHomeX = w.bases[m.nMainBase].nX;
      nHomeY = w.bases[m.nMainBase].nY;
    } else if (!depots.empty()) {
      nHomeX = depots[0]->nX;
      nHomeY = depots[0]->nY;
    } else if (!o.own.empty()) {
      nHomeX = o.own[0].nX;
      nHomeY = o.own[0].nY;
    }
    Remember();
    Rally();
  }

  bool Building(DWORD dwWorker) const {
    for (const Pending &p : m.pending)
      if (p.dwWorker == dwWorker)
        return true;
    return false;
  }

  bool Enemy(int nOwner) const {
    return nOwner >= 0 && nOwner < static_cast<int>(o.players.size()) && o.players[nOwner].bRelation == REL_ENEMY;
  }

  // whether a point's tile is in the seat's sight now
  bool InSight(int nX, int nY) const {
    const int tx = nX / 32, ty = nY / 32, nW = TheWorld().nMapW, nH = TheWorld().nMapH;
    if (nX < 0 || nY < 0 || tx >= nW || ty >= nH || o.sight.size() < static_cast<size_t>(nW) * nH)
      return false;
    return o.sight[static_cast<size_t>(ty) * nW + tx] != 0;
  }

  // the enemy it remembers: what it sees now, and what it saw where it no longer looks
  void Remember() {
    const int kCell = 128;
    const int nCellsX = TheWorld().nMapW * 32 / kCell + 1, nCellsY = TheWorld().nMapH * 32 / kCell + 1;
    // a cell is looked at while its middle tile is in sight
    std::vector<BYTE> looked(static_cast<size_t>(nCellsX) * nCellsY, 0);
    for (int cy = 0; cy < nCellsY; cy++)
      for (int cx = 0; cx < nCellsX; cx++)
        looked[static_cast<size_t>(cy) * nCellsX + cx] = InSight(cx * kCell + 64, cy * kCell + 64) ? 1 : 0;
    // when each cell and each base was last in its units' sight
    if (m.cellSeen.size() != looked.size()) {
      m.cellSeen.assign(looked.size(), 0);
      m.nCellsX = nCellsX;
    }
    for (size_t c = 0; c < looked.size(); c++)
      if (looked[c])
        m.cellSeen[c] = o.nFrame;
    const World &w = TheWorld();
    if (m.baseSeen.size() != w.bases.size())
      m.baseSeen.assign(w.bases.size(), 0);
    for (size_t b = 0; b < w.bases.size(); b++)
      if (InSight(w.bases[b].nX, w.bases[b].nY))
        m.baseSeen[b] = o.nFrame;
    std::vector<DWORD> now;
    m.nEnemyAir = m.nEnemyGround = 0;
    for (const ObsUnit &u : o.seen) {
      if (!Enemy(u.bOwner))
        continue;
      now.push_back(u.dwId);
      m.enemy[u.dwId] = {u.wType, u.bOwner, u.nX, u.nY, o.nFrame, IsBuilding(u.wType), (u.wFlags & OF_AIR) != 0};
      if ((u.wFlags & (OF_CLOAKED | OF_BURROWED)) != 0 || (Type(u.wType).dwFlags & UF_PERMACLOAK) != 0 ||
          u.wType == T_LURKER || u.wType == T_DARK_TEMPLAR)
        m.bEnemyCloak = true;
    }
    std::sort(now.begin(), now.end());
    for (auto i = m.enemy.begin(); i != m.enemy.end();) {
      const Seen &s = i->second;
      const bool bLooked = InSight(s.nX, s.nY);  // its place in sight, and it is not there
      const bool bGone = (!std::binary_search(now.begin(), now.end(), i->first) && bLooked && o.nFrame - s.nFrame > 48) ||
                         (!s.bBuilding && o.nFrame - s.nFrame > 3 * kMinute) || !Enemy(s.bOwner) ||
                         !o.players[s.bOwner].bPlaying;
      if (bGone) {
        i = m.enemy.erase(i);
        continue;
      }
      if (!s.bBuilding && !IsWorker(s.wType) && Fights(s.wType)) {
        if ((Type(s.wType).dwFlags & UF_FLYER) != 0)
          m.nEnemyAir += Type(s.wType).nValue;
        else
          m.nEnemyGround += Type(s.wType).nValue;
      }
      if (IsDepot(s.wType) && m.nEnemyMainX < 0) {
        m.nEnemyMainX = s.nX;
        m.nEnemyMainY = s.nY;
      }
      ++i;
    }
    m.nEnemyArmy = m.nEnemyAir + m.nEnemyGround;
    m.bEnemyFloats = false;
    for (const auto &kv : m.enemy)
      m.bEnemyFloats = m.bEnemyFloats || (kv.second.bBuilding && kv.second.bAir);
    // buildings on its own ground, or lifted off it: what its ground army can reach
    const int nHomeArea = AreaAt(nHomeX, nHomeY);
    bool bIsland = false;  // an enemy building known on other ground
    for (const auto &kv : m.enemy)
      if (kv.second.bBuilding) {
        const int a = AreaAt(kv.second.nX, kv.second.nY);
        if (nHomeArea == 0 || a == nHomeArea || a == 0)
          m.nGroundTarget = o.nFrame;
        else
          bIsland = true;
      }
    if (bIsland || (o.nFrame > 15 * kMinute && o.nFrame - m.nGroundTarget > 4 * kMinute))
      m.nAirWeight = 6;
    // bases on other ground: a few flyers from ten minutes on, kept to look at and clear them,
    // with room for them in the supply (Room); the weight only grows
    for (size_t b = 0; b < w.bases.size() && m.nAirWeight < 2 && o.nFrame > 10 * kMinute; b++) {
      const int a = AreaAt(w.bases[b].nX, w.bases[b].nY);
      if (a != 0 && nHomeArea != 0 && a != nHomeArea)
        m.nAirWeight = 2;
    }
    m.bNeedAir = m.nAirWeight > 0;
    // what the enemy has by now, as a person would guess it: the most it was seen with, less a
    // tenth a minute for what it has lost since, and what a player of its race adds a minute,
    // as the classic computers were measured; never less than what it sees
    int nPeak = m.nEnemyPeak * (10 - (std::min)(static_cast<int>((o.nFrame - m.nEnemyPeakFrame) / kMinute), 10)) / 10;
    if (m.nEnemyArmy > 0 && m.nEnemyArmy >= nPeak) {
      m.nEnemyPeak = nPeak = m.nEnemyArmy;
      m.nEnemyPeakFrame = o.nFrame;
    }
    int nEnemies = 0, nPerMinute = 0;
    for (const ObsPlayer &p : o.players)
      if (p.bRelation == REL_ENEMY && p.bPlaying) {
        ++nEnemies;
        nPerMinute += p.bRace == RACE_PROTOSS ? 250 : p.bRace == RACE_ZERG ? 110 : p.bRace == RACE_TERRAN ? 70 : 120;
      }
    m.nEnemyPerMinute = nPerMinute;
    const unsigned nFrom = m.nEnemyPeakFrame > 3 * kMinute ? m.nEnemyPeakFrame : 3 * kMinute;
    const int nGrowth = o.nFrame > nFrom ? static_cast<int>((o.nFrame - nFrom) * nPerMinute / kMinute) : 0;
    m.nEnemyGuess = (std::max)(m.nEnemyArmy, (std::min)(nPeak + nGrowth, nPeak * 2 + 800 * nEnemies));
    // the enemy's main: forgotten when its buildings there are gone
    if (m.nEnemyMainX >= 0) {
      bool bStill = false;
      for (const auto &kv : m.enemy)
        if (kv.second.bBuilding && D2(kv.second.nX, kv.second.nY, m.nEnemyMainX, m.nEnemyMainY) < 16LL * 32 * 16 * 32)
          bStill = true;
      if (!bStill)
        m.nEnemyMainX = m.nEnemyMainY = -1;
    }
  }

  // a base it holds by a depot that is done, with its creep spread
  bool Finished(size_t b) const {
    const Base &base = TheWorld().bases[b];
    for (const ObsUnit *d : buildings)
      if (IsDepot(d->wType) && (d->wFlags & OF_COMPLETE) != 0 &&
          D2(d->nX, d->nY, base.nX, base.nY) < 6LL * 32 * 6 * 32)
        return true;
    return false;
  }

  // where the army waits: its base nearest the enemy, a few tiles toward it
  void Rally() {
    int nToX = m.nEnemyMainX, nToY = m.nEnemyMainY;
    if (nToX < 0) {
      nToX = TheWorld().nMapW * 16;
      nToY = TheWorld().nMapH * 16;
    }
    const World &w = TheWorld();
    int nBestX = nHomeX, nBestY = nHomeY;
    long long qBest = D2(nHomeX, nHomeY, nToX, nToY);
    for (size_t b = 0; b < w.bases.size(); b++)
      if (m.owned[b] && Finished(b)) {
        const long long q = D2(w.bases[b].nX, w.bases[b].nY, nToX, nToY);
        if (q < qBest) {
          qBest = q;
          nBestX = w.bases[b].nX;
          nBestY = w.bases[b].nY;
        }
      }
    nFrontX = nBestX;
    nFrontY = nBestY;
    const int nDist = ISqrt(qBest);
    const int nStep = nDist > 8 * 32 ? 7 * 32 : nDist / 2;
    nRallyX = nBestX + (nDist > 0 ? static_cast<int>(static_cast<long long>(nToX - nBestX) * nStep / nDist) : 0);
    nRallyY = nBestY + (nDist > 0 ? static_cast<int>(static_cast<long long>(nToY - nBestY) * nStep / nDist) : 0);
  }

  // ---- strategy ----

  // the highest tier: an adaptive seat's whatever it plays as, others their style's now
  int TierMax() const {
    return kStyles[m.nChosenStyle == STYLE_ADAPTIVE ? STYLE_ADAPTIVE : m.nStyle].nTierMax;
  }

  int EnemyRace() const {
    for (const ObsPlayer &p : o.players)
      if (p.bRelation == REL_ENEMY && p.bPlaying)
        return p.bRace;
    return RACE_OTHER;
  }

  void Strategy() {
    // an adaptive seat chooses its style by the matchup, then by what it sees
    // and holds a style two minutes at least, changing only when two checks in a row agree
    if (m.nChosenStyle == STYLE_ADAPTIVE && o.nFrame - m.nLastStyleCheck >= 24 * 20) {
      m.nLastStyleCheck = o.nFrame;
      int nWant = STYLE_BALANCED;
      if (o.nFrame < 4 * kMinute) {
        nWant = STYLE_BALANCED;
      } else if (m.bEnemyRushed || m.nLostFights >= 2) {
        nWant = STYLE_TURTLE;  // hold, build up, then go
      } else if (m.nEnemyAir * 3 > m.nEnemyArmy && m.nEnemyArmy > 0) {
        nWant = STYLE_BALANCED;
      } else if (nArmyValue > (std::max)(m.nEnemyArmy, m.nEnemyGuess) * 2 && o.nFrame > 8 * kMinute) {
        nWant = STYLE_RAIDER;  // ahead of what it guesses the enemy has: pressure everywhere
      } else if (o.nFrame > 12 * kMinute) {
        nWant = STYLE_TECH;
      }
      if (m.nLostFights >= 2 && o.nFrame > 10 * kMinute && o.nFrame - m.nStyleSince > 3 * kMinute)
        m.nLostFights = 1;
      if (nWant != m.nStyle && nWant == m.nWantStyle && o.nFrame - m.nStyleSince >= 2 * kMinute) {
        m.nStyle = nWant;
        m.nStyleSince = o.nFrame;
      }
      m.nWantStyle = nWant;
    }
    // a rush that has not ended the game by ten minutes follows up as a balanced game
    if (m.nChosenStyle == STYLE_RUSH && m.nStyle == STYLE_RUSH && o.nFrame > 10 * kMinute) {
      m.nStyle = STYLE_BALANCED;
      m.nStyleSince = o.nFrame;
    }
    // the tier it builds toward: by time and income
    const int nWorkers = static_cast<int>(workers.size());
    int nTier = 1;
    if (o.nFrame > 5 * kMinute || nWorkers >= 22)
      nTier = 2;
    if (o.nFrame > 11 * kMinute || nWorkers >= 40)
      nTier = 3;
    const int nTierMax = TierMax();
    if (nTier > nTierMax)
      nTier = nTierMax;
    m.nTier = nTier;
    // a rush seen early: many units at its bases before five minutes
    if (o.nFrame < 5 * kMinute && nThreatValue > 0 && nThreatValue > nArmyValue)
      m.bEnemyRushed = true;
  }

  std::vector<Mix> TargetMix() const {
    std::vector<Mix> mix = MixOf(o.nRace, m.nStyle, m.nTier, m.nVsRace);
    // counters: what the enemy fields asks for, and buildings lifted off something to reach them
    if ((m.nEnemyArmy > 0 && m.nEnemyAir * 4 > m.nEnemyArmy) || m.bEnemyFloats) {
      const WORD wAa = o.nRace == RACE_TERRAN ? (m.nTier >= 2 ? T_GOLIATH : T_MARINE)
                     : o.nRace == RACE_PROTOSS ? (m.nTier >= 2 ? T_CORSAIR : T_DRAGOON)
                     : o.nRace == RACE_ZERG ? (m.nTier >= 2 ? T_SCOURGE : T_HYDRALISK) : TYPE_NONE;
      const WORD wAa2 = o.nRace == RACE_TERRAN ? T_VALKYRIE : o.nRace == RACE_PROTOSS ? T_DRAGOON
                      : o.nRace == RACE_ZERG ? T_HYDRALISK : TYPE_NONE;
      if (wAa != TYPE_NONE)
        mix.push_back({wAa, 4});
      if (wAa2 != TYPE_NONE)
        mix.push_back({wAa2, 3});
    }
    if (m.bNeedAir) {
      const WORD wAir = o.nRace == RACE_ZERG ? T_MUTALISK : o.nRace == RACE_TERRAN ? T_WRAITH
                      : o.nRace == RACE_PROTOSS ? T_SCOUT : TYPE_NONE;
      if (wAir != TYPE_NONE)
        mix.push_back({wAir, m.nAirWeight});
    }
    if (m.bEnemyCloak) {
      if (o.nRace == RACE_TERRAN && m.nTier >= 3)
        mix.push_back({T_VESSEL, 1});
      if (o.nRace == RACE_PROTOSS && m.nTier >= 2)
        mix.push_back({T_OBSERVER, 1});
    }
    // minerals piling up while gas runs short: a unit of minerals alone spends them
    if (o.nMinerals >= 800 && o.nGas * 4 < o.nMinerals) {
      const WORD wSink = o.nRace == RACE_TERRAN ? T_MARINE : o.nRace == RACE_PROTOSS ? T_ZEALOT
                       : o.nRace == RACE_ZERG ? T_ZERGLING : TYPE_NONE;
      if (wSink != TYPE_NONE)
        mix.push_back({wSink, 4});
    }
    if (!TheWorld().bExpansion) {
      std::vector<Mix> own;
      for (const Mix &x : mix) {
        const WORD wType = WithoutExpansion(x.wType);
        const auto it = std::find_if(own.begin(), own.end(), [wType](const Mix &o) { return o.wType == wType; });
        if (it != own.end())
          it->nWeight += x.nWeight;
        else
          own.push_back({wType, x.nWeight});
      }
      return own;
    }
    return mix;
  }

  // ---- defence ----

  void Defend() {
    nThreatValue = 0;
    long long qNearest = -1;
    const int nHomeArea = AreaAt(nHomeX, nHomeY);
    for (const ObsUnit &e : o.seen) {
      if (!Enemy(e.bOwner) || (e.wFlags & OF_LOADED) != 0)
        continue;
      if (IsBuilding(e.wType) && !Fights(e.wType) && e.wType != T_BUNKER && e.wType != T_PYLON)
        continue;
      // on ground the army cannot walk to: not a threat it can answer
      const int nArea = AreaAt(e.nX, e.nY);
      if ((e.wFlags & OF_AIR) == 0 && nArea != 0 && nHomeArea != 0 && nArea != nHomeArea)
        continue;
      for (const ObsUnit *b : buildings) {
        const long long q = D2(e.nX, e.nY, b->nX, b->nY);
        if (q > 14LL * 32 * 14 * 32)
          continue;
        nThreatValue += Type(e.wType).nValue + (IsWorker(e.wType) ? 8 : 0);
        if (qNearest < 0 || q < qNearest) {
          qNearest = q;
          nThreatX = e.nX;
          nThreatY = e.nY;
        }
        break;
      }
    }
    m.nHelpX = nThreatValue > 0 ? nThreatX : -1;
    m.nHelpY = nThreatValue > 0 ? nThreatY : -1;
    if (nThreatValue == 0)
      return;
    // the army answers (Army); with too little army against a small raid, the workers nearest
    // fight back
    if (nArmyValue * 10 < nThreatValue * 7 && o.nFrame < 8 * kMinute && nThreatValue < 160) {
      std::vector<std::pair<long long, DWORD>> nearby;
      for (const ObsUnit *w : workers)
        if (D2(w->nX, w->nY, nThreatX, nThreatY) < 9LL * 32 * 9 * 32)
          nearby.push_back({D2(w->nX, w->nY, nThreatX, nThreatY), w->dwId});
      std::sort(nearby.begin(), nearby.end());
      // enough to win: three workers a zergling's worth, and four more
      const size_t nPull = (std::min)(nearby.size(), static_cast<size_t>(nThreatValue / 9 + 4));
      if (nPull >= 2) {
        std::vector<DWORD> ids;
        for (size_t i = 0; i < nPull; i++)
          ids.push_back(nearby[i].second);
        if (ord.Can() && ord.Select(ids))
          ord.Target(ORD_ATTACK_MOVE, nThreatX, nThreatY);
      }
    }
  }

  // ---- economy ----

  // a depot's mineral fields it sees, and how many workers it has
  struct Mine { const ObsUnit *pDepot; std::vector<const ObsUnit *> fields; int nWorkers; };

  // a terran building left unfinished, its worker lost or called away: the nearest free worker
  // carries it on, one every two seconds
  void Resume() {
    if (o.nRace != RACE_TERRAN || o.nFrame - m.nResumed < 48)
      return;
    for (const ObsUnit &b : o.own) {
      const TypeInfo &i = Type(b.wType);
      if ((b.wFlags & OF_BUILDING) == 0 || (b.wFlags & OF_COMPLETE) != 0 || (i.dwFlags & UF_ADDON) != 0 ||
          i.bRace != RACE_TERRAN)
        continue;
      bool bWorked = false;
      for (const ObsUnit *w : workers)
        bWorked = bWorked || ((w->wFlags & OF_CONSTRUCTING) != 0 &&
                              (w->dwTarget == b.dwId || D2(w->nX, w->nY, b.nX, b.nY) < 4LL * 32 * 4 * 32));
      if (bWorked)
        continue;
      const ObsUnit *pBest = NULL;
      long long qBest = -1;
      for (const ObsUnit *w : workers) {
        if ((w->wFlags & (OF_CONSTRUCTING | OF_HIDDEN)) != 0 || w->dwId == m.dwScout)
          continue;
        const long long q = D2(w->nX, w->nY, b.nX, b.nY);
        if (qBest < 0 || q < qBest) {
          qBest = q;
          pBest = w;
        }
      }
      if (pBest != NULL && ord.Can() && ord.Select1(pBest->dwId)) {
        ord.RightClickUnit(b);
        m.nResumed = o.nFrame;
      }
      return;
    }
  }

  std::vector<Mine> Mines() const {
    std::vector<Mine> mines;
    for (const ObsUnit *d : depots) {
      Mine mi = {d, {}, 0};
      for (const ObsUnit &r : o.resources)
        if (r.wType != T_GEYSER && D2(r.nX, r.nY, d->nX, d->nY) < 10LL * 32 * 10 * 32)
          mi.fields.push_back(&r);
      for (const ObsUnit *w : workers)
        if ((w->wFlags & OF_IDLE) == 0 && D2(w->nX, w->nY, d->nX, d->nY) < 10LL * 32 * 10 * 32)
          ++mi.nWorkers;
      if (!mi.fields.empty())
        mines.push_back(mi);
    }
    return mines;
  }

  void Economy() {
    std::vector<Mine> mines = Mines();
    if (mines.empty())
      return;
    // idle workers to the least worked mine, in a group
    if (!idleWorkers.empty()) {
      std::map<size_t, std::vector<DWORD>> sent;
      for (const ObsUnit *w : idleWorkers) {
        if (w->dwId == m.dwScout)
          continue;
        size_t nBest = 0;
        long long qBest = -1;
        for (size_t i = 0; i < mines.size(); i++) {
          const long long q = static_cast<long long>(mines[i].nWorkers * 100 / static_cast<int>(mines[i].fields.size() + 1)) * 1000000 +
                              D2(w->nX, w->nY, mines[i].pDepot->nX, mines[i].pDepot->nY) / 1024;
          if (qBest < 0 || q < qBest) {
            qBest = q;
            nBest = i;
          }
        }
        ++mines[nBest].nWorkers;
        sent[nBest].push_back(w->dwId);
      }
      for (auto &kv : sent) {
        const Mine &mi = mines[kv.first];
        const ObsUnit *pField = mi.fields[Rand(&m) % mi.fields.size()];
        if (ord.Can() && ord.Select(kv.second))
          ord.RightClickUnit(*pField);
      }
    }
    // gas: three workers a refinery, fewer while gas piles up unspent, none once it is far past
    // any need
    // and while it holds for the first waves, its minerals go to the army
    const bool bGasIdle = !bGasUse || (m.bHolding && o.nGas > 250 && o.nGas > o.nMinerals * 2);
    const int nGasOn = (bGasIdle && o.nGas > 300) || (o.nGas > 800 && o.nGas > o.nMinerals * 3) ? 0
                     : o.nGas > 400 && o.nGas > o.nMinerals * 2                              ? 1
                                                                                             : 3;
    for (const ObsUnit *g : gases) {
      int nOn = 0;
      std::vector<DWORD> off;
      for (const ObsUnit *w : workers)
        if ((w->wFlags & OF_GAS) != 0 && D2(w->nX, w->nY, g->nX, g->nY) < 10LL * 32 * 10 * 32) {
          ++nOn;
          if (nOn > nGasOn && (w->wFlags & OF_CARRYING) == 0)
            off.push_back(w->dwId);
        }
      if (!off.empty()) {  // back to minerals
        size_t nMine = 0;
        long long qBest = -1;
        for (size_t i = 0; i < mines.size(); i++) {
          const long long q = D2(g->nX, g->nY, mines[i].pDepot->nX, mines[i].pDepot->nY);
          if (qBest < 0 || q < qBest) {
            qBest = q;
            nMine = i;
          }
        }
        if (ord.Can() && ord.Select(off))
          ord.RightClickUnit(*mines[nMine].fields[0]);
        continue;
      }
      if (nOn >= nGasOn)
        continue;
      const ObsUnit *pBest = NULL;
      long long qBest = -1;
      for (const ObsUnit *w : workers) {
        if ((w->wFlags & (OF_CARRYING | OF_GAS)) != 0 || w->dwId == m.dwScout || Building(w->dwId))
          continue;
        const long long q = D2(w->nX, w->nY, g->nX, g->nY);
        if (q < 12LL * 32 * 12 * 32 && (qBest < 0 || q < qBest)) {
          qBest = q;
          pBest = w;
        }
      }
      if (pBest != NULL && ord.Can() && ord.Select1(pBest->dwId))
        ord.RightClickUnit(*g);
    }
    // spread: a worker from a full mine to an empty one, a few at a time
    if (mines.size() >= 2 && o.nFrame % 48 < 8) {
      size_t nFull = 0, nEmpty = 0;
      for (size_t i = 0; i < mines.size(); i++) {
        const int nPer = mines[i].nWorkers * 10 / static_cast<int>(mines[i].fields.size());
        if (nPer > mines[nFull].nWorkers * 10 / static_cast<int>(mines[nFull].fields.size()))
          nFull = i;
        if (nPer < mines[nEmpty].nWorkers * 10 / static_cast<int>(mines[nEmpty].fields.size()))
          nEmpty = i;
      }
      const int nFullPer = mines[nFull].nWorkers * 10 / static_cast<int>(mines[nFull].fields.size());
      const int nEmptyPer = mines[nEmpty].nWorkers * 10 / static_cast<int>(mines[nEmpty].fields.size());
      if (nFull != nEmpty && nFullPer >= 22 && nEmptyPer < 15) {
        std::vector<DWORD> ids;
        for (const ObsUnit *w : workers)
          if (ids.size() < 4 && (w->wFlags & OF_CARRYING) == 0 && w->dwId != m.dwScout &&
              D2(w->nX, w->nY, mines[nFull].pDepot->nX, mines[nFull].pDepot->nY) < 8LL * 32 * 8 * 32 &&
              !Building(w->dwId))
            ids.push_back(w->dwId);
        if (!ids.empty() && ord.Can() && ord.Select(ids))
          ord.RightClickUnit(*mines[nEmpty].fields[0]);
      }
    }
  }

  int WorkersWanted() const {
    int nFields = 0;
    for (const Mine &mi : Mines())
      nFields += static_cast<int>(mi.fields.size());
    int nWant = nFields * style.nWorkersPerField / 10 + static_cast<int>(gases.size()) * 3;
    if (nWant < 8)
      nWant = 8;
    return nWant < style.nWorkersMax ? nWant : style.nWorkersMax;
  }

  // ---- production ----

  // whether the tree lets the seat make a type now: its builder and every group it needs
  bool TreeMet(WORD t) const {
    const TypeInfo &i = Type(t);
    if (!i.bValid)
      return false;
    if (i.wTechNeed != 0xFFFF && (i.wTechNeed >= o.techs.size() || o.techs[i.wTechNeed] == 0))
      return false;
    if (i.wAddonNeed != TYPE_NONE && Have(i.wAddonNeed) == 0)
      return false;  // a builder with the add-on it needs
    for (const std::vector<WORD> &g : i.needs) {
      bool bAny = false;
      for (WORD n : g)
        bAny = bAny || Have(n) > 0;
      if (!bAny)
        return false;
    }
    return true;
  }

  // a unit that can make the type now: a builder with nothing in its queue
  const ObsUnit *MakerOf(WORD t) const {
    const TypeInfo &i = Type(t);
    for (const ObsUnit &u : o.own) {
      if ((u.wFlags & OF_COMPLETE) == 0 || (u.wFlags & OF_BUSY) != 0 || (u.wFlags & OF_LOADED) != 0)
        continue;
      bool bBuilder = false;
      for (int b = 0; b < i.nBuilders; b++)
        bBuilder = bBuilder || i.awBuilders[b] == u.wType;
      if (!bBuilder)
        continue;
      if (i.wAddonNeed != TYPE_NONE && (u.wFlags & OF_HAS_ADDON) == 0)
        continue;
      if (IsBuilding(u.wType) && !IsBuilding(t) && u.wMaking != TYPE_NONE)
        continue;
      return &u;
    }
    return NULL;
  }

  // up to n units from larvae, with one selection and one command as a person morphs several
  int MakeFromLarvae(WORD t, int n) {
    const TypeInfo &i = Type(t);
    std::vector<DWORD> ids;
    const int nMax = n < ord.SelectMax() ? n : ord.SelectMax();
    while (static_cast<int>(ids.size()) < nMax && !larvae.empty() && Afford(t) && Room(t)) {
      ids.push_back(larvae.back()->dwId);
      larvae.pop_back();
      Spend(t);
      making[t] += (i.dwFlags & UF_TWO_IN_EGG) != 0 ? 2 : 1;
    }
    if (ids.empty() || !ord.Select(ids) || !ord.Morph(t))
      return 0;
    return static_cast<int>(ids.size());
  }

  bool MakeUnit(WORD t) { return MakeUnits(t, 1) > 0; }

  enum { WHY_NONE, WHY_TREE, WHY_MONEY, WHY_SUPPLY, WHY_ACTIONS, WHY_MAKER, WHY_REFUSED, WHY_NO_TYPE };

  // a unit, from a building, a larva or a unit that morphs; from larvae up to n at once
  int MakeUnits(WORD t, int n) {
    const TypeInfo &i = Type(t);
    nWhy = !TreeMet(t) ? WHY_TREE : !Has(i.nMinerals, i.nGas) ? WHY_MONEY : !Afford(t) ? WHY_SUPPLY
         : !ord.Can() ? WHY_ACTIONS : WHY_NONE;
    if (nWhy != WHY_NONE)
      return 0;
    if (i.nBuilders > 0 && i.awBuilders[0] == T_LARVA) {
      const int nMade = MakeFromLarvae(t, n);
      nWhy = nMade > 0 ? WHY_NONE : larvae.empty() ? WHY_MAKER : WHY_REFUSED;
      return nMade;
    } else {
      const ObsUnit *pMaker = MakerOf(t);
      nWhy = WHY_MAKER;
      if (pMaker == NULL)
        return 0;
      nWhy = WHY_REFUSED;
      if (!ord.Select1(pMaker->dwId))
        return 0;
      const bool bMorph = !IsBuilding(pMaker->wType);
      if (!(bMorph ? ord.Morph(t) : ord.Train(t)))
        return 0;
      nWhy = WHY_NONE;
      const_cast<ObsUnit *>(pMaker)->wFlags |= OF_BUSY;  // this thought's own copy is not the game's
    }
    Spend(t);
    making[t] += (i.dwFlags & UF_TWO_IN_EGG) != 0 ? 2 : 1;
    return 1;
  }

  // the army's supply (whole) and the workers its style wants by this time, in tenths of a minute
  int ArmyByNow() const {
    const int nTenths = static_cast<int>(o.nFrame * 10 / kMinute);
    int n;
    switch (Family(m.nStyle)) {
    case STYLE_SWARM: n = (nTenths - 20) * 8 / 10; break;
    case STYLE_TURTLE: n = (nTenths - 30) * 5 / 10; break;
    case STYLE_BOOM: n = (nTenths - 50) * 5 / 10; break;
    default: n = (nTenths - 35) * 6 / 10; break;
    }
    return n < 130 ? n : 130;  // what the supply leaves beside the workers
  }
  int WorkersByNow() const {
    const int nTenths = static_cast<int>(o.nFrame * 10 / kMinute);
    // a zerg's drones come quicker: its larvae make workers and army alike
    const int nRate = Family(m.nStyle) == STYLE_BOOM ? 45 : Family(m.nStyle) == STYLE_SWARM ? 30 : o.nRace == RACE_ZERG ? 45 : 35;
    const int n = 9 + nTenths * nRate / 100;
    const int nCap = WorkersWanted();
    return n < nCap ? n : nCap;
  }

  // whether the army comes before more workers: when attacked, when the enemy it has seen is the
  // stronger, or when the army is further behind its style's pace than the workers are
  bool ArmyFirst() const {
    if (nThreatValue > 0)
      return true;
    if (style.bAllIn)  // all in, on the few workers it keeps
      return static_cast<int>(workers.size()) >= style.nWorkersMax / 2;
    const int nArmyWant = ArmyByNow(), nWorkersWant = WorkersByNow();
    // outmatched by what it has seen, while the economy is at two thirds of its pace or more:
    // below that, an army first would leave it with no economy to win with
    const int nEnemy = o.nFrame > 5 * kMinute ? m.nEnemyGuess : m.nEnemyArmy;
    if (nEnemy > 0 && nEnemy * 10 > nArmyValue * 8 && o.nFrame > 4 * kMinute &&
        static_cast<int>(workers.size()) * 3 >= nWorkersWant * 2)
      return true;
    if (static_cast<int>(workers.size()) * 3 < nWorkersWant * 2)
      return false;  // the economy too far behind its pace: below two thirds of it
    if (nArmyWant <= 0)
      return false;
    const long long qArmy = static_cast<long long>(nArmySupply / 2) * 1000 / nArmyWant;
    const long long qWorkers = static_cast<long long>(workers.size()) * 1000 / (nWorkersWant > 0 ? nWorkersWant : 1);
    return qArmy * 10 < qWorkers * 8;  // the economy wins a near tie: it pays for the army later
  }

  // bFirst: workers come before the army now, so a zerg's larvae go to drones but one
  void MakeWorkers(bool bFirst) {
    const int nWant = WorkersWanted();
    const int nWorkers = static_cast<int>(workers.size()) + Making(kit.worker);
    if (kit.worker == TYPE_NONE || nWorkers >= nWant || !Room(kit.worker))
      return;
    if (kit.larva != TYPE_NONE) {  // drones: most larvae when first, else a third, at once
      const int nLarvae = static_cast<int>(larvae.size());
      const int nFrom = bFirst ? (nLarvae > 1 ? nLarvae - 1 : nLarvae) : (nLarvae + 2) / 3;
      const int n = (std::min)((std::min)(nWant - nWorkers, 8), nFrom);
      MakeUnits(kit.worker, n > 1 ? n : 1);
      return;
    }
    for (int k = 0; k < static_cast<int>(depots.size()) && nWorkers + k < nWant; k++)
      if (!MakeUnit(kit.worker))
        break;
  }

  // flyers wanted: the rest stops at 176 supply, leaving room for flyers that hit the ground
  bool Room(WORD t) const {
    const TypeInfo &i = Type(t);
    const int nUsed = o.nSupplyMax - nSupplyFree;  // with what this thought has made
    // no room is kept while gas has been short two minutes: the flyers could not be paid for
    const bool bGasShort = o.nFrame - m.nGasSince > 2 * kMinute;
    return !m.bNeedAir || bGasShort || ((i.dwFlags & UF_FLYER) != 0 && i.nGroundDps > 0) ||
           nUsed + i.nSupplyUsed * ((i.dwFlags & UF_TWO_IN_EGG) != 0 ? 2 : 1) <= 352;
  }

  // the army: the type furthest under its share of the mix first, again while it can
  void MakeArmy(const std::vector<Mix> &mix) {
    int nWeights = 0;
    for (const Mix &x : mix)
      nWeights += x.nWeight;
    for (int nRound = 0; nRound < 12 && nWeights > 0; nRound++) {
      int nTotal = 0;
      for (const Mix &x : mix)
        nTotal += Total(x.wType) * Type(x.wType).nSupplyUsed;
      std::vector<std::pair<long long, size_t>> order;
      for (size_t k = 0; k < mix.size(); k++) {
        const Mix &x = mix[k];
        if (!TreeMet(x.wType) || !Room(x.wType))
          continue;
        const long long qShare = static_cast<long long>(Total(x.wType) * Type(x.wType).nSupplyUsed) * nWeights * 100 /
                                 (nTotal + 1) - static_cast<long long>(x.nWeight) * 100;
        order.push_back({qShare, k});
      }
      std::sort(order.begin(), order.end());
      bool bMade = false;
      // from larvae a few at once, the rest one a building
      const int nBatch = larvae.size() >= 6 ? 4 : 2;
      for (size_t k = 0; k < order.size() && !bMade; k++) {
        const int nMade = MakeUnits(mix[order[k].second].wType, nBatch);
        bMade = nMade > 0;
        nArmyMade += nMade;
        if (k == 0 && nRound == 0 && !bMade)
          nArmyWhy = nWhy;
      }
      if (order.empty() && nRound == 0)
        nArmyWhy = WHY_NO_TYPE;
      if (!bMade)
        break;
    }
    // minerals piling up beside the mix it cannot pay for: the race's unit that costs no gas
    if (nMinerals > 400) {
      const WORD wBasic = o.nRace == RACE_ZERG ? T_ZERGLING : o.nRace == RACE_TERRAN ? T_MARINE
                        : o.nRace == RACE_PROTOSS ? T_ZEALOT : TYPE_NONE;
      for (int nRound = 0; nRound < 6 && wBasic != TYPE_NONE && TreeMet(wBasic) && Room(wBasic) && nMinerals > 400;
           nRound++)
        if (MakeUnits(wBasic, larvae.size() >= 6 ? 4 : 2) == 0)
          break;
    }
  }

  // the buildings that make the army, as many as the income keeps busy: a zerg's hatcheries for
  // their larvae, the others' by the mix's builders, one wanted a thought
  void Producers(const std::vector<Mix> &mix) {
    const int nWorkers = static_cast<int>(workers.size());
    if (o.nRace == RACE_ZERG) {
      const int nHatch = Total(T_HATCHERY) + Total(T_LAIR) + Total(T_HIVE);
      // one a six drones, and one more while minerals pile up with no larva to spend them on
      int nWant = 1 + nWorkers / 6;
      if (larvae.empty() && o.nMinerals > 300 && nHatch < 2 + nWorkers / 4)
        nWant = nHatch + 1;
      // and only once it nearly has the money, so the army is not kept waiting for it
      if (nHatch < nWant && nHatch < static_cast<int>(depots.size()) + 3 && Making(T_HATCHERY) == 0 && larvae.size() < 3 &&
          nMinerals >= Type(T_HATCHERY).nMinerals - 75) {
        // late, at a free base when there is one, its minerals and gas with its larvae; before
        // the first waves are past, at home where it is defended
        const int nFree = nExpandBase < 0 && o.nFrame > 14 * kMinute && MiningBases(NULL) < style.nBasesMax &&
                          nThreatValue == 0 ? NextBase() : -1;
        if (nFree >= 0) {
          nExpandBase = nFree;
          Reserve(Type(kit.depot).nMinerals, Type(kit.depot).nGas);
        } else {
          Want(T_HATCHERY);
        }
      }
      return;
    }
    const int nWant = 1 + nWorkers / 7;
    std::map<WORD, int> weights;
    int nWeights = 0;
    for (const Mix &x : mix) {
      const TypeInfo &i = Type(x.wType);
      if (i.nBuilders == 0 || !IsBuilding(i.awBuilders[0]) || IsDepot(i.awBuilders[0]))
        continue;
      weights[i.awBuilders[0]] += x.nWeight * (i.nTime > 0 ? i.nTime : 1);
      nWeights += x.nWeight * (i.nTime > 0 ? i.nTime : 1);
    }
    for (const auto &kv : weights) {
      const WORD b = kv.first;
      const int nFor = (nWant * kv.second + nWeights - 1) / (nWeights > 0 ? nWeights : 1);
      if (Total(b) < nFor && Making(b) == 0 && TreeMet(b)) {
        Want(b);
        return;
      }
    }
  }

  void Produce() {
    // supply ahead and the opening's next step first, then workers and the army in the order
    // the moment asks
    const std::vector<Mix> mix = TargetMix();
    const bool bArmyFirst = ArmyFirst();
    // gas is of use while the mix costs it or the seat has a tier still to reach
    bGasUse = m.nTier < TierMax();
    for (const Mix &x : mix)
      bGasUse = bGasUse || Type(x.wType).nGas > 0;
    int nProducers = 0;
    for (const ObsUnit *b : buildings)
      if ((b->wFlags & OF_COMPLETE) != 0 && (Type(b->wType).dwFlags & 0x80000000u) != 0)
        ++nProducers;
    // halves: what the producers make before more supply is done, and more as the army grows
    const int nReserve = 4 + nProducers * 4 + o.nSupplyUsed / 8;
    if (o.nSupplyMax + nSupplyComing < 400 && nSupplyFree + nSupplyComing < (nReserve > 32 ? 32 : nReserve) &&
        o.nSupplyUsed >= 16) {
      if (!IsBuilding(kit.supply))
        MakeUnit(kit.supply);
      else
        Want(kit.supply);
    } else if (m.bPylonWanted && kit.supply == T_PYLON && Making(T_PYLON) == 0) {
      Want(T_PYLON);  // its pylons have no room left for what needs power
      m.bPylonWanted = false;
    }
    // the opening
    if (m.nVsRace < 0)
      m.nVsRace = EnemyRace();  // the matchup, fixed at the first production
    const std::vector<Step> steps = Opening(o.nRace, m.nChosenStyle == STYLE_ADAPTIVE ? STYLE_BALANCED : m.nChosenStyle,
                                            m.nVsRace);
    while (m.nOpeningStep < steps.size()) {
      const Step &s = steps[m.nOpeningStep];
      if (Total(s.wType) >= s.nCount) {
        ++m.nOpeningStep;
        continue;
      }
      if (o.nSupplyUsed >= s.nSupply * 2) {
        if (IsBuilding(s.wType) && !IsBuilding(Type(s.wType).awBuilders[0]))
          Want(s.wType);
        else if (IsBuilding(s.wType))
          MorphOrAddon(s.wType);
        else if (!MakeUnit(s.wType))
          Reserve(Type(s.wType).nMinerals, Type(s.wType).nGas);
      }
      break;
    }
    // workers before the expansion's money and more production, unless the army comes first
    if (!bArmyFirst)
      MakeWorkers(true);
    // an army behind its pace keeps its producers busy before new buildings take the money
    // but not before a base that replaces mines running out
    const int nArmyWant = ArmyByNow();
    const bool bArmyBehind = nArmyWant > 0 && nArmySupply / 2 < nArmyWant;
    int nFields = 0;
    const int nMining = MiningBases(&nFields);
    const bool bBaseFirst = !bArmyBehind || nMining < 2 || nFields < 7 * nMining;
    // the first waves due and the enemy guessed two minutes on at twice its army or more: the
    // army and the defences before a new base or new tech, unless its minerals are running out
    const bool bHold = !style.bAllIn && o.nFrame > 4 * kMinute && o.nFrame < 14 * kMinute &&
                       m.nEnemyGuess + 2 * m.nEnemyPerMinute > nArmyValue * 2 + 200;
    // an expansion due keeps its money from the army; Build places it
    // while it holds, no base but its second once the first is full of workers
    nExpandBase = ExpandDue();
    const bool bFull = static_cast<int>(workers.size()) >= WorkersWanted() - 2;
    if (bHold && nMining > 0 && nFields >= 7 * nMining && !(nMining < 2 && bFull))
      nExpandBase = -1;
    // while it holds, the army before the base's money
    if (nExpandBase >= 0 && bBaseFirst && !bHold)
      Reserve(Type(kit.depot).nMinerals, Type(kit.depot).nGas);
    if (bArmyBehind || bHold)
      MakeArmy(mix);
    if (nExpandBase >= 0 && (!bBaseFirst || bHold))
      Reserve(Type(kit.depot).nMinerals, Type(kit.depot).nGas);
    if (m.nOpeningStep >= steps.size() || o.nFrame > 4 * kMinute)
      Producers(mix);
    if (!bArmyBehind && !bHold)
      MakeArmy(mix);
    if (bArmyFirst)
      MakeWorkers(false);
    // what the mix needs that the tree does not give yet: its buildings and research; while it
    // holds, only when nothing of the mix can be made or gas piles up that only tech would spend
    bool bAnyMet = false;
    for (const Mix &x : mix)
      bAnyMet = bAnyMet || TreeMet(x.wType);
    const bool bGasBanked = o.nGas >= 200;
    for (const Mix &x : mix)
      if (!TreeMet(x.wType) && (!bHold || !bAnyMet || bGasBanked))
        Unlock(x.wType, 0);
    // and the add-ons its units are made with, on half of their builders, the first while it
    // holds too: a tank is a defence
    for (const Mix &x : mix) {
      const TypeInfo &i = Type(x.wType);
      if (i.wAddonNeed != TYPE_NONE && i.nBuilders > 0 && Have(i.awBuilders[0]) > 0 &&
          Total(i.wAddonNeed) < (Have(i.awBuilders[0]) + 1) / 2 && TreeMet(i.wAddonNeed))
        MorphOrAddon(i.wAddonNeed);
    }
    if (!bHold || bGasBanked)
      Research(mix);
    m.bHolding = bHold;
  }

  // the buildings and tech that stand between the seat and a type
  void Unlock(WORD t, int nDepth) {
    if (nDepth > 4)
      return;
    const TypeInfo &i = Type(t);
    for (const std::vector<WORD> &g : i.needs) {
      bool bAny = false;
      for (WORD n : g)
        bAny = bAny || Total(n) > 0;
      if (bAny) {
        continue;
      }
      const WORD n = g[0];
      if (TreeMet(n)) {
        const TypeInfo &ni = Type(n);
        if (IsBuilding(n) && ni.nBuilders > 0 && !IsBuilding(ni.awBuilders[0]))
          Want(n);
        else if (IsBuilding(n))
          MorphOrAddon(n);
      } else {
        Unlock(n, nDepth + 1);
      }
    }
    if (i.nBuilders > 0) {
      bool bBuilder = false;
      for (int b = 0; b < i.nBuilders; b++)
        bBuilder = bBuilder || Total(i.awBuilders[b]) > 0;
      const WORD wB = i.awBuilders[0];
      if (!bBuilder && wB != T_LARVA && IsBuilding(wB)) {
        if (TreeMet(wB) && !IsBuilding(Type(wB).awBuilders[0]))
          Want(wB);
        else if (!TreeMet(wB))
          Unlock(wB, nDepth + 1);
      }
      if (i.wAddonNeed != TYPE_NONE && Total(i.wAddonNeed) == 0 && TreeMet(i.wAddonNeed))
        MorphOrAddon(i.wAddonNeed);
    }
    if (i.wTechNeed != 0xFFFF && i.wTechNeed < o.techs.size() && o.techs[i.wTechNeed] == 0)
      for (const Study &s : kStudies)
        if (s.bTech && s.wId == i.wTechNeed)
          StartStudy(s);
  }

  // a building made from a building: a zerg's morph, a terran's add-on
  void MorphOrAddon(WORD t) {
    if (Making(t) > 0 || !Afford(t) || !ord.Can())
      return;
    const TypeInfo &i = Type(t);
    std::vector<const ObsUnit *> from;
    for (const ObsUnit *b : buildings)
      for (int k = 0; k < i.nBuilders; k++)
        if (b->wType == i.awBuilders[k] && (b->wFlags & (OF_COMPLETE | OF_BUSY)) == OF_COMPLETE &&
            (b->wFlags & OF_HAS_ADDON) == 0) {
          from.push_back(b);
          break;
        }
    if (from.empty())
      return;
    // an add-on's tiles may be taken beside one building: another every ten seconds
    const ObsUnit *pFrom = from[(o.nFrame / 240) % from.size()];
    bool bSent = false;
    if ((i.dwFlags & UF_ADDON) != 0) {
      const TypeInfo &bi = Type(pFrom->wType);
      const int nTileX = (pFrom->nX - bi.nTileW * 16) / 32 + AddonTileDX(t);
      const int nTileY = (pFrom->nY - bi.nTileH * 16) / 32 + AddonTileDY(t);
      bSent = ord.Select1(pFrom->dwId) && ord.Placebox(ORD_BUILD_ADDON, t, nTileX, nTileY);
    } else {
      bSent = ord.Select1(pFrom->dwId) && ord.MorphBuilding(t);
    }
    if (bSent) {
      Spend(t);
      m.morphs.push_back({t, o.nFrame});
    }
    ++making[t];
  }

  void StartStudy(const Study &s) {
    if (!ord.Can())
      return;
    const World &w = TheWorld();
    int nMin, nG;
    if (s.bTech) {
      if (s.wId >= o.techs.size() || o.techs[s.wId] != 0 || s.wId >= w.techMinerals.size())
        return;
      nMin = w.techMinerals[s.wId];
      nG = w.techGas[s.wId];
    } else {
      if (s.wId >= o.upgrades.size() || o.upgrades[s.wId] >= s.bMax || s.wId >= w.upMinerals.size())
        return;
      const int nLevel = o.upgrades[s.wId];
      nMin = w.upMinerals[s.wId] + w.upMineralsStep[s.wId] * nLevel;
      nG = w.upGas[s.wId] + w.upGasStep[s.wId] * nLevel;
    }
    if (s.wNeed != TYPE_NONE && Have(s.wNeed) == 0 && !(s.wNeed == T_LAIR && Have(T_HIVE) > 0))
      return;
    if (!Has(nMin, nG))
      return;
    for (const ObsUnit *b : buildings) {
      if (b->wType != s.wAt || (b->wFlags & (OF_COMPLETE | OF_BUSY)) != OF_COMPLETE)
        continue;
      if (ord.Select1(b->dwId) && (s.bTech ? ord.Research(s.wId) : ord.Upgrade(s.wId))) {
        nMinerals -= nMin;
        nGas -= nG;
        const_cast<ObsUnit *>(b)->wFlags |= OF_BUSY;
      }
      return;
    }
    if (Total(s.wAt) == 0 && TreeMet(s.wAt) && m.nTier >= s.bTier)
      Want(s.wAt);
  }

  void Research(const std::vector<Mix> &mix) {
    if (o.nFrame < 3 * kMinute && m.nStyle != STYLE_TECH)
      return;
    // upgrades wait while the army is well behind its pace; techs do not
    const bool bBehind = nArmySupply / 2 * 3 < ArmyByNow() * 2 || nThreatValue > 0;
    for (const Study &s : kStudies) {
      if (s.bRace != o.nRace || s.bTier > m.nTier || (bBehind && !s.bTech) ||
          (!TheWorld().bExpansion && !s.bTech && s.wId >= kUpgradeExpansion))
        continue;
      bool bUseful = s.wFor == TYPE_NONE && m.nTier >= 3;
      for (const Mix &x : mix)
        bUseful = bUseful || (x.wType == s.wFor && Total(s.wFor) >= 3);
      if (bUseful)
        StartStudy(s);
    }
  }

  // ---- building ----

  std::vector<WORD> wants;  // buildings a worker should place, in the order wanted
  int nWantMinerals = 0, nWantGas = 0;  // what they cost, kept from the army until Build
  int nExpandBase = -1;                 // the base an expansion goes to this thought
  bool bGasUse = true;                  // the mix or a tier to come still needs gas
  int nGasAsked = 0;                    // refineries the opening or the tree asked for

  void Want(WORD t) {
    if (t == TYPE_NONE || !Type(t).bValid)
      return;
    if (t == kit.gas) {  // on a geyser, by Build's own search
      nGasAsked = (std::max)(nGasAsked, Total(t) + 1);
      return;
    }
    for (WORD w : wants)
      if (w == t)
        return;
    wants.push_back(t);
    nWantMinerals += Type(t).nMinerals;
    nWantGas += Type(t).nGas;
    Reserve(Type(t).nMinerals, Type(t).nGas);
  }

  void PlaceWants(size_t *pnDone) {
    for (; *pnDone < wants.size(); ++*pnDone) {
      const WORD t = wants[*pnDone];
      int nTileX, nTileY, nRadius;
      SiteFor(t, &nTileX, &nTileY, &nRadius);
      Place(t, nTileX, nTileY, nRadius);
    }
  }

  // the base buildings go to: the main, then the others it holds in turn once the main is full
  int SiteBase() const {
    std::vector<int> held;
    if (m.nMainBase >= 0)
      held.push_back(m.nMainBase);
    for (size_t b = 0; b < m.owned.size(); b++)
      if (m.owned[b] != 0 && static_cast<int>(b) != m.nMainBase)
        held.push_back(static_cast<int>(b));
    return held.empty() ? -1 : held[m.nSiteTurn % held.size()];
  }

  // where a building goes: near a base it holds, away from its minerals
  void SiteFor(WORD t, int *pnTileX, int *pnTileY, int *pnRadius) const {
    const World &w = TheWorld();
    int nX = nHomeX, nY = nHomeY;
    const int nBase = SiteBase();
    if (nBase >= 0) {
      const Base &b = w.bases[nBase];
      const int dx = b.nX - b.nResX, dy = b.nY - b.nResY;
      const int nLen = ISqrt(static_cast<long long>(dx) * dx + static_cast<long long>(dy) * dy);
      // a zerg's nearer its hatchery, on the creep
      const int nOut = o.nRace == RACE_ZERG ? 4 : 7;
      if (nLen > 0) {
        nX = b.nX + dx * nOut * 32 / nLen;
        nY = b.nY + dy * nOut * 32 / nLen;
      }
    }
    *pnRadius = o.nRace == RACE_ZERG ? 10 : 12;
    if (t == kit.defenceGround || t == kit.defenceAir || t == T_CREEP_COLONY) {
      // the defences by its base nearest the enemy, toward it
      nX = nFrontX + (nRallyX - nFrontX) * 4 / 7;
      nY = nFrontY + (nRallyY - nFrontY) * 4 / 7;
      *pnRadius = 7;
    }
    // a building that needs power: by one of its pylons, nearest the site first
    if ((Type(t).dwFlags & UF_PSI) != 0) {
      std::vector<std::pair<long long, const ObsUnit *>> pylons;
      for (const ObsUnit *p : buildings)
        if (p->wType == T_PYLON && (p->wFlags & OF_COMPLETE) != 0)
          pylons.push_back({D2(p->nX, p->nY, nX, nY), p});
      std::sort(pylons.begin(), pylons.end(),
                [](const std::pair<long long, const ObsUnit *> &a, const std::pair<long long, const ObsUnit *> &b) {
                  return a.first != b.first ? a.first < b.first : a.second->dwId < b.second->dwId;
                });
      if (!pylons.empty()) {
        const ObsUnit *p = pylons[static_cast<size_t>(m.nPowerTurn) % pylons.size()].second;
        nX = p->nX;
        nY = p->nY;
        *pnRadius = 7;
      }
    }
    *pnTileX = nX / 32;
    *pnTileY = nY / 32;
  }

  // the bases it holds with minerals still to mine, and their fields: a zerg's hatcheries beside
  // one another are one base, and a base mined out is none
  int MiningBases(int *pnFields) const {
    const World &w = TheWorld();
    int nBases = 0, nFields = 0;
    for (size_t b = 0; b < w.bases.size() && b < m.owned.size(); b++) {
      if (m.owned[b] == 0)
        continue;
      int n = 0;
      for (const ObsUnit &r : o.resources)
        if (r.wType != T_GEYSER && D2(r.nX, r.nY, w.bases[b].nX, w.bases[b].nY) < 10LL * 32 * 10 * 32)
          ++n;
      nBases += n > 0 ? 1 : 0;
      nFields += n;
    }
    if (pnFields != NULL)
      *pnFields = nFields;
    return nBases;
  }

  // the base to take now, by the style's timing, when the mines run full and when they run out;
  // -1 for none
  int ExpandDue() const {
    if (kit.depot == TYPE_NONE || Making(kit.depot) > 0)
      return -1;
    int nFields = 0;
    const int nBases = MiningBases(&nFields);
    const bool bTime = (style.nExpandFirst > 0 && o.nSupplyUsed >= style.nExpandFirst * 2 && nBases < 2) ||
                       (nBases >= 2 && static_cast<int>(workers.size()) >= nBases * 16 - 4) ||
                       (nBases < 2 && o.nFrame > 9 * kMinute) ||
                       (o.nMinerals > 600 && o.nFrame > 8 * kMinute) ||
                       (nFields < 14 && o.nFrame > 6 * kMinute);  // running out
    // a seat with no minerals left expands even under attack
    if (!bTime || nBases >= style.nBasesMax || (nThreatValue > 0 && nBases > 0))
      return -1;
    return NextBase();
  }

  // the next base to take: the nearest free one to the main
  int NextBase() const {
    const World &w = TheWorld();
    int nBest = -1;
    long long qBest = -1;
    const int nHomeArea = AreaAt(nHomeX, nHomeY);
    for (size_t b = 0; b < w.bases.size(); b++) {
      if (m.owned[b] || !w.bases[b].bPlaced)
        continue;
      if (b < m.badBaseUntil.size() && o.nFrame < m.badBaseUntil[b])
        continue;  // no place there a little while ago
      // on other ground than the main's: its workers could not walk there
      const int nArea = AreaAt(w.bases[b].nX, w.bases[b].nY);
      if (nHomeArea != 0 && nArea != 0 && nArea != nHomeArea)
        continue;
      bool bTaken = false;
      for (const auto &kv : m.enemy)
        if (kv.second.bBuilding && D2(kv.second.nX, kv.second.nY, w.bases[b].nX, w.bases[b].nY) < 10LL * 32 * 10 * 32)
          bTaken = true;
      for (const ObsUnit &s : o.seen)
        if (IsDepot(s.wType) && D2(s.nX, s.nY, w.bases[b].nX, w.bases[b].nY) < 8LL * 32 * 8 * 32)
          bTaken = true;
      if (bTaken)
        continue;
      const long long q = D2(w.bases[b].nX, w.bases[b].nY, nHomeX, nHomeY);
      if (qBest < 0 || q < qBest) {
        qBest = q;
        nBest = static_cast<int>(b);
      }
    }
    return nBest;
  }

  const ObsUnit *BuilderNear(int nX, int nY) const {
    const ObsUnit *pBest = NULL;
    long long qBest = -1;
    for (const ObsUnit *w : workers) {
      if ((w->wFlags & (OF_CARRYING | OF_GAS)) != 0 || w->dwId == m.dwScout || Building(w->dwId) ||
          w->bOrder == ORD_BUILD_TERRAN || w->bOrder == ORD_BUILD_PROTOSS || w->bOrder == ORD_BUILD_ZERG ||
          w->bOrder == ORD_CONSTRUCTING)
        continue;
      const long long q = D2(w->nX, w->nY, nX, nY);
      if (pBest == NULL || q < qBest) {
        qBest = q;
        pBest = w;
      }
    }
    return pBest;
  }

  // one building placed: from its answer if there is one, else asked for the next thought
  bool Place(WORD t, int nTileX, int nTileY, int nRadius) {
    const TypeInfo &i = Type(t);
    if (!i.bValid || Making(t) > 0 && !IsDepot(t) && t != kit.supply && (Type(t).dwFlags & 0x80000000u) == 0)
      return false;
    if (!Has(i.nMinerals, i.nGas))
      return false;
    for (const PlaceAnswer &a : o.places) {
      if (a.ask.wType != t)
        continue;
      if (a.tiles.empty()) {
        ++m.nNoPlace;
        m.wLastNoPlace = t;
        m.noPlaceUntil[t] = o.nFrame + 24;
        m.nNoPlaceX = a.ask.nTileX;
        m.nNoPlaceY = a.ask.nTileY;
        // a base with no place for its depot is left for three minutes
        const World &w = TheWorld();
        if (m.badBaseUntil.size() < w.bases.size())
          m.badBaseUntil.resize(w.bases.size(), 0);
        for (size_t b = 0; IsDepot(t) && b < w.bases.size(); b++)
          if (w.bases[b].nTileX == a.ask.nTileX && w.bases[b].nTileY == a.ask.nTileY)
            m.badBaseUntil[b] = o.nFrame + 3 * kMinute;
        // a geyser it cannot build on (another's refinery out of sight) is left for three minutes
        if (t == kit.gas) {
          m.nBadGasX = a.ask.nTileX;
          m.nBadGasY = a.ask.nTileY;
          m.nBadGasUntil = o.nFrame + 3 * kMinute;
        }
        // no room by that pylon: the next, and after four a pylon more
        if ((Type(t).dwFlags & UF_PSI) != 0) {
          ++m.nPowerTurn;
          if (++m.nPowerMissed >= 4) {
            m.bPylonWanted = true;
            m.nPowerMissed = 0;
          }
        }
        // no room at the site: the next base it holds, after time for a pylon there
        if (!IsDepot(t) && t != kit.gas && t != kit.supply && o.nFrame >= m.nSiteSince + 40 * 24) {
          ++m.nSiteTurn;
          m.nSiteSince = o.nFrame;
        }
        continue;
      }
      bool bUsed = false;  // an answer gives one building
      for (const Pending &p : m.pending)
        bUsed = bUsed || (p.wType == t && p.nTileX == a.tiles[0] && p.nTileY == a.tiles[1]);
      if (bUsed)
        continue;
      const int tx = a.tiles[0], ty = a.tiles[1];
      const ObsUnit *pWorker = NULL;
      for (const ObsUnit *w : workers)
        if (w->dwId == a.ask.dwBuilder && !Building(w->dwId))
          pWorker = w;
      if (pWorker == NULL)
        pWorker = BuilderNear(tx * 32, ty * 32);
      if (pWorker == NULL || !ord.Can())
        return false;
      if (!ord.Select1(pWorker->dwId) || !ord.Placebox(kit.buildOrder, t, tx, ty))
        return false;
      m.pending.push_back({t, tx, ty, pWorker->dwId, o.nFrame});
      ++m.nPlaced;
      if ((Type(t).dwFlags & UF_PSI) != 0)
        m.nPowerMissed = 0;
      Reserve(i.nMinerals, i.nGas);
      ++making[t];
      return true;
    }
    // a few asked a thought, in the order wanted
    if (out.asks.size() >= 4)
      return false;
    auto iWait = m.noPlaceUntil.find(t);
    if (iWait != m.noPlaceUntil.end() && o.nFrame < iWait->second) {
      Reserve(i.nMinerals, i.nGas);
      return false;
    }
    for (const PlaceAsk &a : out.asks)
      if (a.wType == t)
        return false;
    const ObsUnit *pWorker = BuilderNear(nTileX * 32, nTileY * 32);
    PlaceAsk ask;
    ask.wType = t;
    ask.dwBuilder = pWorker != NULL ? pWorker->dwId : 0;
    ask.nTileX = nTileX;
    ask.nTileY = nTileY;
    ask.nRadius = nRadius;
    ask.nTag = ++m.nTag;
    ++m.nAsked;
    out.asks.push_back(ask);
    Reserve(i.nMinerals, i.nGas);
    return false;
  }

  void Build() {
    const World &w = TheWorld();
    // what Produce and Unlock asked for, with the money kept for it
    nMinerals += nWantMinerals;
    nGas += nWantGas;
    nWantMinerals = nWantGas = 0;
    size_t nWantsDone = 0;
    PlaceWants(&nWantsDone);
    // gas: a refinery on the nearest free geyser at a base it holds
    const bool bTechGas = m.nTier >= 2 || Family(m.nStyle) == STYLE_TECH || Family(m.nStyle) == STYLE_AIR;
    const int nGasWanted = (std::max)(nGasAsked, m.nStyle == STYLE_RUSH ? 0 : bTechGas ? static_cast<int>(depots.size()) * 2 : 1);
    // the geysers are the map's at the bases it holds, as a person remembers them out of sight
    // a zerg's first only once its pool is begun: the larvae go to drones and zerglings first
    const bool bGasTime = o.nRace != RACE_ZERG || (Total(T_SPAWNING_POOL) > 0 && workers.size() >= 12);
    if (kit.gas != TYPE_NONE && Total(kit.gas) < nGasWanted && workers.size() >= 10 && Making(kit.gas) == 0 &&
        bGasTime) {
      bool bDone = false;
      for (size_t b = 0; b < w.bases.size() && !bDone; b++) {
        if (m.owned[b] == 0)
          continue;
        for (const auto &g : w.bases[b].geysers) {
          bool bTaken = false;  // a refinery of its own or another's there
          for (const ObsUnit *x : buildings)
            bTaken = bTaken || (IsGasBuilding(x->wType) && D2(x->nX, x->nY, g.first, g.second) < 2LL * 32 * 2 * 32);
          for (const ObsUnit &x : o.seen)
            bTaken = bTaken || (IsGasBuilding(x.wType) && D2(x.nX, x.nY, g.first, g.second) < 2LL * 32 * 2 * 32);
          const int nTileX = (g.first - 64) / 32, nTileY = (g.second - 32) / 32;
          bTaken = bTaken || (nTileX == m.nBadGasX && nTileY == m.nBadGasY && o.nFrame < m.nBadGasUntil);
          if (!bTaken) {
            Place(kit.gas, nTileX, nTileY, 0);
            bDone = true;
            break;
          }
        }
      }
    }
    // the expansion Produce kept the money for
    if (nExpandBase >= 0) {
      nMinerals += Type(kit.depot).nMinerals;
      nGas += Type(kit.depot).nGas;
      Place(kit.depot, w.bases[nExpandBase].nTileX, w.bases[nExpandBase].nTileY, 1);
    }
    // a protoss builds nothing but pylons and nexuses without power: a pylon first
    if (o.nRace == RACE_PROTOSS && Total(T_PYLON) == 0 && o.nSupplyUsed >= 14)
      Want(T_PYLON);
    // and a pylon at a new site, so what goes there has power
    if (o.nRace == RACE_PROTOSS && m.nSiteTurn > 0 && Making(T_PYLON) == 0) {
      int nTileX, nTileY, nRadius;
      SiteFor(T_GATEWAY, &nTileX, &nTileY, &nRadius);
      bool bPowered = false;
      for (const ObsUnit *b : buildings)
        bPowered = bPowered || (b->wType == T_PYLON && D2(b->nX, b->nY, nTileX * 32, nTileY * 32) < 7LL * 32 * 7 * 32);
      if (!bPowered)
        Want(T_PYLON);
    }
    // more production when money piles up; one that takes gas only while there is gas for it
    if (nMinerals > 350 + o.nFrame / 100) {
      WORD wProd = TYPE_NONE;
      const bool bGasFor = nGas >= 250;
      if (o.nRace == RACE_TERRAN)
        wProd = Family(m.nStyle) == STYLE_AIR && Have(T_STARPORT) > 0 && bGasFor ? T_STARPORT
              : m.nTier >= 2 && Have(T_FACTORY) > 0 && Total(T_FACTORY) < Total(T_BARRACKS) && nGas >= 100 ? T_FACTORY
              : T_BARRACKS;
      else if (o.nRace == RACE_PROTOSS)
        wProd = Family(m.nStyle) == STYLE_AIR && Have(T_STARGATE) > 0 && bGasFor ? T_STARGATE : T_GATEWAY;
      else if (o.nRace == RACE_ZERG && larvae.empty() &&
               Total(T_HATCHERY) + Total(T_LAIR) + Total(T_HIVE) < 1 + static_cast<int>(workers.size()) / 9)
        wProd = T_HATCHERY;  // a macro hatchery
      const int nProd = Total(T_BARRACKS) + Total(T_FACTORY) + Total(T_STARPORT) + Total(T_GATEWAY) + Total(T_STARGATE) +
                        Total(T_HATCHERY) + Total(T_LAIR) + Total(T_HIVE);
      if (wProd != TYPE_NONE && TreeMet(wProd) && nProd < 4 + static_cast<int>(workers.size()) / 5) {
        int nTileX, nTileY, nRadius;
        SiteFor(wProd, &nTileX, &nTileY, &nRadius);
        Place(wProd, nTileX, nTileY, nRadius);
      }
    }
    // static defence: by style, and against what it saw
    int nDefWanted = style.nDefencesPerBase * static_cast<int>(depots.size());
    if (m.bEnemyRushed)
      nDefWanted += 2;
    // outmatched by what it guesses: a defence a base to hold until the army is up
    if (m.nEnemyGuess > nArmyValue && o.nFrame > 5 * kMinute && !style.bAllIn)
      nDefWanted += static_cast<int>(depots.size()) < 3 ? static_cast<int>(depots.size()) : 3;
    const WORD wDef = m.nEnemyAir * 3 > m.nEnemyArmy && m.nEnemyArmy > 0 ? kit.defenceAir : kit.defenceGround;
    const WORD wBuilt = o.nRace == RACE_ZERG ? T_CREEP_COLONY : wDef;
    const int nDefHave = Total(T_BUNKER) + Total(T_TURRET) + Total(T_CANNON) + Total(T_SUNKEN) + Total(T_SPORE) +
                         Total(T_CREEP_COLONY);
    // a bunker fights only with infantry in it: past the first, one for each four
    if (wBuilt == T_BUNKER)
      nDefWanted = (std::min)(nDefWanted, Total(T_TURRET) + 1 + (Have(T_MARINE) + Have(T_FIREBAT)) / 4);
    // flyers wanted and its supply full: a zerg's drones become colonies, a supply each freed
    if (o.nRace == RACE_ZERG && m.bNeedAir && o.nSupplyUsed >= 2 * 192 && workers.size() > 30 &&
        Making(T_CREEP_COLONY) < 2)
      nDefWanted = nDefHave + 1;
    if (wBuilt != TYPE_NONE && nDefHave < nDefWanted && o.nFrame > kMinute && TreeMet(wBuilt)) {
      int nTileX, nTileY, nRadius;
      SiteFor(wBuilt, &nTileX, &nTileY, &nRadius);
      Place(wBuilt, nTileX, nTileY, nRadius);
    } else if (wBuilt != TYPE_NONE && nDefHave < nDefWanted && !TreeMet(wBuilt)) {
      Unlock(wBuilt, 0);
    }
    if (m.bEnemyCloak && Total(kit.detector) == 0 && kit.detector != TYPE_NONE && o.nRace != RACE_ZERG) {
      if (TreeMet(kit.detector)) {
        int nTileX, nTileY, nRadius;
        SiteFor(kit.detector, &nTileX, &nTileY, &nRadius);
        Place(kit.detector, nTileX, nTileY, nRadius);
      } else {
        Unlock(kit.detector, 0);
      }
    }
    // a zerg's colonies become sunkens or spores
    for (const ObsUnit *b : buildings)
      if (b->wType == T_CREEP_COLONY && (b->wFlags & (OF_COMPLETE | OF_BUSY)) == OF_COMPLETE) {
        const WORD t = wDef == T_SPORE ? T_SPORE : T_SUNKEN;
        if (TreeMet(t) && Afford(t) && ord.Can() && ord.Select1(b->dwId) && ord.MorphBuilding(t))
          Spend(t);
        else if (!TreeMet(t))
          Unlock(t, 0);
      }
    // lair and hive when the tier calls for them
    if (o.nRace == RACE_ZERG && m.nTier >= 2 && Total(T_LAIR) + Total(T_HIVE) == 0 && TreeMet(T_LAIR))
      MorphOrAddon(T_LAIR);
    if (o.nRace == RACE_ZERG && m.nTier >= 3 && Total(T_HIVE) == 0 && Have(T_LAIR) > 0) {
      if (TreeMet(T_HIVE))
        MorphOrAddon(T_HIVE);
      else
        Unlock(T_HIVE, 0);
    }
    // what was wanted since the first pass
    nMinerals += nWantMinerals;
    nGas += nWantGas;
    nWantMinerals = nWantGas = 0;
    PlaceWants(&nWantsDone);
  }

  // ---- army ----

  void Members(Squad &sq) {
    std::vector<DWORD> keep;
    long long qX = 0, qY = 0;
    sq.nValue = 0;
    for (DWORD id : sq.units)
      if (const ObsUnit *a = Unit(id)) {
        keep.push_back(id);
        qX += a->nX;
        qY += a->nY;
        sq.nValue += Type(a->wType).nValue;
      }
    sq.units.swap(keep);
    sq.nCount = static_cast<int>(sq.units.size());
    if (sq.nCount > 0) {
      sq.nCenterX = static_cast<int>(qX / sq.nCount);
      sq.nCenterY = static_cast<int>(qY / sq.nCount);
    }
  }

  const ObsUnit *Unit(DWORD id) const {
    if (armyById.size() != army.size()) {
      armyById.clear();
      for (const ObsUnit *a : army)
        armyById.push_back({a->dwId, a});
      std::sort(armyById.begin(), armyById.end(),
                [](const std::pair<DWORD, const ObsUnit *> &x, const std::pair<DWORD, const ObsUnit *> &y) {
                  return x.first < y.first;
                });
    }
    auto i = std::lower_bound(armyById.begin(), armyById.end(), std::make_pair(id, static_cast<const ObsUnit *>(NULL)),
                              [](const std::pair<DWORD, const ObsUnit *> &x, const std::pair<DWORD, const ObsUnit *> &y) {
                                return x.first < y.first;
                              });
    return i != armyById.end() && i->first == id ? i->second : NULL;
  }

  // the enemy's worth near a place, from what it sees and remembers
  int EnemyNear(int nX, int nY, int nRange) const {
    const int kNearCell = 256;
    if (!bNearMade) {
      bNearMade = true;
      nNearCellsX = TheWorld().nMapW * 32 / kNearCell + 1;
      nNearCellsY = TheWorld().nMapH * 32 / kNearCell + 1;
      std::vector<int> cells;
      std::vector<Near> all;
      for (const auto &kv : m.enemy) {
        const Seen &s = kv.second;
        if (o.nFrame - s.nFrame > 24 * 30 && !s.bBuilding)
          continue;
        if (!Fights(s.wType) || IsWorker(s.wType))
          continue;
        const int cx = (std::max)(0, (std::min)(nNearCellsX - 1, s.nX / kNearCell));
        const int cy = (std::max)(0, (std::min)(nNearCellsY - 1, s.nY / kNearCell));
        cells.push_back(cy * nNearCellsX + cx);
        all.push_back({s.nX, s.nY, Type(s.wType).nValue});
      }
      nearStart.assign(static_cast<size_t>(nNearCellsX) * nNearCellsY + 1, 0);
      for (int c : cells)
        ++nearStart[static_cast<size_t>(c) + 1];
      for (size_t c = 1; c < nearStart.size(); c++)
        nearStart[c] += nearStart[c - 1];
      std::vector<int> fill(nearStart.begin(), nearStart.end() - 1);
      nearList.resize(all.size());
      for (size_t k = 0; k < all.size(); k++)
        nearList[static_cast<size_t>(fill[static_cast<size_t>(cells[k])]++)] = all[k];
    }
    int nValue = 0;
    const long long q = static_cast<long long>(nRange) * nRange;
    const int x0 = (std::max)(0, (nX - nRange) / kNearCell), x1 = (std::min)(nNearCellsX - 1, (nX + nRange) / kNearCell);
    const int y0 = (std::max)(0, (nY - nRange) / kNearCell), y1 = (std::min)(nNearCellsY - 1, (nY + nRange) / kNearCell);
    for (int cy = y0; cy <= y1; cy++)
      for (int cx = x0; cx <= x1; cx++) {
        const size_t c = static_cast<size_t>(cy) * nNearCellsX + cx;
        for (int k = nearStart[c]; k < nearStart[c + 1]; k++)
          if (D2(nearList[k].nX, nearList[k].nY, nX, nY) <= q)
            nValue += nearList[k].nValue;
      }
    return nValue;
  }

  // the stretch of ground a point is on, 0 none or not known
  int AreaAt(int nX, int nY) const {
    const World &w = TheWorld();
    if (nX < 0 || nY < 0 || w.nCellsX <= 0)
      return 0;
    const size_t c = static_cast<size_t>(nY / 128) * w.nCellsX + nX / 128;
    return c < w.cellArea.size() ? w.cellArea[c] : 0;
  }
  // a place given up on in the last three minutes, within six tiles
  bool GivenUp(int nX, int nY) const {
    for (const Mind::GaveUp &g : m.givenUp)
      if (o.nFrame - g.nFrame < 3 * kMinute && D2(g.nX, g.nY, nX, nY) < 6LL * 32 * 6 * 32)
        return true;
    return false;
  }
  bool AllFly(const Squad &sq) const {
    for (DWORD id : sq.units)
      if (const ObsUnit *u = Unit(id))
        if ((Type(u->wType).dwFlags & UF_FLYER) == 0)
          return false;
    return !sq.units.empty();
  }

  // where to attack: an enemy building it knows, the nearest to the army, a depot first
  bool AttackTarget(int nFromX, int nFromY, int nNotX, int nNotY, int *pnX, int *pnY, bool bFlies,
                    bool *pbHunt = NULL) const {
    if (pbHunt != NULL)
      *pbHunt = false;
    // a ground army keeps to its own stretch of ground
    int nArea = AreaAt(nFromX, nFromY);
    if (nArea == 0)
      nArea = AreaAt(nHomeX, nHomeY);
    auto reaches = [&](int nX, int nY, bool bBuilding) {
      if (GivenUp(nX, nY))
        return false;
      const int a = AreaAt(nX, nY);
      return bFlies || nArea == 0 || a == nArea || (bBuilding && a == 0);
    };
    const World &w = TheWorld();
    // flyers sent to the islands: what the ground army cannot reach, first
    if (bFlies && m.bNeedAir) {
      const int nHomeArea = AreaAt(nHomeX, nHomeY);
      auto island = [&](int nX, int nY) {
        const int a = AreaAt(nX, nY);
        return a != 0 && nHomeArea != 0 && a != nHomeArea && !GivenUp(nX, nY);
      };
      long long qIsle = -1;
      for (const auto &kv : m.enemy) {
        const Seen &s = kv.second;
        const long long q = D2(s.nX, s.nY, nFromX, nFromY);
        if (s.bBuilding && island(s.nX, s.nY) && (qIsle < 0 || q < qIsle)) {
          qIsle = q;
          *pnX = s.nX;
          *pnY = s.nY;
        }
      }
      if (qIsle >= 0)
        return true;
      int nIsle = -1;
      for (size_t b = 0; b < w.bases.size() && b < m.baseSeen.size(); b++)
        if (m.owned[b] == 0 && island(w.bases[b].nX, w.bases[b].nY) &&
            (m.baseSeen[b] == 0 || o.nFrame - m.baseSeen[b] >= 90 * 24) &&
            (nIsle < 0 || m.baseSeen[b] < m.baseSeen[nIsle]))
          nIsle = static_cast<int>(b);
      if (nIsle >= 0) {
        if (pbHunt != NULL)
          *pbHunt = true;
        *pnX = w.bases[nIsle].nX;
        *pnY = w.bases[nIsle].nY;
        return true;
      }
    }
    long long qBest = -1;
    for (const auto &kv : m.enemy) {
      const Seen &s = kv.second;
      if (!s.bBuilding || !reaches(s.nX, s.nY, true))
        continue;
      if (nNotX >= 0 && D2(s.nX, s.nY, nNotX, nNotY) < 20LL * 32 * 20 * 32)
        continue;
      long long q = D2(s.nX, s.nY, nFromX, nFromY);
      if (IsDepot(s.wType))
        q /= 2;
      if (qBest < 0 || q < qBest || (q == qBest && kv.first < 0)) {
        qBest = q;
        *pnX = s.nX;
        *pnY = s.nY;
      }
    }
    if (qBest >= 0)
      return true;
    // none known: the nearest start not yet looked at
    long long qStart = -1;
    for (size_t s = 0; s < w.startX.size(); s++) {
      const long long q = D2(w.startX[s], w.startY[s], nFromX, nFromY);
      if (!m.startChecked[s] && reaches(w.startX[s], w.startY[s], false) && (qStart < 0 || q < qStart)) {
        qStart = q;
        *pnX = w.startX[s];
        *pnY = w.startY[s];
      }
    }
    if (qStart >= 0)
      return true;
    // then the hunt for what is left: the base not its own it has not looked at for longest,
    // past a minute and a half, the nearer of two alike
    int nBest = -1;
    for (size_t b = 0; b < w.bases.size() && b < m.baseSeen.size(); b++) {
      if (m.owned[b] != 0 || (m.baseSeen[b] != 0 && o.nFrame - m.baseSeen[b] < 90 * 24) ||
          !reaches(w.bases[b].nX, w.bases[b].nY, false))
        continue;
      if (nBest < 0 || m.baseSeen[b] < m.baseSeen[nBest] ||
          (m.baseSeen[b] == m.baseSeen[nBest] && D2(w.bases[b].nX, w.bases[b].nY, nFromX, nFromY) <
                                                     D2(w.bases[nBest].nX, w.bases[nBest].nY, nFromX, nFromY)))
        nBest = static_cast<int>(b);
    }
    if (pbHunt != NULL)
      *pbHunt = true;
    if (nBest >= 0) {
      *pnX = w.bases[nBest].nX;
      *pnY = w.bases[nBest].nY;
      return true;
    }
    // and then anywhere: the cell out of sight longest, past a minute and a half
    int nCell = -1;
    long long qCell = -1;
    for (size_t c = 0; c < m.cellSeen.size() && m.nCellsX > 0; c++) {
      if (m.cellSeen[c] != 0 && o.nFrame - m.cellSeen[c] < 90 * 24)
        continue;
      const int cx = static_cast<int>(c) % m.nCellsX * 128 + 64, cy = static_cast<int>(c) / m.nCellsX * 128 + 64;
      if (cx >= w.nMapW * 32 || cy >= w.nMapH * 32 || !reaches(cx, cy, false))
        continue;
      const long long q = D2(cx, cy, nFromX, nFromY);
      if (nCell < 0 || m.cellSeen[c] < m.cellSeen[nCell] || (m.cellSeen[c] == m.cellSeen[nCell] && q < qCell)) {
        nCell = static_cast<int>(c);
        qCell = q;
      }
    }
    if (nCell >= 0) {
      *pnX = nCell % m.nCellsX * 128 + 64;
      *pnY = nCell / m.nCellsX * 128 + 64;
      return true;
    }
    return false;
  }

  // a target given up on, out of reach: its cell counts as looked at, so the hunt moves on
  void GiveUp(int nX, int nY) {
    m.givenUp.erase(std::remove_if(m.givenUp.begin(), m.givenUp.end(),
                                   [&](const Mind::GaveUp &g) { return o.nFrame - g.nFrame >= 3 * kMinute; }),
                    m.givenUp.end());
    m.givenUp.push_back({nX, nY, o.nFrame});
    const int c = nY / 128 * m.nCellsX + nX / 128;
    if (m.nCellsX > 0 && nX >= 0 && nY >= 0 && c < static_cast<int>(m.cellSeen.size()))
      m.cellSeen[c] = o.nFrame;
    const World &w = TheWorld();
    for (size_t b = 0; b < w.bases.size() && b < m.baseSeen.size(); b++)
      if (D2(w.bases[b].nX, w.bases[b].nY, nX, nY) < 4LL * 32 * 4 * 32)
        m.baseSeen[b] = o.nFrame;
  }

  // a squad in formation, facing a point: melee in front, ranged behind, the back row last, each
  // row in groups along a shallow arc
  void Formation(Squad &sq, int nToX, int nToY, int nStepPx) {
    if (sq.nCount == 0)
      return;
    const long long dx = nToX - sq.nCenterX, dy = nToY - sq.nCenterY;
    const int nLen = ISqrt(dx * dx + dy * dy);
    if (nLen == 0)
      return;
    const int nStep = nLen < nStepPx ? nLen : nStepPx;
    const int fx = sq.nCenterX + static_cast<int>(dx * nStep / nLen), fy = sq.nCenterY + static_cast<int>(dy * nStep / nLen);
    // unit vectors in 1024ths: forward and to the side
    const int ux = static_cast<int>(dx * 1024 / nLen), uy = static_cast<int>(dy * 1024 / nLen);
    const int px = -uy, py = ux;
    std::vector<std::pair<long long, DWORD>> rows[3];
    for (DWORD id : sq.units) {
      const ObsUnit *u = Unit(id);
      if (u == NULL)
        continue;
      const int nRow = IsMelee(u->wType) ? 0 : IsBackRow(u->wType) ? 2 : 1;
      const long long qSide = static_cast<long long>(u->nX - sq.nCenterX) * px + static_cast<long long>(u->nY - sq.nCenterY) * py;
      rows[nRow].push_back({qSide, id});
    }
    const int kGroup = 6, kSpacing = 6 * 22;
    for (int r = 0; r < 3; r++) {
      std::vector<std::pair<long long, DWORD>> &row = rows[r];
      if (row.empty())
        continue;
      std::sort(row.begin(), row.end());
      const int nGroups = (static_cast<int>(row.size()) + kGroup - 1) / kGroup;
      const int nBack = r == 0 ? 0 : r == 1 ? 56 : 128;
      for (int g = 0; g < nGroups && ord.Can(); g++) {
        std::vector<DWORD> ids;
        for (int k = g * kGroup; k < (g + 1) * kGroup && k < static_cast<int>(row.size()); k++)
          ids.push_back(row[k].second);
        const int nSide = (g * 2 - (nGroups - 1)) * kSpacing / 2;
        const int nArc = static_cast<int>(static_cast<long long>(nSide) * nSide / (kSpacing * 8));  // a concave
        const int gx = fx + (nSide * px - (nBack + nArc) * ux) / 1024;
        const int gy = fy + (nSide * py - (nBack + nArc) * uy) / 1024;
        ids = Unsent(ids, ORD_MOVE, gx, gy, 48);
        if (!ids.empty() && ord.Select(ids))
          ord.Target(ORD_MOVE, gx, gy);
      }
    }
    sq.nOrdered = o.nFrame;
  }

  // on the way: the army attack-moves to its target by the game's own paths, and units more
  // than ten tiles ahead of the middle of the army wait at the middle's place for the rest
  void Advance(Squad &sq) {
    std::vector<std::pair<int, DWORD>> by;  // distance to the target, unit
    for (DWORD id : sq.units)
      if (const ObsUnit *u = Unit(id))
        by.push_back({ISqrt(D2(u->nX, u->nY, sq.nTargetX, sq.nTargetY)), id});
    if (by.empty())
      return;
    std::sort(by.begin(), by.end());
    const std::pair<int, DWORD> &mid = by[by.size() / 2];
    const ObsUnit *pMid = Unit(mid.second);
    std::vector<DWORD> ahead, rest;
    for (const auto &e : by)
      (e.first < mid.first - 10 * 32 ? ahead : rest).push_back(e.second);
    Send(ahead, ORD_MOVE, pMid->nX, pMid->nY, 96);
    Send(rest, ORD_ATTACK_MOVE, sq.nTargetX, sq.nTargetY, 64);
    sq.nOrdered = o.nFrame;
  }

  // those of the units not already on this order to within nSlack pixels of the place, nor, for
  // an attack-move, fighting on the way: the order again would only have the game look for
  // their paths anew, and a person leaves a moving army to it; with nThere, nor those idle
  // within nThere pixels of it, already there
  std::vector<DWORD> Unsent(const std::vector<DWORD> &ids, WORD wOrder, int nX, int nY, int nSlack,
                            int nThere = 0) const {
    std::vector<DWORD> out;
    const long long q = static_cast<long long>(nSlack) * nSlack, qThere = static_cast<long long>(nThere) * nThere;
    for (DWORD id : ids) {
      const ObsUnit *u = Unit(id);
      if (u == NULL)
        continue;
      if (wOrder == ORD_ATTACK_MOVE && u->bOrder >= 0x08 && u->bOrder <= 0x0B)
        continue;  // attacking a unit or a place
      if (u->bOrder == wOrder && D2(u->nOrderX, u->nOrderY, nX, nY) <= q)
        continue;
      if (nThere > 0 && (u->wFlags & OF_IDLE) != 0 && D2(u->nX, u->nY, nX, nY) <= qThere)
        continue;
      out.push_back(id);
    }
    return out;
  }

  void Send(const std::vector<DWORD> &all, WORD wOrder, int nX, int nY, int nSlack, int nThere = 0) {
    const std::vector<DWORD> ids = Unsent(all, wOrder, nX, nY, nSlack, nThere);
    for (size_t i = 0, n = static_cast<size_t>(ord.SelectMax()); i < ids.size() && ord.Can(); i += n) {
      std::vector<DWORD> part(ids.begin() + i, ids.begin() + (std::min)(ids.size(), i + n));
      if (ord.Select(part))
        ord.Target(wOrder, nX, nY);
    }
  }

  void AttackMove(Squad &sq, int nX, int nY) {
    Send(sq.units, ORD_ATTACK_MOVE, nX, nY, 64);
    sq.nOrdered = o.nFrame;
  }

  // up to nWant places to look for the enemy at, in the hunt's order (bases not its own, then
  // cells, each out of sight longest first, past a minute and a half, the nearer of two alike),
  // no two within twelve tiles
  std::vector<std::pair<int, int>> HuntPlaces(int nFromX, int nFromY, bool bFlies, size_t nWant) const {
    const World &w = TheWorld();
    int nArea = AreaAt(nFromX, nFromY);
    if (nArea == 0)
      nArea = AreaAt(nHomeX, nHomeY);
    auto reaches = [&](int nX, int nY) {
      if (GivenUp(nX, nY))
        return false;
      const int a = AreaAt(nX, nY);
      return bFlies || nArea == 0 || a == nArea;
    };
    struct Place {
      unsigned nSeen;
      long long q;
      int nX, nY;
      bool operator<(const Place &b) const {
        return nSeen != b.nSeen ? nSeen < b.nSeen : q != b.q ? q < b.q : nY != b.nY ? nY < b.nY : nX < b.nX;
      }
    };
    std::vector<Place> bases, cells;
    for (size_t b = 0; b < w.bases.size() && b < m.baseSeen.size(); b++)
      if (m.owned[b] == 0 && (m.baseSeen[b] == 0 || o.nFrame - m.baseSeen[b] >= 90 * 24) &&
          reaches(w.bases[b].nX, w.bases[b].nY))
        bases.push_back({m.baseSeen[b], D2(w.bases[b].nX, w.bases[b].nY, nFromX, nFromY), w.bases[b].nX, w.bases[b].nY});
    for (size_t c = 0; c < m.cellSeen.size() && m.nCellsX > 0; c++) {
      if (m.cellSeen[c] != 0 && o.nFrame - m.cellSeen[c] < 90 * 24)
        continue;
      const int cx = static_cast<int>(c) % m.nCellsX * 128 + 64, cy = static_cast<int>(c) / m.nCellsX * 128 + 64;
      if (cx < w.nMapW * 32 && cy < w.nMapH * 32 && reaches(cx, cy))
        cells.push_back({m.cellSeen[c], D2(cx, cy, nFromX, nFromY), cx, cy});
    }
    std::sort(bases.begin(), bases.end());
    std::sort(cells.begin(), cells.end());
    bases.insert(bases.end(), cells.begin(), cells.end());
    std::vector<std::pair<int, int>> out;
    for (const Place &pl : bases) {
      if (out.size() >= nWant)
        break;
      bool bNear = false;
      for (const auto &q : out)
        bNear = bNear || D2(pl.nX, pl.nY, q.first, q.second) < 12LL * 32 * 12 * 32;
      if (!bNear)
        out.push_back({pl.nX, pl.nY});
    }
    return out;
  }

  // a hunt by an army three times what it guesses the enemy has: groups of twelve, each to
  // another place to look at, the nearest group to each place in the hunt's order
  bool Sweep(Squad &sq) {
    if (sq.nCount < 24 || sq.nValue < 3 * (std::max)(m.nEnemyGuess, 1))
      return false;
    const size_t nGroups = (std::min)(static_cast<size_t>(12), sq.units.size() / 12);
    const std::vector<std::pair<int, int>> places = HuntPlaces(sq.nCenterX, sq.nCenterY, AllFly(sq), nGroups);
    if (places.size() < 2)
      return false;
    std::vector<std::vector<DWORD>> groups(nGroups);
    std::vector<long long> gx(nGroups, 0), gy(nGroups, 0), gn(nGroups, 0);
    for (size_t k = 0; k < sq.units.size(); k++) {
      const size_t g = k % nGroups;
      groups[g].push_back(sq.units[k]);
      if (const ObsUnit *u = Unit(sq.units[k])) {
        gx[g] += u->nX;
        gy[g] += u->nY;
        ++gn[g];
      }
    }
    std::vector<char> given(nGroups, 0);
    for (size_t i = 0; i < nGroups; i++) {
      const std::pair<int, int> &pl = places[i % places.size()];
      size_t nBest = nGroups;
      long long qBest = 0;
      for (size_t g = 0; g < nGroups; g++) {
        if (given[g] || gn[g] == 0)
          continue;
        const long long q = D2(static_cast<int>(gx[g] / gn[g]), static_cast<int>(gy[g] / gn[g]), pl.first, pl.second);
        if (nBest == nGroups || q < qBest) {
          nBest = g;
          qBest = q;
        }
      }
      if (nBest == nGroups)
        continue;
      given[nBest] = 1;
      Send(groups[nBest], ORD_ATTACK_MOVE, pl.first, pl.second, 64);
    }
    sq.nOrdered = o.nFrame;
    return true;
  }

  void SetState(Squad &sq, int nState) {
    if (sq.nState != nState) {
      sq.nState = nState;
      sq.nSince = o.nFrame;
      sq.nOrdered = 0;
      if (nState != SQ_ADVANCE)
        sq.nViaX = sq.nViaY = -1;
    }
  }

  // a pincer: a big army setting out for a known enemy sends a third of itself round by a flank,
  // sixteen or eleven tiles to a side of the target on the same ground, and holds its line short
  // of the target until they are there
  void Pincer(Squad &main, int nX, int nY) {
    Squad &second = m.squads[SK_SECOND];
    if (main.nKind != SK_MAIN || second.nCount > 0 || main.nCount < 20 || m.bNeedAir || style.bAllIn ||
        Family(m.nStyle) == STYLE_TURTLE || AllFly(main))
      return;
    const long long dx = nX - main.nCenterX, dy = nY - main.nCenterY;
    const int nLen = ISqrt(dx * dx + dy * dy);
    if (nLen < 30 * 32)
      return;  // too near for a way round
    const World &w = TheWorld();
    const int nArea = AreaAt(main.nCenterX, main.nCenterY);
    const int nFirst = static_cast<int>(Rand(&m) & 1);
    int nViaX = -1, nViaY = -1;
    static const int kOff[] = {16 * 32, 11 * 32};
    for (int k = 0; k < 2 && nViaX < 0; k++) {
      const long long nSide = (k ^ nFirst) == 0 ? 1 : -1;
      for (int nOff : kOff) {
        // to the side, and six tiles back toward the army
        const int vx = nX + static_cast<int>((-dy * nSide * nOff - dx * 6 * 32) / nLen);
        const int vy = nY + static_cast<int>((dx * nSide * nOff - dy * 6 * 32) / nLen);
        if (vx < 0 || vy < 0 || vx >= w.nMapW * 32 || vy >= w.nMapH * 32)
          continue;
        if (nArea != 0 && AreaAt(vx, vy) != nArea)
          continue;
        nViaX = vx;
        nViaY = vy;
        break;
      }
    }
    if (nViaX < 0)
      return;
    std::vector<DWORD> moved, left;
    for (size_t i = 0; i < main.units.size(); i++)
      (i % 3 == 2 ? moved : left).push_back(main.units[i]);
    main.units.swap(left);
    second.units.swap(moved);
    Members(main);
    Members(second);
    second.nTargetX = nX;
    second.nTargetY = nY;
    second.bHunt = false;
    SetState(second, SQ_ADVANCE);
    second.nViaX = nViaX;
    second.nViaY = nViaY;
    ++m.nPincers;
  }

  void Army() {
    Squad &main = m.squads[SK_MAIN], &second = m.squads[SK_SECOND], &harass = m.squads[SK_HARASS];
    for (Squad &sq : m.squads)
      Members(sq);
    // new units: fast ones to the raid while it is small, the rest to the main army
    std::vector<DWORD> fresh, inSquads;
    for (const Squad &sq : m.squads)
      inSquads.insert(inSquads.end(), sq.units.begin(), sq.units.end());
    std::sort(inSquads.begin(), inSquads.end());
    for (const ObsUnit *a : army) {
      if (std::binary_search(inSquads.begin(), inSquads.end(), a->dwId))
        continue;
      if (style.bHarass && IsFast(a->wType) && harass.nCount < 8 && o.nFrame > 4 * kMinute)
        harass.units.push_back(a->dwId);
      else
        fresh.push_back(a->dwId);
    }
    // while the main army is out, new units wait at the rally and join it as a group, not one
    // by one into the fight
    const bool bOut = main.nState == SQ_ADVANCE || main.nState == SQ_ENGAGE;
    const size_t nGroup = (std::max)(static_cast<size_t>(6), static_cast<size_t>(main.nCount / 3));
    // a threat small beside an army that is out: the army goes on, and new units answer it
    const bool bSmallThreat = bOut && nThreatValue > 0 && nThreatValue * 4 < main.nValue;
    if (bSmallThreat) {
      if (!fresh.empty() && o.nFrame - m.nReserveOrdered >= 24 * 2) {
        m.nReserveOrdered = o.nFrame;
        const size_t n = static_cast<size_t>(ord.SelectMax());
        for (size_t i = 0; i < fresh.size() && ord.Can(); i += n) {
          std::vector<DWORD> ids(fresh.begin() + i, fresh.begin() + (std::min)(fresh.size(), i + n));
          if (ord.Select(ids))
            ord.Target(ORD_ATTACK_MOVE, nThreatX, nThreatY);
        }
      }
    } else if (!bOut || nThreatValue > 0 || fresh.size() >= nGroup) {
      main.units.insert(main.units.end(), fresh.begin(), fresh.end());
    } else if (!fresh.empty() && o.nFrame - m.nReserveOrdered >= 24 * 6) {
      m.nReserveOrdered = o.nFrame;
      const size_t n = static_cast<size_t>(ord.SelectMax());
      for (size_t i = 0; i < fresh.size() && ord.Can(); i += n) {
        std::vector<DWORD> ids(fresh.begin() + i, fresh.begin() + (std::min)(fresh.size(), i + n));
        if (ord.Select(ids))
          ord.Target(ORD_ATTACK_MOVE, nRallyX, nRallyY);
      }
    }
    // the hunt out of the ground army's reach: its flyers that hit the ground, apart
    if (m.bNeedAir) {
      std::vector<DWORD> keep;
      for (DWORD id : main.units) {
        const ObsUnit *u = Unit(id);
        if (u != NULL && (Type(u->wType).dwFlags & UF_FLYER) != 0 && Type(u->wType).nGroundDps > 0)
          second.units.push_back(id);
        else
          keep.push_back(id);
      }
      main.units.swap(keep);
    }
    for (Squad &sq : m.squads)
      Members(sq);
    for (int k = 0; k < 3; k++)
      m.squads[k].nKind = k;
    // defence first: the main army to the threat, whatever it was doing, unless it is small
    if (nThreatValue > 0 && main.nCount > 0 && !bSmallThreat) {
      SetState(main, SQ_DEFEND);
      if (o.nFrame - main.nOrdered >= 24 || main.nOrdered == 0)
        AttackMove(main, nThreatX, nThreatY);
      main.nTargetX = nThreatX;
      main.nTargetY = nThreatY;
    } else if (main.nState == SQ_DEFEND) {
      SetState(main, SQ_GATHER);
    }
    // an ally asks for help
    int nAllyHelpX = -1, nAllyHelpY = -1, nAllyAttackX = -1, nAllyAttackY = -1;
    for (size_t s = 0; s < o.board.size() && s < o.players.size(); s++) {
      if (o.players[s].bRelation != REL_ALLY || o.board[s].nFrame < 0 || o.nFrame - o.board[s].nFrame > 24 * 10)
        continue;
      if (o.board[s].nHelpX >= 0 && nAllyHelpX < 0) {
        nAllyHelpX = o.board[s].nHelpX;
        nAllyHelpY = o.board[s].nHelpY;
      }
      if (o.board[s].nAttackX >= 0 && nAllyAttackX < 0) {
        nAllyAttackX = o.board[s].nAttackX;
        nAllyAttackY = o.board[s].nAttackY;
      }
    }
    if (main.nState == SQ_GATHER && nAllyHelpX >= 0 && main.nValue > 0 &&
        D2(main.nCenterX, main.nCenterY, nAllyHelpX, nAllyHelpY) < 70LL * 32 * 70 * 32) {
      SetState(main, SQ_DEFEND);
      main.nTargetX = nAllyHelpX;
      main.nTargetY = nAllyHelpY;
      AttackMove(main, nAllyHelpX, nAllyHelpY);
    }
    if (main.nState == SQ_DEFEND && nThreatValue == 0 && main.nTargetX >= 0 &&
        D2(main.nCenterX, main.nCenterY, main.nTargetX, main.nTargetY) < 6LL * 32 * 6 * 32 &&
        EnemyNear(main.nCenterX, main.nCenterY, 10 * 32) == 0)
      SetState(main, SQ_GATHER);
    RunSquad(main, nAllyAttackX, nAllyAttackY);
    // a second front: split from a big main army, at another of the enemy's buildings
    if (second.nCount == 0 && !m.bNeedAir && main.nCount >= 24 && main.nValue > m.nEnemyArmy * 2 &&
        (main.nState == SQ_ADVANCE || main.nState == SQ_ENGAGE) && Family(m.nStyle) != STYLE_TURTLE) {
      std::vector<DWORD> moved;
      for (size_t i = 0; i < main.units.size(); i += 3)
        moved.push_back(main.units[i]);
      std::vector<DWORD> left;
      for (size_t i = 0; i < main.units.size(); i++)
        if (i % 3 != 0)
          left.push_back(main.units[i]);
      main.units.swap(left);
      second.units = moved;
      Members(main);
      Members(second);
      int nX, nY;
      bool bHunt = false;
      if (AttackTarget(second.nCenterX, second.nCenterY, main.nTargetX, main.nTargetY, &nX, &nY, AllFly(second),
                       &bHunt)) {
        second.nTargetX = nX;
        second.nTargetY = nY;
        second.bHunt = bHunt;
        SetState(second, bHunt ? SQ_ENGAGE : SQ_ADVANCE);
      }
    }
    if (second.nCount > 0)
      RunSquad(second, -1, -1);
    if (second.nCount > 0 && second.nState == SQ_GATHER && !m.bNeedAir) {  // back into the main army
      main.units.insert(main.units.end(), second.units.begin(), second.units.end());
      second.units.clear();
    }
    if (harass.nCount > 0)
      Raid(harass);
  }

  void RunSquad(Squad &sq, int nJoinX, int nJoinY) {
    if (sq.nCount == 0)
      return;
    const int nNear = EnemyNear(sq.nCenterX, sq.nCenterY, 12 * 32);
    switch (sq.nState) {
    case SQ_GATHER: {
      // to the rally, but for those standing in the space an army of its size takes there
      if (o.nFrame - sq.nOrdered >= 24 * 8 &&
          D2(sq.nCenterX, sq.nCenterY, nRallyX, nRallyY) > 5LL * 32 * 5 * 32) {
        Send(sq.units, ORD_ATTACK_MOVE, nRallyX, nRallyY, 64, 96 + ISqrt(sq.nCount) * 24);
        sq.nOrdered = o.nFrame;
      }
      // go: by the style's supply, by its strength, in waves, or with an ally's attack
      int nArmy = 0;
      for (DWORD id : sq.units)
        if (const ObsUnit *u = Unit(id))
          nArmy += Type(u->wType).nSupplyUsed;
      const bool bStrong = sq.nValue * 100 >= m.nEnemyGuess * style.nAttackRatio;
      // big enough: the style's supply, or two thirds of it once the game is long, or a full supply
      const bool bBig = nArmy >= style.nAttackSupply * 2 || o.nSupplyUsed >= 360 ||
                        (o.nFrame > 12 * kMinute && nArmy * 3 >= style.nAttackSupply * 4);
      // waves grow with the game, two supply a minute, so a late one is not thrown away
      const bool bWave = style.bWaves && nArmy >= style.nAttackSupply * 2 + static_cast<int>(o.nFrame / kMinute) * 4;
      const bool bJoin = nJoinX >= 0 && sq.nValue * 2 >= m.nEnemyArmy;
      const bool bAirHunt = m.bNeedAir && sq.nKind == SK_SECOND && nArmy >= 12 && AllFly(sq);
      int nX = -1, nY = -1;
      bool bHunt = false;
      if (bJoin) {
        nX = nJoinX;
        nY = nJoinY;
      } else if ((bBig && bStrong) || bWave || bAirHunt) {
        AttackTarget(sq.nCenterX, sq.nCenterY, -1, -1, &nX, &nY, AllFly(sq), &bHunt);
      }
      if (nX >= 0) {
        sq.nTargetX = nX;
        sq.nTargetY = nY;
        sq.bHunt = bHunt;
        // a place to look at is walked to at once; a known enemy is advanced on together
        SetState(sq, bHunt ? SQ_ENGAGE : SQ_ADVANCE);
        ++m.nAttacks;
        if (!bHunt && !bJoin)
          Pincer(sq, nX, nY);
      }
      break;
    }
    case SQ_ADVANCE: {
      const long long q = D2(sq.nCenterX, sq.nCenterY, sq.nTargetX, sq.nTargetY);
      if (nNear > 0 || q < 12LL * 32 * 12 * 32) {
        // in sight of the enemy: fight if it can, hold a line short of it if it cannot
        if (style.bAllIn || sq.nValue * 100 >= nNear * style.nAttackRatio)
          SetState(sq, SQ_ENGAGE);
        else if (sq.nValue * 100 >= nNear * style.nRetreatRatio)
          SetState(sq, SQ_CONTAIN);
        else
          SetState(sq, SQ_RETREAT);
        break;
      }
      // a way round first: to its flank, then on to the target
      if (sq.nViaX >= 0) {
        if (D2(sq.nCenterX, sq.nCenterY, sq.nViaX, sq.nViaY) < 6LL * 32 * 6 * 32 || o.nFrame - sq.nSince > kMinute) {
          sq.nViaX = sq.nViaY = -1;
          sq.nOrdered = 0;
        } else {
          if (o.nFrame - sq.nOrdered >= 48 || sq.nOrdered == 0) {
            Send(sq.units, ORD_ATTACK_MOVE, sq.nViaX, sq.nViaY, 64);
            sq.nOrdered = o.nFrame;
          }
          break;
        }
      }
      // every two seconds: on the way the army keeps together; near the target it forms its line,
      // and holds it while a flank of its own is on the way round
      if (o.nFrame - sq.nOrdered >= 48 || sq.nOrdered == 0) {
        const Squad &flank = m.squads[SK_SECOND];
        const bool bWait = sq.nKind == SK_MAIN && flank.nCount > 0 && flank.nViaX >= 0;
        if (q < 22LL * 32 * 22 * 32)
          Formation(sq, sq.nTargetX, sq.nTargetY, bWait ? 1 : 4 * 32);
        else
          Advance(sq);
      }
      if (o.nFrame - sq.nSince > 4 * kMinute)
        SetState(sq, SQ_ENGAGE);
      break;
    }
    case SQ_ENGAGE: {
      // a hunt that has come to know an enemy building: to it
      if (sq.bHunt && o.nFrame % 48 < 8) {
        int nX, nY;
        bool bHunt = true;
        if (AttackTarget(sq.nCenterX, sq.nCenterY, -1, -1, &nX, &nY, AllFly(sq), &bHunt) && !bHunt) {
          sq.nTargetX = nX;
          sq.nTargetY = nY;
          sq.bHunt = false;
          SetState(sq, SQ_ADVANCE);
          break;
        }
      }
      // a hunt is told again less often: the whole army walks on, or sweeps if far the stronger
      if (o.nFrame - sq.nOrdered >= (sq.bHunt && nNear == 0 ? 240u : 72u) || sq.nOrdered == 0)
        if (!(sq.bHunt && nNear == 0 && Sweep(sq)))
          AttackMove(sq, sq.nTargetX, sq.nTargetY);
      if (!style.bAllIn && nNear > 0 && sq.nValue * 100 < nNear * style.nRetreatRatio) {
        SetState(sq, SQ_RETREAT);
        ++m.nLostFights;
        break;
      }
      // the target taken, or three minutes with nothing in sight (out of reach): the next one, or home
      if (nNear == 0 && (D2(sq.nCenterX, sq.nCenterY, sq.nTargetX, sq.nTargetY) < 5LL * 32 * 5 * 32 ||
                         o.nFrame - sq.nSince > (sq.bHunt ? 90u * 24 : 3u * kMinute))) {
        for (size_t s = 0; s < TheWorld().startX.size(); s++)
          if (D2(TheWorld().startX[s], TheWorld().startY[s], sq.nTargetX, sq.nTargetY) < 8LL * 32 * 8 * 32)
            m.startChecked[s] = 1;
        if (D2(sq.nCenterX, sq.nCenterY, sq.nTargetX, sq.nTargetY) >= 5LL * 32 * 5 * 32)
          GiveUp(sq.nTargetX, sq.nTargetY);
        int nX, nY;
        bool bHunt = false;
        if (AttackTarget(sq.nCenterX, sq.nCenterY, -1, -1, &nX, &nY, AllFly(sq), &bHunt)) {
          sq.nTargetX = nX;
          sq.nTargetY = nY;
          sq.bHunt = bHunt;
          if (bHunt) {  // the next place, its own minute and a half, told at once
            sq.nSince = o.nFrame;
            sq.nOrdered = 0;
          }
          SetState(sq, bHunt ? SQ_ENGAGE : SQ_ADVANCE);
        } else {
          SetState(sq, SQ_GATHER);
        }
      }
      break;
    }
    case SQ_CONTAIN: {
      // hold where it stands, facing the target, until it is strong enough or must leave
      if (o.nFrame - sq.nOrdered >= 24 * 6 || sq.nOrdered == 0) {
        for (size_t i = 0, n = static_cast<size_t>(ord.SelectMax()); i < sq.units.size() && ord.Can(); i += n) {
          std::vector<DWORD> ids(sq.units.begin() + i, sq.units.begin() + (std::min)(sq.units.size(), i + n));
          if (ord.Select(ids))
            ord.Hold();
        }
        sq.nOrdered = o.nFrame;
      }
      if (sq.nValue * 100 >= nNear * style.nAttackRatio)
        SetState(sq, SQ_ENGAGE);
      else if (sq.nValue * 100 < nNear * style.nRetreatRatio)
        SetState(sq, SQ_RETREAT);
      else if (o.nFrame - sq.nSince > 2 * kMinute)
        SetState(sq, SQ_RETREAT);
      break;
    }
    case SQ_RETREAT: {
      if (sq.nOrdered == 0 || o.nFrame - sq.nOrdered >= 96) {
        for (size_t i = 0, n = static_cast<size_t>(ord.SelectMax()); i < sq.units.size() && ord.Can(); i += n) {
          std::vector<DWORD> ids(sq.units.begin() + i, sq.units.begin() + (std::min)(sq.units.size(), i + n));
          if (ord.Select(ids))
            ord.Target(ORD_MOVE, nRallyX, nRallyY);
        }
        sq.nOrdered = o.nFrame;
      }
      if (D2(sq.nCenterX, sq.nCenterY, nRallyX, nRallyY) < 7LL * 32 * 7 * 32 || o.nFrame - sq.nSince > kMinute)
        SetState(sq, SQ_GATHER);
      break;
    }
    case SQ_DEFEND:
      if (sq.nKind != SK_MAIN && o.nFrame - sq.nSince > kMinute)
        SetState(sq, SQ_GATHER);
      break;
    }
  }

  // the raid: fast units at an enemy base's workers, away when the enemy's army comes
  void Raid(Squad &sq) {
    const World &w = TheWorld();
    if (sq.nState == SQ_GATHER || sq.nTargetX < 0) {
      // the enemy base furthest from its main it knows of, else its main
      long long qBest = -1;
      for (const auto &kv : m.enemy)
        if (IsDepot(kv.second.wType)) {
          const long long q = m.nEnemyMainX >= 0 ? D2(kv.second.nX, kv.second.nY, m.nEnemyMainX, m.nEnemyMainY) : 0;
          if (qBest < 0 || q > qBest) {
            qBest = q;
            sq.nTargetX = kv.second.nX;
            sq.nTargetY = kv.second.nY;
          }
        }
      if (qBest < 0)
        return;
      // aim at the mineral line behind the depot
      for (const Base &b : w.bases)
        if (D2(b.nX, b.nY, sq.nTargetX, sq.nTargetY) < 4LL * 32 * 4 * 32) {
          sq.nTargetX = b.nResX;
          sq.nTargetY = b.nResY;
        }
      SetState(sq, SQ_ENGAGE);
    }
    const int nNear = EnemyNear(sq.nCenterX, sq.nCenterY, 9 * 32);
    if (sq.nState == SQ_ENGAGE) {
      if (nNear * 10 > sq.nValue * 13) {
        SetState(sq, SQ_RETREAT);
      } else if (o.nFrame - sq.nOrdered >= 48 || sq.nOrdered == 0) {
        AttackMove(sq, sq.nTargetX, sq.nTargetY);
      }
    } else if (sq.nState == SQ_RETREAT) {
      if (sq.nOrdered == 0 || o.nFrame - sq.nOrdered >= 96) {
        for (size_t i = 0, n = static_cast<size_t>(ord.SelectMax()); i < sq.units.size() && ord.Can(); i += n) {
          std::vector<DWORD> ids(sq.units.begin() + i, sq.units.begin() + (std::min)(sq.units.size(), i + n));
          if (ord.Select(ids))
            ord.Target(ORD_MOVE, nRallyX, nRallyY);
        }
        sq.nOrdered = o.nFrame;
      }
      if (o.nFrame - sq.nSince > 24 * 40) {
        SetState(sq, SQ_GATHER);
        sq.nTargetX = -1;
      }
    }
  }

  // ---- micro ----

  // a terran's bunkers: four of its infantry in each that is done, from the army nearby, and two
  // workers to repair one that is hurt while the enemy is at its bases
  void Bunkers() {
    if (o.nRace != RACE_TERRAN)
      return;
    std::map<DWORD, std::vector<std::pair<DWORD, unsigned>>> keep;
    for (const ObsUnit *b : buildings) {
      if (b->wType != T_BUNKER || (b->wFlags & OF_COMPLETE) == 0)
        continue;
      // those inside stay; one sent and not in after fifteen seconds is let go
      std::vector<std::pair<DWORD, unsigned>> in;
      auto i = m.bunkered.find(b->dwId);
      if (i != m.bunkered.end())
        for (const auto &e : i->second)
          for (const ObsUnit &u : o.own)
            if (u.dwId == e.first && ((u.wFlags & OF_LOADED) != 0 || o.nFrame - e.second < 15 * 24)) {
              in.push_back(e);
              break;
            }
      std::vector<std::pair<long long, const ObsUnit *>> nearby;
      for (const ObsUnit *a : army) {
        if (a->wType != T_MARINE && a->wType != T_FIREBAT && a->wType != T_GHOST)
          continue;
        bool bSent = false;
        for (const auto &kv : keep)
          for (const auto &e : kv.second)
            bSent = bSent || e.first == a->dwId;
        for (const auto &e : in)
          bSent = bSent || e.first == a->dwId;
        const long long q = D2(a->nX, a->nY, b->nX, b->nY);
        if (!bSent && q < 20LL * 32 * 20 * 32)
          nearby.push_back({q, a});
      }
      std::sort(nearby.begin(), nearby.end(),
                [](const std::pair<long long, const ObsUnit *> &x, const std::pair<long long, const ObsUnit *> &y) {
                  return x.first != y.first ? x.first < y.first : x.second->dwId < y.second->dwId;
                });
      std::vector<DWORD> go;
      for (size_t k = 0; k < nearby.size() && in.size() + go.size() < 4; k++)
        go.push_back(nearby[k].second->dwId);
      if (!go.empty() && ord.Can() && ord.Select(go) && ord.RightClickUnit(*b))
        for (DWORD id : go)
          in.push_back({id, o.nFrame});
      keep[b->dwId] = in;
      // repair: two workers while the enemy is at its bases, every two seconds
      if (nThreatValue > 0 && b->nLife < Type(T_BUNKER).nLife && o.nFrame % 48 < 8) {
        std::vector<std::pair<long long, const ObsUnit *>> fix;
        for (const ObsUnit *w : workers)
          if ((w->wFlags & OF_CARRYING) == 0 && w->dwId != m.dwScout && !Building(w->dwId))
            fix.push_back({D2(w->nX, w->nY, b->nX, b->nY), w});
        std::sort(fix.begin(), fix.end(),
                  [](const std::pair<long long, const ObsUnit *> &x, const std::pair<long long, const ObsUnit *> &y) {
                    return x.first != y.first ? x.first < y.first : x.second->dwId < y.second->dwId;
                  });
        std::vector<DWORD> ids;
        for (size_t k = 0; k < fix.size() && k < 2 && fix[k].first < 16LL * 32 * 16 * 32; k++)
          ids.push_back(fix[k].second->dwId);
        if (!ids.empty() && ord.Can() && ord.Select(ids))
          ord.RightClickUnit(*b);
      }
    }
    m.bunkered.swap(keep);
  }

  void Micro() {
    std::vector<DWORD> siege, unsiege, burrow, unburrow, stim;
    for (const ObsUnit *a : army) {
      const int nNear = a->wType == T_TANK || a->wType == T_TANK_SIEGED ? EnemyNear(a->nX, a->nY, 11 * 32) : 0;
      if (a->wType == T_TANK && nNear > 0 && o.techs.size() > 5 && o.techs[5])
        siege.push_back(a->dwId);
      if (a->wType == T_TANK_SIEGED && nNear == 0 && EnemyNear(a->nX, a->nY, 14 * 32) == 0)
        unsiege.push_back(a->dwId);
      if (a->wType == T_LURKER && (a->wFlags & OF_BURROWED) == 0 && EnemyNear(a->nX, a->nY, 7 * 32) > 0)
        burrow.push_back(a->dwId);
      if (a->wType == T_LURKER && (a->wFlags & OF_BURROWED) != 0 && EnemyNear(a->nX, a->nY, 9 * 32) == 0)
        unburrow.push_back(a->dwId);
      if ((a->wType == T_MARINE || a->wType == T_FIREBAT) && a->nLife >= 30 && o.techs.size() > 0 && o.techs[0] &&
          EnemyNear(a->nX, a->nY, 6 * 32) > 0 && Rand(&m) % 4 == 0)
        stim.push_back(a->dwId);
    }
    if (!siege.empty() && ord.Can() && ord.Select(siege))
      ord.Siege();
    if (!unsiege.empty() && ord.Can() && ord.Select(unsiege))
      ord.Unsiege();
    if (!burrow.empty() && ord.Can() && ord.Select(burrow))
      ord.Burrow();
    if (!unburrow.empty() && ord.Can() && ord.Select(unburrow))
      ord.Unburrow();
    if (stim.size() >= 4 && ord.Can() && ord.Select(stim))
      ord.Stim();
    // interceptors and scarabs
    for (const ObsUnit &u : o.own) {
      if ((u.wType != T_CARRIER && u.wType != T_REAVER) || (u.wFlags & OF_COMPLETE) == 0 || !ord.Can())
        continue;
      const int nFull = u.wType == T_CARRIER ? 4 : 3;
      const WORD wFighter = u.wType == T_CARRIER ? T_INTERCEPTOR : T_SCARAB;
      if (u.nHangar < nFull && nMinerals >= Type(wFighter).nMinerals && u.wMaking == TYPE_NONE) {
        if (ord.Select1(u.dwId) && ord.BuildFighter())
          nMinerals -= Type(wFighter).nMinerals;
      }
    }
    // high templar in pairs become archons when the mix wants them and storm is not researched
    if (o.nRace == RACE_PROTOSS && (o.techs.size() <= 19 || o.techs[19] == 0) && m.nTier >= 3) {
      std::vector<DWORD> templars;
      for (const ObsUnit &u : o.own)
        if (u.wType == T_HIGH_TEMPLAR && (u.wFlags & OF_COMPLETE) != 0 && templars.size() < 2)
          templars.push_back(u.dwId);
      if (templars.size() == 2 && ord.Can() && ord.Select(templars))
        ord.SummonArchon();
    }
  }

  // ---- scouting ----

  void Scout() {
    const World &w = TheWorld();
    // the first scout: a worker, or a zerg's overlord, round the starts it has not seen
    if (m.dwScout == 0 && o.nSupplyUsed >= (m.nStyle == STYLE_RUSH ? 20 : 18) && o.nFrame < 6 * kMinute &&
        m.nWorkerScouts < (m.nStyle == STYLE_RUSH ? 1 : 2)) {
      bool bUnchecked = false;
      for (BYTE b : m.startChecked)
        bUnchecked = bUnchecked || b == 0;
      if (bUnchecked) {
        const ObsUnit *pScout = BuilderNear(nHomeX, nHomeY);  // a worker: an overlord would be shot down
        if (pScout != NULL) {
          m.dwScout = pScout->dwId;
          m.nScoutSince = o.nFrame;
          ++m.nWorkerScouts;
        }
      }
    }
    if (m.dwScout != 0) {
      const ObsUnit *pScout = NULL;
      for (const ObsUnit &u : o.own)
        if (u.dwId == m.dwScout)
          pScout = &u;
      if (pScout == NULL || o.nFrame - m.nScoutSince > 5 * kMinute) {
        if (pScout != NULL && IsWorker(pScout->wType) && ord.Can() && ord.Select1(pScout->dwId))
          ord.Target(ORD_MOVE, nHomeX, nHomeY);
        m.dwScout = 0;
      } else {
        int nNext = -1;
        long long qBest = -1;
        for (size_t s = 0; s < w.startX.size(); s++) {
          if (m.startChecked[s])
            continue;
          const long long q = D2(pScout->nX, pScout->nY, w.startX[s], w.startY[s]);
          if (q < 6LL * 32 * 6 * 32) {
            m.startChecked[s] = 1;
            continue;
          }
          if (qBest < 0 || q < qBest) {
            qBest = q;
            nNext = static_cast<int>(s);
          }
        }
        if (nNext < 0) {
          if (IsWorker(pScout->wType) && ord.Can() && ord.Select1(pScout->dwId))
            ord.Target(ORD_MOVE, nHomeX, nHomeY);
          m.dwScout = 0;
        } else if (pScout->bOrder != ORD_MOVE || (o.nFrame % 96) < 8) {
          if (ord.Can() && ord.Select1(pScout->dwId))
            ord.Target(ORD_MOVE, w.startX[nNext], w.startY[nNext]);
        }
      }
    }
    // later: a fast unit to a base it has not seen for a while, every two minutes
    if (o.nFrame >= m.nNextLateScout && o.nFrame > 7 * kMinute && !army.empty()) {
      m.nNextLateScout = o.nFrame + 2 * kMinute;
      const ObsUnit *pFast = NULL;
      for (const ObsUnit *a : army)
        if (IsFast(a->wType) && pFast == NULL)
          pFast = a;
      if (pFast == NULL)
        pFast = army[Rand(&m) % army.size()];
      if (!w.bases.empty() && ord.Can() && ord.Select1(pFast->dwId)) {
        const Base &b = w.bases[Rand(&m) % w.bases.size()];
        ord.Target(ORD_ATTACK_MOVE, b.nX, b.nY);
      }
    }
  }

  // ---- the team ----

  void Post() {
    BoardPost &p = out.post;
    p.nFrame = static_cast<int>(o.nFrame);
    const Squad &main = m.squads[SK_MAIN];
    if (main.nState == SQ_ADVANCE || main.nState == SQ_ENGAGE) {
      p.nAttackX = main.nTargetX;
      p.nAttackY = main.nTargetY;
    }
    if (m.nHelpX >= 0 && nThreatValue > nArmyValue / 2) {
      p.nHelpX = m.nHelpX;
      p.nHelpY = m.nHelpY;
    }
    p.nStrength = nArmyValue;
    Mind::Report &r = m.report;
    r.nFrame = o.nFrame;
    r.nMinerals = o.nMinerals;
    r.nGas = o.nGas;
    r.nSupplyUsed = o.nSupplyUsed;
    r.nSupplyMax = o.nSupplyMax;
    r.nWorkers = static_cast<int>(workers.size());
    r.nArmy = static_cast<int>(army.size());
    r.nArmyValue = nArmyValue;
    r.nBases = static_cast<int>(depots.size());
    r.nThreat = nThreatValue;
    r.nActions = ord.Used();
    r.nFreeMinerals = nMinerals;
    r.nFreeGas = nGas;
    r.nArmyMade = nArmyMade;
    r.nArmyWhy = nArmyWhy;
    r.nIdle = r.nProducers = 0;
    for (const ObsUnit *b : buildings)
      if ((b->wFlags & OF_COMPLETE) != 0 && (Type(b->wType).dwFlags & 0x80000000u) != 0 && !IsDepot(b->wType)) {
        ++r.nProducers;
        r.nIdle += (b->wFlags & OF_BUSY) == 0 && b->wMaking == TYPE_NONE ? 1 : 0;
      }
    for (int k = 0; k < 3; k++) {
      r.anState[k] = m.squads[k].nState;
      r.anCount[k] = m.squads[k].nCount;
    }
    r.wants = wants;
    r.nTargetX = main.nState == SQ_GATHER ? -1 : main.nTargetX / 32;
    r.nTargetY = main.nState == SQ_GATHER ? -1 : main.nTargetY / 32;
    r.nKnown = r.nKnownAir = 0;
    r.nAirWeight = m.nAirWeight;
    for (const auto &kv : m.enemy)
      if (kv.second.bBuilding) {
        ++r.nKnown;
        r.nKnownAir += kv.second.bAir ? 1 : 0;
      }
    r.buildings.clear();
    std::map<WORD, int> counts;
    for (const ObsUnit *b : buildings)
      ++counts[b->wType];
    if (kit.larva != TYPE_NONE)
      counts[kit.larva] = static_cast<int>(larvae.size());
    for (const auto &kv : counts)
      r.buildings.push_back(kv);
  }
};

}  // namespace

Mind *MindNew(int nSlot, int nStyle, unsigned long long qSeed, int nApm) {
  Mind *m = new Mind();
  m->nSlot = nSlot;
  m->nChosenStyle = nStyle >= 0 && nStyle < STYLES ? nStyle : STYLE_ADAPTIVE;
  m->nStyle = m->nChosenStyle == STYLE_ADAPTIVE ? STYLE_BALANCED : m->nChosenStyle;
  m->qRand = qSeed * 2862933555777941757ULL + 3037000493ULL + static_cast<unsigned>(nSlot);
  m->nApm = nApm > 0 ? nApm : 600;
  return m;
}

void MindFree(Mind *pMind) {
  delete pMind;
}

void Think(Mind *pMind, const Obs &obs, Thought *pOut) {
  Mind &m = *pMind;
  pOut->cmds.clear();
  pOut->asks.clear();
  pOut->post = BoardPost();
  if (!TheWorld().bReady)
    return;
  // the actions it may take: a minute's, spread over the frames, up to two seconds' worth at once
  const unsigned nFrames = m.nLastFrame == 0 ? 8 : obs.nFrame - m.nLastFrame;
  m.nLastFrame = obs.nFrame;
  const long long qCap = static_cast<long long>(m.nApm) * 1000 / 30 + 8000;
  m.qTokens += static_cast<long long>(nFrames) * m.nApm * 1000 / kMinute;
  if (m.qTokens > qCap)
    m.qTokens = qCap;
  const int nActions = static_cast<int>(m.qTokens / 1000);
  Thinker t(pMind, obs, pOut, nActions);
  t.Run();
  pOut->nActions = t.Ord().Used();
  m.qTokens -= static_cast<long long>(pOut->nActions) * 1000;
  m.qActions += pOut->nActions;
  m.selection = t.Ord().Selection();
}

int MindStyle(const Mind *pMind) {
  return pMind->nStyle;
}

const char *StyleName(int nStyle) {
  return nStyle >= 0 && nStyle < STYLES ? kStyles[nStyle].pszName : "?";
}

void MindReport(Mind *pMind, char *psz, size_t nSize) {
  static const char *const kStates[] = {"gather", "advance", "engage", "retreat", "defend", "contain"};
  static const char *const kWhy[] = {"", "its tree", "minerals or gas", "supply", "actions", "a maker", "its command", "no type of the mix to make"};
  const Mind::Report &r = pMind->report;
  int n = snprintf(psz, nSize,
                      "frame %u: %s tier %d, %d/%d minerals/gas, supply %d/%d, %d workers, %d bases, army %d worth %d"
                      " (enemy's seen %d, guessed %d), threat %d, squads %s %d, %s %d, %s %d, %d attacks (%d pincers), %d lost,"
                      " %lld actions a minute; wants",
                      r.nFrame, StyleName(pMind->nStyle), pMind->nTier, r.nMinerals, r.nGas, r.nSupplyUsed / 2,
                      r.nSupplyMax / 2, r.nWorkers, r.nBases, r.nArmy, r.nArmyValue, pMind->nEnemyArmy,
                      pMind->nEnemyGuess, r.nThreat,
                      kStates[r.anState[0]], r.anCount[0], kStates[r.anState[1]], r.anCount[1], kStates[r.anState[2]],
                      r.anCount[2], pMind->nAttacks, pMind->nPincers, pMind->nLostFights,
                      r.nFrame > pMind->nReportFrame
                          ? (pMind->qActions - pMind->qReportActions) * kMinute / (r.nFrame - pMind->nReportFrame)
                          : 0);
  pMind->qReportActions = pMind->qActions;  // the next line's minute starts here
  pMind->nReportFrame = r.nFrame;
  for (size_t i = 0; i < r.wants.size() && n > 0 && static_cast<size_t>(n) + 8 < nSize; i++)
    n += snprintf(psz + n, nSize - n, " %u", r.wants[i]);
  if (n > 0 && static_cast<size_t>(n) + 160 < nSize)
    n += snprintf(psz + n, nSize - n,
                  "; left %d/%d, producers idle %d of %d%s, army made %d%s%s; target %d,%d, enemy buildings %d (%d lifted), air %d;"
                  " short of actions %d; places asked %d, none %d (last %u at %d,%d), placed %d, never begun %d (last %u);"
                  " buildings",
                  r.nFreeMinerals, r.nFreeGas, r.nIdle, r.nProducers, pMind->bHolding ? ", holding" : "", r.nArmyMade,
                  r.nArmyWhy != 0 ? ", the first not for " : "", kWhy[r.nArmyWhy < 8 ? r.nArmyWhy : 0], r.nTargetX, r.nTargetY, r.nKnown, r.nKnownAir,
                  r.nAirWeight, pMind->nShort, pMind->nAsked, pMind->nNoPlace,
                  pMind->wLastNoPlace, pMind->nNoPlaceX, pMind->nNoPlaceY, pMind->nPlaced, pMind->nLapsed, pMind->wLastLapsed);
  for (size_t i = 0; i < r.buildings.size() && n > 0 && static_cast<size_t>(n) + 12 < nSize; i++)
    n += snprintf(psz + n, nSize - n, " %u:%d", r.buildings[i].first, r.buildings[i].second);
}

}  // namespace hxai

namespace hxai {

// For the log: each base as the seat knows it, its tile, held, the frame last in sight and
// the starts it has checked.
void MindBases(Mind *pMind, unsigned nFrame, char *psz, size_t nSize) {
  const World &w = TheWorld();
  int n = snprintf(psz, nSize, "bases:");
  for (size_t b = 0; b < w.bases.size() && n > 0 && static_cast<size_t>(n) + 40 < nSize; b++)
    n += snprintf(psz + n, nSize - n, " %d,%d%s%s seen %d;", w.bases[b].nX / 32, w.bases[b].nY / 32,
                  b < pMind->owned.size() && pMind->owned[b] ? " held" : "", w.bases[b].bStart ? " start" : "",
                  b < pMind->baseSeen.size() ? static_cast<int>(pMind->baseSeen[b]) : -1);
  for (size_t s = 0; s < w.startX.size() && n > 0 && static_cast<size_t>(n) + 24 < nSize; s++)
    n += snprintf(psz + n, nSize - n, " start %d,%d %s;", w.startX[s] / 32, w.startY[s] / 32,
                  s < pMind->startChecked.size() && pMind->startChecked[s] ? "checked" : "not");
  for (const Mind::GaveUp &g : pMind->givenUp)
    if (n > 0 && static_cast<size_t>(n) + 24 < nSize && nFrame - g.nFrame < 3 * kMinute)
      n += snprintf(psz + n, nSize - n, " gave up %d,%d;", g.nX / 32, g.nY / 32);
}

}  // namespace hxai
