// Priority.cpp -- the sprite draw-priority family (oracle 0x47ED50 .. 0x47EF20): a
// max-heap of (priority, sprite) pairs the renderer pops in draw order.
//
// 1.17 keeps this family in a TU of its own, apart from CSprite.cpp: priority_add re-reads
// sguiTop after calling GetSpritePriority, which a compiler only emits when the callee is
// an extern it cannot see through.

#include "oc_data.h"  // Hyperion: OC_VA
#include "CSprite.h"
#include "Priority.h"
#include "../h/maplimits.h"  // Hyperion
#include "../h/poollimits.h"  // Hyperion: the pools' sizes (stage C)
#include "../h/hxrules.h"     // Hyperion: HxLimits
#include <vector>
#include <stdio.h>
#include <stdlib.h>
#if !defined(_M_IX86)
#include "../h/prefetch.h"
#endif

extern "C" void *__cdecl memset(void *, int, size_t);

// The pair array is 1-based, like sgSprites: slot 0 is unused, so its extent is one more
// than the sprite pool's, where sgSprPriorityIterator's is the pool's. gdwLocalMask stays
// DWORD; priority_add's low-byte read is a cast at the use site.

// The pair record, as priority_add's two stores lay it out.
struct spr_priority_t {
  /*0x00*/ sprite_key_t dwPriority;  // Hyperion: DWORD in 1.17 (stage D)
  /*0x04*/ CSprite *pSprite;
};
OC_X86_LAYOUT(sizeof(spr_priority_t) == 0x8, "spr_priority_t stride  [eax*8+675278h] -- priority_add");

#ifdef OC_DLL_MODE
#define sgbVisHashTypeEnabled_g (reinterpret_cast<BYTE *>(OC_VA(0x5AEF30u)))
#define sgbPriorityVisHash_g    (reinterpret_cast<BYTE *>(OC_VA(0x5AF138u)))
#define gdwLocalMask            (*reinterpret_cast<DWORD *>(OC_VA(0x672668u)))
#define sgSprPriorities_g       (reinterpret_cast<spr_priority_t *>(OC_VA(0x675278u)))
#define sgSprPriorityIterator   (reinterpret_cast<CSprite **>(OC_VA(0x67A0A0u)))
#define sguiTop                 (*reinterpret_cast<DWORD *>(OC_VA(0x67C7B0u)))
#define sguiIndex               (*reinterpret_cast<DWORD *>(OC_VA(0x67C7B4u)))
#else
extern BYTE           sgbVisHashTypeEnabled_g[517];
// Hyperion: CSprite.cpp's, a row for each of the largest map's
extern BYTE           g_spritePriorityVisHash[];
extern DWORD          gdwLocalMask;
extern spr_priority_t sgSprPriorities_g[POOL_SPRITES_STORE + 1] OC_UNALIGNED;
extern CSprite       *sgSprPriorityIterator[POOL_SPRITES_STORE] OC_UNALIGNED;
extern DWORD          sguiTop;
extern DWORD          sguiIndex;
#endif

// Sift the pair just pushed at sguiTop up the max-heap by priority. The parent is copied as
// a whole record, which is what lets MSVC reuse the compare's load.
void priority_sort() {
  DWORD i = sguiTop;
  DWORD nParent = i >> 1;
  sprite_key_t dwPriority = sgSprPriorities_g[i].dwPriority;  // Hyperion: DWORD in 1.17
  CSprite *pSprite = sgSprPriorities_g[i].pSprite;

  while (i > 1 && sgSprPriorities_g[nParent].dwPriority < dwPriority) {
    sgSprPriorities_g[i] = sgSprPriorities_g[nParent];
    i = nParent;
    nParent >>= 1;
  }
  sgSprPriorities_g[i].pSprite = pSprite;
  sgSprPriorities_g[i].dwPriority = dwPriority;
}

// Hyperion: a game past classic's limits has a key no two sprites share, the sprite's whole
// index in it (CSprite::GetSpritePriority), so any way of putting its list in order gives the
// heap's order. Its pairs are kept as they come and put in order once by the keys' digits
// (PriorityFlatOrder): the heap's sifts, each new row's sprite rising to the top and each pop
// sinking through seventeen levels, were a sixth of the pass of a view with 90,000 sprites.
static bool g_bPriorityFlat;

