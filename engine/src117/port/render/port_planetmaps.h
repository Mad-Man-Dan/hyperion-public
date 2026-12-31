// port_planetmaps.h -- a realistic planet's maps (Data\planets\<world>\): WebP faces decoded off
// the main thread into the block-compressed cube maps the GPU takes. Presentation only.
#ifndef PORT_PLANETMAPS_H
#define PORT_PLANETMAPS_H

#include <atomic>
#include <memory>
#include <string>
#include <vector>

// The cube maps of a set, as planet.hlsl reads them.
enum PlanetMap {
  PLANET_ALBEDO,  // BC7, sRGB
  PLANET_NORMAL,  // BC7
  PLANET_SURF,    // BC5: height, roughness
  PLANET_WET,     // BC4: heat, or still water
  PLANET_CLOUD,   // BC5: depth, the high veil
  PLANET_LIGHTS,  // BC4: the cities at night
  PLANET_MAPS
};

struct PlanetMapData {
  int nSize = 0;    // a face's side; 0 when the set has no such map
  int nLevels = 0;  // down to 4 pixels a side
  std::vector<unsigned char> faces[6];  // each face's levels, one after another
};

// One world's maps being loaded. The threads hold it too, so letting it go early is safe.
struct PlanetLoad {
  enum State { LOADING, READY, FAILED };
  std::atomic<int> state{LOADING};
  std::atomic<bool> bDrop{false};  // nobody wants it any more
  PlanetMapData maps[PLANET_MAPS];
  std::string error;               // read once FAILED
  double dSeconds = 0.0;           // how long it took, once READY
};

// The bytes of a level of side nSide.
unsigned PlanetLevelBytes(PlanetMap map, int nSide);

// Starts loading a set: a world's folder, with its city lights when bLights, or "moon", which has
// the first two maps alone. bSmall leaves the largest level out: a quarter of the memory.
std::shared_ptr<PlanetLoad> PlanetLoadStart(const char *pszFolder, bool bLights, bool bSmall);

#endif
