// port_ways.h -- where the chosen buildings' units go and where the chosen units patrol, drawn on the
// ground and on the minimap (port_ways.cpp). Presentation only: read from the units, never by the
// simulation, nor saved or sent.
#ifndef PORT_WAYS_H
#define PORT_WAYS_H

#include <vector>

// The two orders whose way is shown, also as a finger carries one (PortTouchCarries).
enum { PORT_WAY_NONE, PORT_WAY_RALLY, PORT_WAY_PATROL };

// The ways into a list of their own, under the HUD: a target nWidth x nHeight with the game's frame in
// the box fX, fY, fW, fH. False when there are none.
bool PortWaysDraw(int nWidth, int nHeight, float fX, float fY, float fW, float fH);

// And as marks for the minimap's pass, nScale map pixels to one of its own.
struct PortMarkMinimap;
void PortWaysOnMinimap(std::vector<PortMarkMinimap> *pOut, int nScale);

#endif