void priority_init() {
  sguiTop = 0;
  memset(g_spritePriorityVisHash, 0, MAP_SIDE_MAX);  // Hyperion: 0x100 in 1.17
#if !defined(_M_IX86)
  g_bPriorityFlat = HxLimits();
#endif
}

#if !defined(_M_IX86)
// The n pairs into sgSprPriorityIterator, the highest key first, as the heap's pops leave them.
static void PriorityFlatOrder(DWORD n) {
  enum { BITS = 11, DIGITS = 6, SIZE = 1 << BITS };
  static std::vector<spr_priority_t> s_other;
  static DWORD s_anCount[DIGITS][SIZE];
  spr_priority_t *pFrom = &sgSprPriorities_g[1];
  if (s_other.size() < n)
    s_other.resize(n);
  spr_priority_t *pTo = &s_other[0];
  memset(s_anCount, 0, sizeof s_anCount);
  for (DWORD i = 0; i < n; ++i) {
    const sprite_key_t q = pFrom[i].dwPriority;
    for (int d = 0; d < DIGITS; ++d)
      ++s_anCount[d][(q >> (d * BITS)) & (SIZE - 1)];
  }
  for (int d = 0; d < DIGITS; ++d) {
    DWORD *pnCount = s_anCount[d];
    // a digit every key has the same needs no pass
    if (pnCount[(pFrom[0].dwPriority >> (d * BITS)) & (SIZE - 1)] == n)
      continue;
    DWORD nAt = 0;
    for (int k = 0; k < SIZE; ++k) {
      const DWORD c = pnCount[k];
      pnCount[k] = nAt;
      nAt += c;
    }
    for (DWORD i = 0; i < n; ++i)
      pTo[pnCount[(pFrom[i].dwPriority >> (d * BITS)) & (SIZE - 1)]++] = pFrom[i];
    spr_priority_t *pSwap = pFrom;
    pFrom = pTo;
    pTo = pSwap;
  }
  for (DWORD i = 0; i < n; ++i)
    sgSprPriorityIterator[i] = pFrom[n - 1 - i].pSprite;
  // HYPERION_LIST_CHECK=1: each key over the one before it, so no two alike and the order the
  // only one there is
  static const bool s_bCheck = getenv("HYPERION_LIST_CHECK") != NULL;
  if (s_bCheck) {
    static unsigned s_nLists, s_nBad;
    unsigned nBad = 0;
    for (DWORD i = 1; i < n; ++i)
      nBad += pFrom[i - 1].dwPriority >= pFrom[i].dwPriority;
    s_nBad += nBad;
    if (nBad != 0 || s_nLists++ % 600 == 0)
      if (FILE *f = fopen("hyperion_list_check.log", "a")) {
        fprintf(f, "flat order %u: %u sprites, %u keys not over the one before, %u so far\n", s_nLists, n, nBad, s_nBad);
        fclose(f);
      }
  }
}
#endif

// Pop the whole heap into sgSprPriorityIterator, highest priority first, and return the
// lowest; priority_iter_next walks back up from there. The advance is written in both arms,
// which MSVC merges after allocation.
CSprite *priority_iter_begin() {
  DWORD n = sguiTop;
  if (n == 0)
    return 0;
  sguiIndex = n - 1;
#if !defined(_M_IX86)
  if (g_bPriorityFlat) {  // Hyperion
    PriorityFlatOrder(n);
    sguiTop = 0;
    return sgSprPriorityIterator[sguiIndex];
  }
#endif

  CSprite **ppOut = sgSprPriorityIterator;
  spr_priority_t *pLast = &sgSprPriorities_g[n];
  do {
    sprite_key_t dwPriority = pLast->dwPriority;  // Hyperion: DWORD in 1.17
    --n;
    *ppOut = sgSprPriorities_g[1].pSprite;
    sgSprPriorities_g[1].dwPriority = dwPriority;
    CSprite *pSprite = pLast->pSprite;
    --pLast;
    sgSprPriorities_g[1].pSprite = pSprite;

    DWORD i = 1;
    DWORD nHalf = n >> 1;
    while (i <= nHalf) {
      DWORD nChild = i * 2;
      if (nChild < n && sgSprPriorities_g[nChild].dwPriority < sgSprPriorities_g[nChild + 1].dwPriority)
        ++nChild;
      if (dwPriority >= sgSprPriorities_g[nChild].dwPriority)
        break;
      sgSprPriorities_g[i] = sgSprPriorities_g[nChild];
      i = nChild;
    }
    if (n)
      ++ppOut;
    else
      ++ppOut;
    sgSprPriorities_g[i].dwPriority = dwPriority;
    sgSprPriorities_g[i].pSprite = pSprite;
  } while (n > 0);

  sguiTop = n;
  return sgSprPriorityIterator[sguiIndex];
}

