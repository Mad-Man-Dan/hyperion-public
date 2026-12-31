// port_wiresheet.h -- units' wireframes drawn by type, as the control groups and a lower screen
// show them: the console's own, in one colour.
#ifndef PORT_WIRESHEET_H
#define PORT_WIRESHEET_H

#include "../front/port_ui.h"

// Draws a type's wireframe in a square of the UI kit's list; a type with none draws nothing.
void PortWireDraw(int nType, float x, float y, float fSide, UiColor c);

#endif
