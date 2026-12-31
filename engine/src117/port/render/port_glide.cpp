// port_glide.h: sprites drawn part-way between their last two places.

#include "port_glide.h"
#include "../../h/poollimits.h"  // g_pools

#include <atomic>
#include <stdio.h>
#include <stdlib.h>
#include <vector>

namespace {

unsigned int g_nGlideStep = 1;     // the steps counted
unsigned int g_nGlideSprites;      // the tables' sprites; 0 while off
unsigned int *g_pnGlideStep;       // by a sprite's index: the step it last moved in
int *g_pnGlideFrom;                // two a sprite: where it stood before that step's first move

// A move longer than this in one step is a jump (a recall, a unit out of a transport), drawn
// where it lands.
const int GLIDE_MOST = 64;

std::vector<unsigned int> g_steps;
std::vector<int> g_from;
int g_nLeft;  // of 256: the part of the step's time still to come at the draw

// HYPERION_GLIDE=2: hyperion_glide.log, a line every 240 draws with the sprites drawn off
// their places, how far and with how much of a step left
int g_nMode = -1;
std::atomic<unsigned int> g_nSaidSprites, g_nSaidPixels;
unsigned int g_nSaidDraws, g_nSaidLeft;

}  // namespace

bool PortGlideOn(void)
{
  static int s_nOn = -1;
  if (s_nOn < 0) {
    const char *psz = getenv("HYPERION_GLIDE");
    s_nOn = psz != NULL && atoi(psz) != 0 ? 1 : 0;
    g_nMode = psz != NULL ? atoi(psz) : 0;
  }
  return s_nOn != 0;
}

void PortGlideStepBegin(void)
{
  if (!PortGlideOn())
    return;
  // the tables at the sprite pool's size, which a game past classic's limits sets
  const unsigned int nSprites = static_cast<unsigned int>(g_pools.sprites) + 1;
  if (g_steps.size() != nSprites) {
    g_steps.assign(nSprites, 0);
    g_from.assign(2 * static_cast<size_t>(nSprites), 0);
    g_pnGlideStep = &g_steps[0];
    g_pnGlideFrom = &g_from[0];
    g_nGlideSprites = nSprites;
  }
  if (++g_nGlideStep == 0)
    g_nGlideStep = 1;
  g_nLeft = 0;
}

void PortGlideMoved(unsigned int nSprite, int nX, int nY)
{
  if (nSprite < g_nGlideSprites && g_pnGlideStep[nSprite] != g_nGlideStep) {
    g_pnGlideStep[nSprite] = g_nGlideStep;
    g_pnGlideFrom[2 * nSprite] = nX;
    g_pnGlideFrom[2 * nSprite + 1] = nY;
  }
}

void PortGlideNew(unsigned int nSprite)
{
  if (nSprite < g_nGlideSprites)
    g_pnGlideStep[nSprite] = 0;
}

void PortGlideLeft(int nDueInMs, int nStepMs)
{
  if (nStepMs <= 0 || nDueInMs <= 0) {
    g_nLeft = 0;
    return;
  }
  g_nLeft = nDueInMs >= nStepMs ? 256 : nDueInMs * 256 / nStepMs;
  if (g_nMode == 2) {
    g_nSaidLeft += g_nLeft;
    if (++g_nSaidDraws == 240) {
      if (FILE *f = fopen("hyperion_glide.log", "a")) {
        const unsigned int nSprites = g_nSaidSprites.exchange(0), nPixels = g_nSaidPixels.exchange(0);
        fprintf(f, "240 draws: %u sprites off their places a draw, %.2f pixels each, %u of 256 of a step left\n",
                nSprites / 240, nSprites != 0 ? static_cast<double>(nPixels) / nSprites : 0.0, g_nSaidLeft / 240);
        fclose(f);
      }
      g_nSaidDraws = 0;
      g_nSaidLeft = 0;
    }
  }
}

bool PortGlideOf(unsigned int nSprite, int nX, int nY, int *pnDx, int *pnDy)
{
  if (g_nLeft == 0 || nSprite >= g_nGlideSprites || g_pnGlideStep[nSprite] != g_nGlideStep)
    return false;
  const int nBackX = g_pnGlideFrom[2 * nSprite] - nX;
  const int nBackY = g_pnGlideFrom[2 * nSprite + 1] - nY;
  if (nBackX > GLIDE_MOST || nBackX < -GLIDE_MOST || nBackY > GLIDE_MOST || nBackY < -GLIDE_MOST)
    return false;
  // to the nearest pixel, the same for a move either way
  *pnDx = nBackX >= 0 ? (nBackX * g_nLeft + 128) >> 8 : -((-nBackX * g_nLeft + 128) >> 8);
  *pnDy = nBackY >= 0 ? (nBackY * g_nLeft + 128) >> 8 : -((-nBackY * g_nLeft + 128) >> 8);
  if (*pnDx == 0 && *pnDy == 0)
    return false;
  if (g_nMode == 2) {
    g_nSaidSprites.fetch_add(1, std::memory_order_relaxed);
    g_nSaidPixels.fetch_add(abs(*pnDx) + abs(*pnDy), std::memory_order_relaxed);
  }
  return true;
}
