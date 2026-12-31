// port_lowdraw.h -- a lower screen's picture between what is on it (port_low.cpp) and the presenter
// (render/port_gpu_low.cpp).
#ifndef PORT_LOWDRAW_H
#define PORT_LOWDRAW_H

class HudPlayer;
struct HudEnv;
struct PortHudState;
struct UiPrim;

// A picture to draw now, or false when nothing on it
// changed; and the picture drawn, four bytes a pixel.
struct PortLowPicture {
  int nWidth, nHeight;          // the screen's
  float x, y, w, h;             // where the plates' design goes, a screen 1080 of its units high
  HudPlayer *pPlayer;           // NULL for the menus, which have no plates
  const HudEnv *pEnv;
  const PortHudState *pState;
  unsigned int nKey;            // changes when the design is read again
  const UiPrim *pPrims;
  int nPrims;
};
bool PortLowDraw(PortLowPicture *p);
void PortLowDrawn(const void *pRgba, int nWidth, int nHeight);

#endif
