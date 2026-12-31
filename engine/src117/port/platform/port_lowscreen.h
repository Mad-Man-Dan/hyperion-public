// port_lowscreen.h -- the second screen of a device that has one built in (an AYN Thor's lower one):
// a picture put on it and the finger on it (port_lowscreen.cpp). What it shows is port_low.cpp's.
#ifndef PORT_LOWSCREEN_H
#define PORT_LOWSCREEN_H

// Whether there is one, and its size in pixels. HYPERION_LOW_SCREEN=<w>x<h> makes one up on a
// machine without, for tests: its pictures go to the live channel and nowhere else.
bool PortLowScreenHas(int *pnWidth, int *pnHeight);
// Hyperion's window put on it, or taken away; and whether it can be drawn on now. Android takes it
// away while the app is behind another: the number changes each time it comes, empty.
void PortLowScreenOpen(bool bOpen);
unsigned int PortLowScreenOpened(void);  // 0 while it is not there
// A picture over the whole of it, four bytes a pixel (RGBA), rows nWidth apart.
bool PortLowScreenPost(const void *pRgba, int nWidth, int nHeight);

// The finger on it, the oldest event not taken yet, in its pixels.
enum { PORT_LOW_DOWN, PORT_LOW_MOVE, PORT_LOW_UP, PORT_LOW_CANCEL };
struct PortLowTouch {
  int nKind;
  float x, y;
};
bool PortLowScreenTouch(PortLowTouch *pTouch);
void PortLowScreenTouchPut(int nKind, float x, float y);

#endif
