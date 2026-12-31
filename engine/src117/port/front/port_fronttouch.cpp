// port_fronttouch.cpp -- a finger in the menus: a drag up or down on a page or a list scrolls it, and
// goes on a moment when it is flicked. A finger's press on something that scrolls is held back until
// it is known for a tap, a drag along (a slider's) or a scroll, so nothing under a scroll is pressed.
#include <windows.h>
#include <math.h>
#include <SDL3/SDL.h>
#include "port_frontkit.h"
#include "../gameplay/port_touch.h"

namespace FrontKit {

namespace {

enum { NOTHING, HELD, SCROLLS, FLIES };
int g_nDoes;
bool g_bStopped;     // the press stopped a page that was flying, and presses nothing
bool g_bRelease;     // a tap's release, a frame after its press
float g_fY0, g_fY;   // where the finger came down, and where it is
float g_fMoved;      // up, since the last frame
float g_fStep;       // the frame's
float g_fSpeed;      // pixels a second
float g_fPart;       // rows short of one
uint32_t g_nList;
Uint64 g_nAt;

void Press(void)
{
  g_bDown = g_bPressed = true;
  g_nDoes = NOTHING;
}

// Nothing is left lit where a scroll ended.
void Ended(void)
{
  g_nDoes = NOTHING;
  g_fMoved = g_fStep = 0;
  g_mouseX = g_mouseY = -1;
}

}  // namespace

bool TouchMessage(unsigned uMsg, float x, float y)
{
  if (uMsg == WM_LBUTTONDOWN) {
    const bool bFlew = g_nDoes == FLIES;
    g_nDoes = NOTHING;
    g_nList = PortTouchMouse() ? PadListAt(x, y) : 0;
    if (g_nList == 0)
      return false;
    g_nDoes = HELD;
    g_bStopped = bFlew;
    g_mouseX = x;
    g_mouseY = g_fY0 = g_fY = y;
    return true;
  }
  if (g_nDoes != HELD && g_nDoes != SCROLLS)
    return false;
  if (uMsg == WM_MOUSEMOVE) {
    const float dx = fabsf(x - g_mouseX), dy = fabsf(y - g_fY0), fSlop = PortTouchSlop();
    if (g_nDoes == HELD && dy > fSlop && dy >= dx) {
      g_nDoes = SCROLLS;
      g_nPressedOn = 0;
      g_fMoved = g_fStep = g_fSpeed = g_fPart = 0;
      g_fY = y;
      g_nAt = SDL_GetTicksNS();
    } else if (g_nDoes == HELD && dx > fSlop) {
      Press();  // where it came down; the next move has it where it is
    } else if (g_nDoes == SCROLLS) {
      g_fMoved += g_fY - y;
      g_fY = y;
    }
    return true;
  }
  if (uMsg == WM_LBUTTONUP) {
    if (g_nDoes == HELD && !g_bStopped) {
      Press();
      g_bRelease = true;
    } else if (g_nDoes == SCROLLS && fabsf(g_fSpeed) > 8 * PortTouchSlop()) {
      g_nDoes = FLIES;
    } else {
      Ended();
    }
    return true;
  }
  return false;
}

void TouchFrameBegin(void)
{
  if (g_nDoes != SCROLLS && g_nDoes != FLIES)
    return;
  const Uint64 nNow = SDL_GetTicksNS();
  const float dt = SDL_clamp(static_cast<float>(nNow - g_nAt) / 1e9f, 0.001f, 0.1f);
  g_nAt = nNow;
  if (g_nDoes == SCROLLS) {
    g_fSpeed += (g_fMoved / dt - g_fSpeed) * (1 - expf(-dt / 0.04f));
  } else {
    g_fSpeed *= expf(-dt / 0.35f);
    g_fMoved = g_fSpeed * dt;
    if (fabsf(g_fSpeed) < 2 * PortTouchSlop()) {
      Ended();
      return;
    }
  }
  g_fStep = g_fMoved;
  g_fMoved = 0;
  g_nWheel = TOUCH_WHEEL;
}

void TouchFrameEnd(void)
{
  if (g_bRelease) {
    g_bRelease = g_bDown = false;
    g_bReleased = true;
  }
}

void TouchReset(void)
{
  g_nDoes = NOTHING;
  g_bRelease = false;
}

bool TouchScrolls(void) { return g_nDoes == SCROLLS || g_nDoes == FLIES; }
bool TouchBusy(void) { return TouchScrolls() || g_bReleased; }
uint32_t TouchList(void) { return g_nList; }
float TouchPixels(void) { return g_fStep; }

int TouchRows(uint32_t nList)
{
  g_fPart += g_fStep / PadRowPitch(nList);
  const int n = static_cast<int>(g_fPart);
  g_fPart -= n;
  return n;
}

}  // namespace FrontKit
