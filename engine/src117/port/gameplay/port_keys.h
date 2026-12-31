// port_keys.h -- a key with its modifiers, and Hyperion's own keys by what they do (port_keys.cpp).
#ifndef PORT_KEYS_H
#define PORT_KEYS_H

#include "../../h/platform.h"  // LONG, ULONG and the pointer-sized types

// A key is its virtual key in the low byte with PORT_KEY_CTRL, _SHIFT and _ALT or'ed in.
enum { PORT_KEY_CTRL = 0x100, PORT_KEY_SHIFT = 0x200, PORT_KEY_ALT = 0x400 };

enum {
  PORT_HOTKEY_ART,
  PORT_HOTKEY_VIEW,
  PORT_HOTKEY_ZOOM_OUT,
  PORT_HOTKEY_ZOOM_IN,
  PORT_HOTKEY_ZOOM_RESET,
  PORT_HOTKEY_ZOOM_FIT,
  PORT_HOTKEY_FOLLOW,
  PORT_HOTKEY_TV,
  PORT_HOTKEY_DEBUG_VIEW,  // Debug Tools' overlay (port_debugview.cpp)
  PORT_HOTKEY_SUBGROUP,
  PORT_HOTKEY_TERRAIN,
  PORT_HOTKEY_IDLE,
  PORT_HOTKEY_ARMY,
  PORT_HOTKEYS
};
// The first key the player's controls give one, or 0.
unsigned PortHotkey(int nWhich);
void PortHotkeyName(unsigned nKey, char *psz, size_t n);
// A key with the modifiers held now.
unsigned PortHotkeyHeld(unsigned vk);

#endif
