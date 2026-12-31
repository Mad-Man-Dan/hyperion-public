// port_hotkeys.h -- the command card's keys and classic's accelerators as the player's controls
// have them (port_hotkeys.cpp).
#ifndef PORT_HOTKEYS_H
#define PORT_HOTKEYS_H

// The profile's controls read, as a game starts.
void PortHotkeysLoad(void);
// The key of the button whose stat_txt string is wStrId (pszText) in place nSlot (1 to 9) of the
// card, lower case; and the text its tooltip shows, the key it has now marked.
char PortCardKey(unsigned wStrId, int nSlot, const char *pszText);
const char *PortCardTooltip(unsigned wStrId, int nSlot, const char *pszText);
// An accelerator table's entries (ACCEL's, 6 bytes each) without those whose key the player gave
// to something else or took away; the count written. PortAccelProfiled: there may be any.
int PortAccelRemap(const void *pIn, int nIn, void *pOut, int nCap);
bool PortAccelProfiled(void);

#endif
