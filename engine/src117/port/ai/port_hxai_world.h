// port_hxai_world.h -- what Hyperion AI knows: the game's types and tree, the map's bases, and a
// seat's observation (port_hxai.h). The types, tree and bases are made once as a game starts,
// on the game's thread, and only read after; an observation is made on the game's thread at
// one frame and read by that seat's think job alone.
#pragma once
#include <windows.h>
#include <vector>

namespace hxai {

// gulUnitTypeFlags' bits Hyperion AI reads.
enum : DWORD {
  UF_BUILDING = 0x00000001,
  UF_ADDON = 0x00000002,
  UF_FLYER = 0x00000004,
  UF_WORKER = 0x00000008,
  UF_SUBUNIT = 0x00000010,
  UF_DEPOT = 0x00001000,
  UF_RESOURCE = 0x00002000,
  UF_DETECTOR = 0x00008000,
  UF_CREEP = 0x00020000,
  UF_PSI = 0x00080000,
  UF_BURROWABLE = 0x00100000,
  UF_CASTER = 0x00200000,
  UF_PERMACLOAK = 0x00400000,
  UF_TWO_IN_EGG = 0x00000400,
};

enum Race { RACE_ZERG = 0, RACE_TERRAN = 1, RACE_PROTOSS = 2, RACE_OTHER = 3 };

const WORD TYPE_NONE = 0xE4;

// The classic types Hyperion AI names. A mod's race plays by the tree alone.
enum : WORD {
  T_MARINE = 0x00, T_GHOST = 0x01, T_VULTURE = 0x02, T_GOLIATH = 0x03, T_TANK = 0x05, T_SCV = 0x07,
  T_WRAITH = 0x08, T_VESSEL = 0x09, T_DROPSHIP = 0x0B, T_BATTLECRUISER = 0x0C, T_SPIDER_MINE = 0x0D,
  T_NUKE = 0x0E, T_TANK_SIEGED = 0x1E, T_FIREBAT = 0x20, T_MEDIC = 0x22, T_LARVA = 0x23, T_EGG = 0x24,
  T_ZERGLING = 0x25, T_HYDRALISK = 0x26, T_ULTRALISK = 0x27, T_BROODLING = 0x28, T_DRONE = 0x29,
  T_OVERLORD = 0x2A, T_MUTALISK = 0x2B, T_GUARDIAN = 0x2C, T_QUEEN = 0x2D, T_DEFILER = 0x2E,
  T_SCOURGE = 0x2F, T_INFESTED = 0x32, T_COCOON = 0x3B, T_VALKYRIE = 0x3A, T_CORSAIR = 0x3C,
  T_DARK_TEMPLAR = 0x3D, T_DEVOURER = 0x3E, T_DARK_ARCHON = 0x3F, T_PROBE = 0x40, T_ZEALOT = 0x41,
  T_DRAGOON = 0x42, T_HIGH_TEMPLAR = 0x43, T_ARCHON = 0x44, T_SHUTTLE = 0x45, T_SCOUT = 0x46,
  T_ARBITER = 0x47, T_CARRIER = 0x48, T_INTERCEPTOR = 0x49, T_REAVER = 0x53, T_OBSERVER = 0x54,
  T_SCARAB = 0x55, T_LURKER_EGG = 0x61, T_LURKER = 0x67,
  T_COMMAND_CENTER = 0x6A, T_COMSAT = 0x6B, T_SILO = 0x6C, T_DEPOT_T = 0x6D, T_REFINERY = 0x6E,
  T_BARRACKS = 0x6F, T_ACADEMY = 0x70, T_FACTORY = 0x71, T_STARPORT = 0x72, T_CONTROL_TOWER = 0x73,
  T_SCIENCE_FACILITY = 0x74, T_COVERT_OPS = 0x75, T_PHYSICS_LAB = 0x76, T_MACHINE_SHOP = 0x78,
  T_ENGINEERING_BAY = 0x7A, T_ARMORY = 0x7B, T_TURRET = 0x7C, T_BUNKER = 0x7D,
  T_HATCHERY = 0x83, T_LAIR = 0x84, T_HIVE = 0x85, T_NYDUS = 0x86, T_HYDRA_DEN = 0x87,
  T_DEFILER_MOUND = 0x88, T_GREATER_SPIRE = 0x89, T_QUEENS_NEST = 0x8A, T_EVO_CHAMBER = 0x8B,
  T_ULTRA_CAVERN = 0x8C, T_SPIRE = 0x8D, T_SPAWNING_POOL = 0x8E, T_CREEP_COLONY = 0x8F,
  T_SPORE = 0x90, T_SUNKEN = 0x92, T_EXTRACTOR = 0x95,
  T_NEXUS = 0x9A, T_ROBO = 0x9B, T_PYLON = 0x9C, T_ASSIMILATOR = 0x9D, T_OBSERVATORY = 0x9F,
  T_GATEWAY = 0xA0, T_CANNON = 0xA2, T_CITADEL = 0xA3, T_CYBERNETICS = 0xA4, T_ARCHIVES = 0xA5,
  T_FORGE = 0xA6, T_STARGATE = 0xA7, T_FLEET_BEACON = 0xA9, T_TRIBUNAL = 0xAA, T_SUPPORT_BAY = 0xAB,
  T_SHIELD_BATTERY = 0xAC,
  T_MINERALS_1 = 0xB0, T_MINERALS_3 = 0xB2, T_GEYSER = 0xBC,
};

// A unit type as Hyperion AI weighs it, copied from the game's tables.
struct TypeInfo {
  bool bValid = false;
  BYTE bRace = RACE_OTHER;
  DWORD dwFlags = 0;
  int nMinerals = 0, nGas = 0, nTime = 0;
  int nSupplyUsed = 0, nSupplyMade = 0;  // in halves, as the game counts
  int nLife = 0, nShields = 0;           // whole points
  int nGroundDps = 0, nAirDps = 0;       // damage a 100 frames, against no armour
  int nGroundRange = 0, nAirRange = 0;   // pixels
  int nTileW = 0, nTileH = 0;            // a building's footprint in tiles
  int nValue = 0;                        // a fight's worth: life, shields and damage
  // the tree: the types that make it (any one), and the types it needs, each group one of
  WORD awBuilders[4] = {TYPE_NONE, TYPE_NONE, TYPE_NONE, TYPE_NONE};
  int nBuilders = 0;
  std::vector<std::vector<WORD>> needs;  // every group met, a group by any of its types
  WORD wAddonNeed = TYPE_NONE;           // the builder's add-on it needs
  WORD wTechNeed = 0xFFFF;               // a tech researched, 0xFFFF none
  bool bAvailable = false;               // in the game's rules for some player
};

// The map's bases: resource groups, a depot's place by each, found as the game starts.
struct Base {
  int nX = 0, nY = 0;           // where a depot stands, its middle in pixels
  int nTileX = 0, nTileY = 0;   // the depot's top left tile
  int nResX = 0, nResY = 0;     // the resources' middle
  int nMineralFields = 0;
  int nMinerals = 0;            // what the fields held at the start
  int nGeysers = 0;
  std::vector<std::pair<int, int>> geysers;  // their middles in pixels
  bool bStart = false;          // a start location's
  int nStartSlot = -1;          // the slot that starts there, -1 none or not known
  bool bPlaced = false;         // a depot's place was found
};

struct World {
  int nMapW = 0, nMapH = 0;  // tiles
  std::vector<TypeInfo> types;  // by unit type
  std::vector<Base> bases;
  std::vector<int> startX, startY;  // the map's start locations, pixels
  // by cell of 4 by 4 tiles, nCellsX a row: the connected stretch of ground it is on, the game's
  // own number for it, 0 for a cell with no ground to walk
  int nCellsX = 0;
  std::vector<WORD> cellArea;
  // research's and upgrades' costs, by id: a tech's, an upgrade's base and its step a level
  std::vector<int> techMinerals, techGas;
  std::vector<int> upMinerals, upMineralsStep, upGas, upGasStep;
  bool bExpansion = true;  // played with Brood War's units
  bool bReady = false;
};

// The world of the game being played: made by WorldMake, read by every think job.
const World &TheWorld();
const TypeInfo &Type(unsigned t);

// observed units' flags
enum : WORD {
  OF_COMPLETE = 0x0001,
  OF_IDLE = 0x0002,       // a person's unit with nothing to do
  OF_CARRYING = 0x0004,   // a worker bringing back
  OF_GATHERING = 0x0008,
  OF_CONSTRUCTING = 0x0010,  // a building being made, or a worker making one
  OF_BURROWED = 0x0020,
  OF_CLOAKED = 0x0040,
  OF_LOADED = 0x0080,     // in a transport or a bunker
  OF_AIR = 0x0100,
  OF_BUILDING = 0x0200,
  OF_BUSY = 0x0400,       // a building training, researching or upgrading
  OF_SIEGED = 0x0800,
  OF_UNDETECTED = 0x1000,  // seen but not detected: it cannot be attacked
  OF_HAS_ADDON = 0x2000,
  OF_GAS = 0x4000,         // a worker on gas
  OF_HIDDEN = 0x8000,      // out of sight in a transport, a bunker or a refinery: not to be selected
};

// The classic orders of a worker's gathering, from Harvest1 to Interrupted, and those of gas.
enum : unsigned {
  ORDER_HARVEST_FIRST = 0x4F, ORDER_HARVEST_LAST = 0x5B,
  ORDER_GAS_FIRST = 0x51, ORDER_GAS_LAST = 0x54,
};

struct ObsUnit {
  DWORD dwId = 0;
  WORD wType = TYPE_NONE;
  BYTE bOwner = 0;
  BYTE bOrder = 0;
  int nX = 0, nY = 0;
  int nLife = 0, nShields = 0, nEnergy = 0;  // whole points
  WORD wFlags = 0;
  WORD wMaking = TYPE_NONE;  // the first unit of a building's queue
  DWORD dwTarget = 0;        // its order's target, 0 none
  int nOrderX = 0, nOrderY = 0;  // its order's place
  int nResource = 0;         // a resource's amount left
  int nHangar = 0;           // a carrier's interceptors or a reaver's scarabs, made and making
};

enum Relation : BYTE { REL_NONE = 0, REL_SELF = 1, REL_ALLY = 2, REL_ENEMY = 3 };

struct ObsPlayer {
  BYTE bRelation = REL_NONE;
  BYTE bRace = RACE_OTHER;
  bool bPlaying = false;  // in the game and not defeated
  bool bSeat = false;     // a Hyperion AI seat
};

// One seat's post to its team at a frame, read by its allies' next thoughts.
struct BoardPost {
  int nFrame = -1;
  int nAttackX = -1, nAttackY = -1;  // where its army attacks, -1 none
  int nHelpX = -1, nHelpY = -1;      // where it is attacked and asks for help, -1 none
  int nStrength = 0;                 // its army's worth
};

// A placement asked of the game's thread at the next observation.
struct PlaceAsk {
  WORD wType = TYPE_NONE;
  DWORD dwBuilder = 0;
  int nTileX = 0, nTileY = 0;  // around this tile
  int nRadius = 0;             // tiles
  int nTag = 0;                // the asker's own number, given back
};
struct PlaceAnswer {
  PlaceAsk ask;
  std::vector<int> tiles;  // valid top-left tiles, x and y pairs, nearest the ask first
};

struct Obs {
  unsigned nFrame = 0;
  int nSlot = 0;
  int nRace = RACE_OTHER;
  int nMinerals = 0, nGas = 0;
  int nSupplyUsed = 0, nSupplyMax = 0;  // halves, of its race
  bool bWideIds = false, bWideSelect = false;
  std::vector<ObsUnit> own;      // in the game's order of the player's units
  std::vector<ObsUnit> seen;     // others' units it sees, neutral's resources apart
  std::vector<ObsUnit> resources;  // mineral fields and geysers it sees
  std::vector<BYTE> sight;         // by tile, a row the map's width: in its sight now
  std::vector<ObsPlayer> players;  // by slot
  std::vector<BoardPost> board;    // by slot, the last posts
  std::vector<PlaceAnswer> places;
  std::vector<BYTE> techs;     // by tech: researched
  std::vector<BYTE> upgrades;  // by upgrade: its level
  std::vector<std::vector<ObsUnit>> seenBy;  // the parts' scratch: what it sees of each player
};

}  // namespace hxai
