// port_keys.cpp -- Hyperion's own keys by what they do, for what names or reads them: a view of the
// player's controls (port_controls.cpp).
#include <windows.h>
#include <SDL3/SDL.h>
#include "port_controls.h"
#include "port_keys.h"
#include "../platform/port_winmsg.h"

unsigned PortHotkey(int nWhich)
{
  static const int kActs[PORT_HOTKEYS] = {PORT_ACT_ART, PORT_ACT_VIEW, PORT_ACT_FURTHER, PORT_ACT_CLOSER,
                                          PORT_ACT_ZOOM_RESET, PORT_ACT_ZOOM_FIT, PORT_ACT_FOLLOW, PORT_ACT_TV,
                                          PORT_ACT_DEBUG, PORT_ACT_KIND, PORT_ACT_TERRAIN, PORT_ACT_IDLE,
                                          PORT_ACT_ARMY};
  if (nWhich < 0 || nWhich >= PORT_HOTKEYS)
    return 0;
  const std::vector<unsigned> &keys = PortControlsNow().keys[kActs[nWhich]];
  return keys.empty() ? 0 : keys[0];
}

void PortHotkeyName(unsigned nKey, char *psz, size_t n) { SDL_strlcpy(psz, PortKeyName(nKey).c_str(), n); }

unsigned PortHotkeyHeld(unsigned vk)
{
  return (vk & 0xFF) | (WinMsgKeyState(VK_CONTROL) < 0 ? PORT_KEY_CTRL : 0) |
         (WinMsgKeyState(VK_SHIFT) < 0 ? PORT_KEY_SHIFT : 0) | (WinMsgKeyState(VK_MENU) < 0 ? PORT_KEY_ALT : 0);
}
