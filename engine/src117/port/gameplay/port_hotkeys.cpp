// port_hotkeys.cpp -- the command card's keys and classic's accelerators as the player's controls
// have them (port_controls.cpp, docs/modules/gameplay.md). Presentation only: a key chooses a
// button or a command, and the command is what a replay records.
#include <windows.h>
#include <ctype.h>
#include <stdio.h>
#include <string.h>
#include "port_controls.h"
#include "port_hotkeys.h"
#include "port_keys.h"
#include "../platform/port_log.h"  // PortLogger

namespace {

unsigned KeyOf(const ACCEL &a)
{
  return a.key | ((a.fVirt & FCONTROL) ? PORT_KEY_CTRL : 0) | ((a.fVirt & FSHIFT) ? PORT_KEY_SHIFT : 0) |
         ((a.fVirt & FALT) ? PORT_KEY_ALT : 0);
}

// Whether an entry of classic's still holds: its key does nothing else and was not taken from it.
bool Kept(const ACCEL &a)
{
  const PortControls &c = PortControlsNow();
  if (!(a.fVirt & FVIRTKEY)) {
    // the speed's + and -, by their character
    for (unsigned vk : {0xBBu, 0xBDu, static_cast<unsigned>(VK_ADD), static_cast<unsigned>(VK_SUBTRACT)})
      if (PortControlsOf(c, vk) >= 0)
        return false;
    return true;
  }
  const unsigned nKey = KeyOf(a);
  const int nNow = PortControlsOf(c, nKey);
  return nNow == PortControlsOf(PortControlsReady(PORT_SCHEME_CLASSIC), nKey);
}

}  // namespace

void PortHotkeysLoad(void) { PortControlsLoad(); }

int PortAccelRemap(const void *pIn, int nIn, void *pOut, int nCap)
{
  const ACCEL *pFrom = static_cast<const ACCEL *>(pIn);
  ACCEL *pTo = static_cast<ACCEL *>(pOut);
  int n = 0;
  for (int i = 0; i < nIn && n < nCap; i++)
    if (Kept(pFrom[i]))
      pTo[n++] = pFrom[i];
  static const PortLogger s_log("hyperion_keys.log", PortLogger::SHARED);
  s_log("accelerators: %d of classic's %d kept", n, nIn);
  return n;
}

bool PortAccelProfiled(void)
{
  const PortControls ready = PortControlsReady(PORT_SCHEME_CLASSIC);
  for (int i = 0; i < PORT_ACTS; ++i)
    if (PortControlsNow().keys[i] != ready.keys[i])
      return true;
  return false;
}

char PortCardKey(unsigned wStrId, int nSlot, const char *pszText)
{
  return PortCardKeysNow().Key(wStrId, nSlot, pszText != NULL ? pszText[0] : 0);
}

const char *PortCardTooltip(unsigned wStrId, int nSlot, const char *pszText)
{
  // the text after the key and the cost's kind; when the key is the string's own, as it is
  const char *pszShown = pszText + 2;
  const char cKey = PortCardKey(wStrId, nSlot, pszText);
  if (cKey == pszText[0])
    return pszShown;
  // else the own key's highlight taken off, and the key the button has now after the first
  // line, in the highlight colour
  static char s_sz[512];
  size_t n = 0;
  bool bMarked = false;
  for (const char *p = pszShown; *p != '\0' && n + 8 < sizeof s_sz; ++p) {
    if (*p == '\n' && !bMarked) {
      n += snprintf(s_sz + n, sizeof s_sz - n, " (\x03%c\x01)", toupper(static_cast<unsigned char>(cKey)));
      bMarked = true;
    }
    if (*p == '\x03' && p[1] != '\0' && p[2] == '\x01') {
      s_sz[n++] = p[1];
      p += 2;
      continue;
    }
    s_sz[n++] = *p;
  }
  if (!bMarked && n + 8 < sizeof s_sz)
    n += snprintf(s_sz + n, sizeof s_sz - n, " (\x03%c\x01)", toupper(static_cast<unsigned char>(cKey)));
  s_sz[n] = '\0';
  return s_sz;
}