// Push one sprite onto the 1-based
//           priority pair array, keep it sorted, and toggle the sprite's row bit in the
//           vis-hash map when its type participates. sguiTop is reloaded after the
//           GetSpritePriority call, an extern this TU cannot see through.
void priority_add(CSprite *pSprite) {
  sguiTop++;
  sgSprPriorities_g[sguiTop].pSprite = pSprite;
  sgSprPriorities_g[sguiTop].dwPriority = pSprite->GetSpritePriority();
  if (sguiTop > 1 && !g_bPriorityFlat)  // Hyperion: a flat list is put in order at its end
    priority_sort();
  if (sgbVisHashTypeEnabled_g[pSprite->wSpriteID])
    g_spritePriorityVisHash[pSprite->GetYTile()] ^= (BYTE)gdwLocalMask;
}

bool priority_flat() {
  return g_bPriorityFlat;
}

int priority_hash_row(CSprite *pSprite) {
  return sgbVisHashTypeEnabled_g[pSprite->wSpriteID] ? pSprite->GetYTile() : -1;
}

void priority_take(CSprite *pSprite, sprite_key_t qKey, int nHashRow) {
  if (pSprite != 0) {
    sguiTop++;
    sgSprPriorities_g[sguiTop].pSprite = pSprite;
    sgSprPriorities_g[sguiTop].dwPriority = qKey;
  }
  if (nHashRow >= 0)
    g_spritePriorityVisHash[nHashRow] ^= (BYTE)gdwLocalMask;
}

void priority_skip(CSprite *pSprite) {
  if (sgbVisHashTypeEnabled_g[pSprite->wSpriteID])
    g_spritePriorityVisHash[pSprite->GetYTile()] ^= (BYTE)gdwLocalMask;
}

void priority_show(CSprite *pSprite) {
  sguiTop++;
  sgSprPriorities_g[sguiTop].pSprite = pSprite;
  sgSprPriorities_g[sguiTop].dwPriority = pSprite->GetSpritePriority();
  if (sguiTop > 1 && !g_bPriorityFlat)
    priority_sort();
}

// Hyperion: the sprites priority_iter_next has still to give, the next one last in the array,
// and the walk ended (CSprite::DrawAll's parts).
CSprite **priority_iter_rest(DWORD *pnCount) {
  *pnCount = sguiIndex;
  sguiIndex = 0;
  return sgSprPriorityIterator;
}

// And the walk taken up again where priority_iter_rest ended it: the sprite it was at.
CSprite *priority_iter_resume(DWORD nRest) {
  sguiIndex = nRest;
  return sgSprPriorityIterator[nRest];
}

// Pop the iterator stack.
CSprite *priority_iter_next() {
  DWORD n = sguiIndex;
  if (n == 0)
    return 0;
  n--;
  sguiIndex = n;
#if !defined(_M_IX86)
  // Hyperion: the sprite some turns ahead and the first image of one nearer are asked for now;
  // a huge list's sprites are far apart in memory and each one's first read waited for it
  if (n >= 8) {
    HX_PREFETCH(sgSprPriorityIterator[n - 8]);
    HX_PREFETCH(sgSprPriorityIterator[n - 4]->pImageHead);
  }
#endif
  return sgSprPriorityIterator[n];
}
