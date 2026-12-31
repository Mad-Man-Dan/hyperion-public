// Priority.h -- declarations for src117/lang/Priority.cpp, the sprite
// draw-priority family (0x47ED50 to 0x47EF20). Free functions are __fastcall
// through /Gr and are declared without the keyword.
#ifndef OC_PRIORITY_H
#define OC_PRIORITY_H

#include "platform.h"

class CSprite;

// 0x47ED50 (95 B). Nullary void: priority_add reaches it with nothing set up
// and ignores EAX.
void priority_sort();

// 0x47EDB0 (31 B). Nullary void: zeroes sguiTop and the 256-byte
// sgbPriorityVisHash_g row map.
void priority_init();

// 0x47EEC0 (84 B). One argument in ECX, a CSprite*: both call sites in
// CSprite::PriorityAddRange load it straight out of the y-axis row walk. Void:
// the caller ignores EAX.
void priority_add(CSprite *pSprite);
// Hyperion: what priority_add does for the sight hash, for a sprite that is seen and not
// listed (CSprite::PriorityAddRange).
void priority_skip(CSprite *pSprite);
// Hyperion: a sprite listed for the viewer alone, which no player's sight has: the sight hash
// is left as it is.
void priority_show(CSprite *pSprite);
// Hyperion: a flat list (Priority.cpp) made by several threads. priority_flat says the list
// is one, after priority_init; priority_hash_row is the row whose bit of the sight hash
// priority_add turns for the sprite, or -1; priority_take, on the list's own thread, lists a
// sprite by a key made elsewhere (NULL lists none) and turns the row's bit (-1 none).
bool priority_flat();
int priority_hash_row(CSprite *pSprite);
void priority_take(CSprite *pSprite, sprite_key_t qKey, int nHashRow);

// 0x47EDD0 (225 B). Nullary; CSprite::DrawAll uses the returned CSprite* as its
// loop cursor.
CSprite *priority_iter_begin();

// 0x47EF20 (24 B). Nullary; pops the next CSprite* off the iterator stack
// (sguiIndex/sgSprPriorityIterator), NULL when exhausted. CSprite::DrawAll
// dereferences the EAX right after.
CSprite *priority_iter_next();

// Hyperion: the sprites priority_iter_next has still to give, the next one last in the array,
// with the walk ended.
CSprite **priority_iter_rest(DWORD *pnCount);
CSprite *priority_iter_resume(DWORD nRest);

#endif // OC_PRIORITY_H
