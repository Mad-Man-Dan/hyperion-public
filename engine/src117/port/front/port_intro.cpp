// port_intro.cpp -- the start of a skirmish (docs/modules/front-end.md): the game
// held before its first frame while the map comes out of the front end's black and a countdown
// plays over it in the menus' own look (the design's countdown-takes.mjs, its frame), with the
// original's countdown beep as each digit comes up. The game goes at the countdown's frame 95:
// nobody acts during it (the user's decision of 2026-10-14). The skirmish screen's games have
// it and a LAN room's match on every seat; missions, replays, loads and games the command line
// or the original's screens start do not.
//
// Presentation only. No frame runs while it holds (RunGameLoop asks PortIntroHolds before it
// steps), the player's clicks and keys wait (its layer's Hold, port_overlay.h), and the
// seconds it held are given back to the game's clock as 1.17's unpause gives them, so the
// score screen's time is the game's. A replay and the simulation see a start at frame 0.
#include <windows.h>
#include <math.h>
#include <vector>
#include <SDL3/SDL.h>
#include "port_front.h"  // PortFrontSkirmishGame
#include "../lan/port_lanlobby.h"  // PortLanLobbyActive
#include "port_intro.h"
#include "../render/port_present.h"  // PortPresentRedraw
#include "port_frontscreens.h"  // FrontLog
#include "port_ui.h"
#include "port_frontkit.h"  // the menus' colours
#include "../render/port_overlay.h"  // PORT_OVERLAY_LAYER
#include "../render/port_motion.h"
#include "../hud/port_hudstate.h"  // PortHudArrive
#include "../gameplay/port_watchgame.h"  // PortWatchMaking
#include "glues.h"     // sub_49E740
#include "pause.h"     // sub_47A620
#include "saveload.h"  // IsALoadedGame
#include "../../gen/globals117.h"

namespace {

enum { INTRO_OFF, INTRO_ARMED, INTRO_PLAYING };
int g_nState;
bool g_bHolding;    // no frame runs
Uint64 g_nStartNs;  // when RunGameLoop first asked
double g_fStartAt;  // the motion's clock when it started playing (Since)
bool g_bArt;        // the pictures are in their slots
int g_nBeeped;      // the digits beeped for so far

// the map out of black and the console's rise are the motion's (PortMotionArrive)
const double kCountdownAt = 1.7;  // the countdown after the console's rise (front.js game)
const double kConsoleAt = 1.0;    // the console's rise, the HUD design's intro (PortMotionArrive)
const double kFps = 30.0;
const double kGoFrame = 95.0;     // the game goes
const int kSfxCountdown = 0xAA;   // sfxdata's glue\countdown.wav, which 1.17's chat room beeps each second

const int kDigitAt[3] = {11, 41, 71};  // the frames the 3, the 2 and the 1 come up
const double kGone = 104.0;            // the last of it has faded

// Sizes on a screen 1080 units high, the piece's middle at kMidY.
const float kMidY = 432.0f, kDigitTall = 112.0f;
const float kLineTall = 2.5f, kTabW = 92.0f, kTabH = 6.0f;
const int kArrows = 8;  // a side
const float kArrowW = 28.0f, kArrowH = 34.0f, kArrowStep = 34.0f, kArrowFrom = 118.0f;
const float kArrowThick = 17.0f, kArrowSlant = 11.0f;

// The seconds into the start, on the motion's clock (port_motion.cpp), which RunGameLoop's
// passes move on.
double Since(void)
{
  return PortMotionClock() - g_fStartAt;
}

float Clamp01(float v) { return fminf(1.0f, fmaxf(0.0f, v)); }
float Seg(float f, float a, float b) { return Clamp01((f - a) / (b - a)); }
float Out(float t) { return 1.0f - (1.0f - t) * (1.0f - t) * (1.0f - t); }

// ---------------------------------------------------------------------------
// The pictures, made once and again when the menus' colours change: the digits in their colours,
// the rest white and tinted as it is drawn, each at so many pixels a unit of the design.

enum { SLOT_DIGIT3 = 16, SLOT_DIGIT2, SLOT_DIGIT1, SLOT_GLOWS, SLOT_PARTS };

// A part of a slot in pixels, and the units it covers.
struct Cell {
  int nSlot, x, y, w, h;
  float fW, fH;
};
// a digit's glow, close (the first row) and wide, the digits across
const int kGlowSide = 128;
const float kGlowUnits = 256.0f;
const float kGlowClose = 16.0f, kGlowWide = 50.0f;
const Cell kTabGlow = {SLOT_GLOWS, 0, 256, 160, 64, 160.0f, 64.0f};
const Cell kRound = {SLOT_GLOWS, 256, 256, 128, 128, 1.0f, 1.0f};
// the arrows, the right side's and the left's, and their glows
const Cell kArrow[2] = {{SLOT_PARTS, 0, 0, 128, 144, 32.0f, 36.0f}, {SLOT_PARTS, 128, 0, 128, 144, 32.0f, 36.0f}};
const Cell kArrowGlow[2] = {{SLOT_PARTS, 0, 144, 128, 144, 64.0f, 72.0f},
                            {SLOT_PARTS, 128, 144, 128, 144, 64.0f, 72.0f}};
// a line's glow and the panel, both as wide as the piece
const Cell kLineGlow = {SLOT_PARTS, 0, 288, 384, 64, 0.0f, 64.0f};
const Cell kPanel = {SLOT_PARTS, 0, 356, 384, 24, 0.0f, 0.0f};

typedef std::vector<float> Mask;  // coverage, 0 to 1

// The mask blurred as a canvas's shadow is: a gaussian of half the shadow's blur.
Mask Blurred(const Mask &in, int w, int h, float fBlur)
{
  const float sigma = fBlur / 2.0f;
  const int r = static_cast<int>(ceilf(sigma * 3.0f));
  std::vector<float> k(r + 1);
  float fSum = 0.0f;
  for (int i = 0; i <= r; ++i) {
    k[i] = expf(-0.5f * i * i / (sigma * sigma));
    fSum += i == 0 ? k[i] : 2.0f * k[i];
  }
  Mask mid(in.size(), 0.0f), out(in.size(), 0.0f);
  for (int j = 0; j < h; ++j)
    for (int i = 0; i < w; ++i) {
      const float v = in[static_cast<size_t>(j) * w + i] / fSum;
      if (v > 0.0f)
        for (int d = SDL_max(-r, -i); d <= SDL_min(r, w - 1 - i); ++d)
          mid[static_cast<size_t>(j) * w + i + d] += v * k[SDL_abs(d)];
    }
  for (int j = 0; j < h; ++j)
    for (int d = SDL_max(-r, -j); d <= SDL_min(r, h - 1 - j); ++d) {
      const float g = k[SDL_abs(d)] / fSum;
      for (int i = 0; i < w; ++i)
        out[static_cast<size_t>(j + d) * w + i] += mid[static_cast<size_t>(j) * w + i] * g;
    }
  return out;
}

struct Sheet {
  std::vector<unsigned char> px = std::vector<unsigned char>(static_cast<size_t>(UI_PICTURE_SIDE) * UI_PICTURE_SIDE * 4, 255);
  Sheet() {
    for (size_t i = 3; i < px.size(); i += 4)
      px[i] = 0;
  }
  void Put(int x, int y, int w, int h, const Mask &m) {
    for (int j = 0; j < h; ++j)
      for (int i = 0; i < w; ++i)
        px[(static_cast<size_t>(y + j) * UI_PICTURE_SIDE + x + i) * 4 + 3] =
            static_cast<unsigned char>(Clamp01(m[static_cast<size_t>(j) * w + i]) * 255.0f + 0.5f);
  }
  void Put(const Cell &c, const Mask &m) { Put(c.x, c.y, c.w, c.h, m); }
};

// A digit's ink so many pixels high, however wide the face draws it.
bool Ink(char cDigit, float fTall, std::vector<unsigned char> *pCover, int *pnW, int *pnH)
{
  const unsigned int c = static_cast<unsigned char>(cDigit);
  float fSize = fTall;
  for (int i = 0; i < 2; ++i) {
    if (!UiGlyphCover(UI_FACE_WIDE, fSize, c, pCover, pnW, pnH) || *pnH <= 0)
      return false;
    fSize *= fTall / *pnH;
  }
  return UiGlyphCover(UI_FACE_WIDE, fSize, c, pCover, pnW, pnH);
}

float g_afDigitW[3];   // each digit's width in units, kDigitTall high
UiColor g_aMadeOf[3];  // the colours the digits were made in

// A digit from white at its head to the menus' heading ink, or Start Game's on the last.
void MakeDigit(int nDigit, UiColor top, UiColor bot, Sheet *pGlows)
{
  const char cDigit = static_cast<char>('3' - nDigit);
  std::vector<unsigned char> cover;
  int w = 0, h = 0;
  if (!Ink(cDigit, 3.0f * kDigitTall, &cover, &w, &h))
    return;
  g_afDigitW[nDigit] = kDigitTall * w / h;
  const int pw = SDL_min(w + 2, static_cast<int>(UI_PICTURE_SIDE)), ph = SDL_min(h + 2, static_cast<int>(UI_PICTURE_SIDE));
  std::vector<unsigned char> px(static_cast<size_t>(pw) * ph * 4);
  for (int j = 0; j < ph; ++j) {
    const float t = static_cast<float>(j) / (ph - 1);
    for (int i = 0; i < pw; ++i) {
      unsigned char *p = &px[(static_cast<size_t>(j) * pw + i) * 4];
      p[0] = static_cast<unsigned char>((top.r + (bot.r - top.r) * t) * 255.0f + 0.5f);
      p[1] = static_cast<unsigned char>((top.g + (bot.g - top.g) * t) * 255.0f + 0.5f);
      p[2] = static_cast<unsigned char>((top.b + (bot.b - top.b) * t) * 255.0f + 0.5f);
      p[3] = i >= 1 && j >= 1 && i <= w && j <= h ? cover[static_cast<size_t>(j - 1) * w + i - 1] : 0;
    }
  }
  UiPictureSet(SLOT_DIGIT3 + nDigit, px.data(), pw, ph);
  // its two glows, each a wide shadow and a tight one under the ink
  const float k = kGlowSide / kGlowUnits;
  if (!Ink(cDigit, k * kDigitTall, &cover, &w, &h) || w > kGlowSide || h > kGlowSide)
    return;
  Mask m(static_cast<size_t>(kGlowSide) * kGlowSide, 0.0f);
  for (int j = 0; j < h; ++j)
    for (int i = 0; i < w; ++i)
      m[static_cast<size_t>(j + (kGlowSide - h) / 2) * kGlowSide + i + (kGlowSide - w) / 2] =
          cover[static_cast<size_t>(j) * w + i] / 255.0f;
  for (int n = 0; n < 2; ++n) {
    const float g = (n == 0 ? kGlowClose : kGlowWide) * k;
    Mask a = Blurred(m, kGlowSide, kGlowSide, g);
    const Mask b = Blurred(m, kGlowSide, kGlowSide, 0.35f * g);
    for (size_t i = 0; i < a.size(); ++i)
      a[i] = 1.0f - (1.0f - a[i]) * (1.0f - b[i]);
    pGlows->Put(nDigit * kGlowSide, n * kGlowSide, kGlowSide, kGlowSide, a);
  }
}

// An arrow of the side d points at the middle: its coverage at a unit from its cell's middle.
float ArrowAt(float x, float y, int d)
{
  x = d * x + kArrowW / 2;
  const float fFrom = kArrowSlant * fabsf(y) / (kArrowH / 2);
  return fabsf(y) <= kArrowH / 2 && x >= fFrom && x <= fFrom + kArrowThick ? 1.0f : 0.0f;
}

Mask ArrowMask(const Cell &c, int d)
{
  Mask m(static_cast<size_t>(c.w) * c.h);
  for (int j = 0; j < c.h; ++j)
    for (int i = 0; i < c.w; ++i) {
      float s = 0.0f;
      for (int n = 0; n < 16; ++n)
        s += ArrowAt(((i + (n % 4 + 0.5f) / 4) / c.w - 0.5f) * c.fW, ((j + (n / 4 + 0.5f) / 4) / c.h - 0.5f) * c.fH, d);
      m[static_cast<size_t>(j) * c.w + i] = s / 16;
    }
  return m;
}

// Across a piece that is clear at both ends and full between fEnd and 1 - fEnd.
float Ends(float t, float fEnd) { return Clamp01(fminf(t, 1.0f - t) / fEnd); }

bool Same(UiColor a, UiColor b) { return a.r == b.r && a.g == b.g && a.b == b.b; }

void MakeArt(void)
{
  using namespace FrontKit;
  const UiColor of[3] = {kScInkHi, kScInkHead, kScInkAccept};
  if (g_bArt && Same(of[0], g_aMadeOf[0]) && Same(of[1], g_aMadeOf[1]) && Same(of[2], g_aMadeOf[2]))
    return;
  g_bArt = true;
  for (int i = 0; i < 3; ++i)
    g_aMadeOf[i] = of[i];
  Sheet glows, parts;
  for (int i = 0; i < 3; ++i)
    MakeDigit(i, of[0], of[i == 2 ? 2 : 1], &glows);
  Mask m(static_cast<size_t>(kTabGlow.w) * kTabGlow.h, 0.0f);
  for (int j = 0; j < kTabGlow.h; ++j)
    for (int i = 0; i < kTabGlow.w; ++i)
      if (fabsf(i + 0.5f - kTabGlow.w / 2) < kTabW / 2 && fabsf(j + 0.5f - kTabGlow.h / 2) < kTabH / 2)
        m[static_cast<size_t>(j) * kTabGlow.w + i] = 1.0f;
  glows.Put(kTabGlow, Blurred(m, kTabGlow.w, kTabGlow.h, 14.0f));
  m.assign(static_cast<size_t>(kRound.w) * kRound.h, 0.0f);
  for (int j = 0; j < kRound.h; ++j)
    for (int i = 0; i < kRound.w; ++i) {
      const float x = (i + 0.5f) / (kRound.w / 2) - 1.0f, y = (j + 0.5f) / (kRound.h / 2) - 1.0f;
      m[static_cast<size_t>(j) * kRound.w + i] = Clamp01(1.0f - sqrtf(x * x + y * y));
    }
  glows.Put(kRound, m);
  UiPictureSet(SLOT_GLOWS, glows.px.data(), UI_PICTURE_SIDE, UI_PICTURE_SIDE);
  for (int i = 0; i < 2; ++i) {
    const int d = i == 0 ? 1 : -1;
    parts.Put(kArrow[i], ArrowMask(kArrow[i], d));
    const Cell &c = kArrowGlow[i];
    parts.Put(c, Blurred(ArrowMask(c, d), c.w, c.h, 10.0f * c.w / c.fW));
  }
  m.assign(static_cast<size_t>(kLineGlow.w) * kLineGlow.h, 0.0f);
  for (int j = 0; j < kLineGlow.h; ++j) {
    const float y = (j + 0.5f - kLineGlow.h / 2) / 8.0f, v = kLineTall / (8.0f * 2.5066f) * expf(-0.5f * y * y);
    for (int i = 0; i < kLineGlow.w; ++i)
      m[static_cast<size_t>(j) * kLineGlow.w + i] = v * Ends((i + 0.5f) / kLineGlow.w, 0.32f);
  }
  parts.Put(kLineGlow, m);
  m.assign(static_cast<size_t>(kPanel.w) * kPanel.h, 0.0f);
  for (size_t i = 0; i < m.size(); ++i)
    m[i] = 0.9f * Ends((i % kPanel.w + 0.5f) / kPanel.w, 0.3f);
  parts.Put(kPanel, m);
  UiPictureSet(SLOT_PARTS, parts.px.data(), UI_PICTURE_SIDE, UI_PICTURE_SIDE);
}

// ---------------------------------------------------------------------------
// Drawing a moment of it.

UiColor Faded(UiColor c, float a) { return {c.r, c.g, c.b, Clamp01(a)}; }
UiColor Mixed(UiColor a, UiColor b, float t)
{
  return {a.r + (b.r - a.r) * t, a.g + (b.g - a.g) * t, a.b + (b.b - a.b) * t, 1.0f};
}

// A part of a slot about (x, y), w by h, all in the target's pixels.
void Part(const Cell &cell, float x, float y, float w, float h, UiColor c)
{
  UiPicturePart(x - w / 2, y - h / 2, w, h, cell.nSlot, static_cast<float>(cell.x), static_cast<float>(cell.y),
                static_cast<float>(cell.x + cell.w), static_cast<float>(cell.y + cell.h), c);
}

// The colours a digit's second is drawn in: the menus' first accent, or Start Game's.
struct Accent {
  UiColor rim, lit, glow;
};

// A line of light with the menus' windows' bright tab at its middle, and its glow.
void Line(float x, float y, float fHalf, float k, const Accent &c, float fAlpha)
{
  Part(kLineGlow, x, y, 2 * fHalf, kLineGlow.fH * k, Faded(c.glow, fAlpha));
  // in three pieces that meet on whole pixels
  const float h = fmaxf(1.0f, kLineTall * k), top = y - h / 2;
  const float x0 = floorf(x - fHalf), x1 = floorf(x - 0.36f * fHalf), x2 = floorf(x + 0.36f * fHalf), x3 = floorf(x + fHalf);
  UiGradient(x0, top, x1 - x0, h, Faded(c.rim, 0.0f), Faded(c.rim, fAlpha), true);
  UiFill(x1, top, x2 - x1, h, Faded(c.rim, fAlpha));
  UiGradient(x2, top, x3 - x2, h, Faded(c.rim, fAlpha), Faded(c.rim, 0.0f), true);
  Part(kTabGlow, x, y, kTabGlow.fW * k, kTabGlow.fH * k, Faded(c.glow, fAlpha));
  UiFill(x - kTabW / 2 * k, y - kTabH / 2 * k, kTabW * k, kTabH * k, Faded(c.lit, fAlpha));
}

// The countdown at frame f, on a target nWidth by nHeight.
void Countdown(int nWidth, int nHeight, float f)
{
  using namespace FrontKit;
  const float W = static_cast<float>(nWidth), H = static_cast<float>(nHeight), k = H / 1080.0f;
  const int nDigit = f < kDigitAt[0] ? -1 : f < kDigitAt[1] ? 0 : f < kDigitAt[2] ? 1 : 2;
  const float fGo = static_cast<float>(kGoFrame);
  const float fAt = nDigit < 0 ? 0.0f : static_cast<float>(kDigitAt[nDigit]);
  const float fSince = f - fAt, fThrough = nDigit < 0 ? 0.0f : Seg(f, fAt, nDigit == 2 ? fGo : fAt + 30.0f);
  const float fCome = Seg(f, 2.0f, 11.0f), fLeave = Seg(f, fGo, static_cast<float>(kGone));
  const float fOn = fCome * (1.0f - Seg(fLeave, 0.2f, 1.0f));
  if (fOn <= 0.0f)
    return;
  const float fFlash = nDigit < 0 ? 0.0f : 1.0f - Out(Clamp01(fSince / 14.0f));
  const float fWarm = nDigit == 2 ? Clamp01(fSince / 4.0f) : 0.0f;
  const float x = W / 2, y = kMidY * k, fHalf = fminf(620.0f * k, W * 0.44f);
  const float fApart = (104.0f * Out(fCome) + 70.0f * Out(fLeave)) * k;
  // the map stays in sight, and is bright again within a tenth of a second of the game going
  UiFill(0.0f, 0.0f, W, H, Faded(kScBlack, 0.3f * fOn * (1.0f - Seg(fLeave, 0.0f, 0.35f))));
  const float fPanel = fOn * (1.0f - fLeave);
  Part(kPanel, x, y, 2 * fHalf, 2 * fApart, Faded(kScFillSolid, fPanel));
  UiPushClip(x - fHalf, y - fApart, x + fHalf, y + fApart);
  const float fRound = 2 * 0.62f * fHalf;
  Part(kRound, x, y, fRound, 0.34f * fRound, Faded(kScButton.bot, 0.5f * (0.55f + 0.45f * fFlash) * (1.0f - fWarm) * fPanel));
  Part(kRound, x, y, fRound, 0.34f * fRound, Faded(kScAccept.bot, 0.5f * (0.7f + 0.3f * fFlash) * fWarm * fPanel));
  UiPopClip();
  const UiColor warmGlow = Mixed(kScAccept.lip, kScAccept.bot, 0.25f);
  const Accent accents[2] = {{kScRim, kScInkLabel, kScGlow}, {kScAccept.rim, kScAcceptHi.rim, warmGlow}};
  for (int n = 0; n < 2; ++n) {
    const float a = fOn * (n == 0 ? 1.0f - fWarm : fWarm);
    if (a <= 0.002f)
      continue;
    const Accent &c = accents[n];
    Line(x, y - fApart, fHalf, k, c, a);
    Line(x, y + fApart, fHalf, k, c, a);
    // the arrows go out through each second, from the ends to the number
    const float fLit = nDigit < 0 ? kArrows * fCome : kArrows * (1.0f - fThrough);
    for (int i = 0; i < kArrows; ++i)
      for (int s = 0; s < 2; ++s) {
        const float ax = x + (s == 0 ? 1 : -1) * (kArrowFrom + i * kArrowStep + kArrowW / 2) * k;
        const float fThis = a * (1.0f - i * 0.055f) * (1.0f - fLeave), fOne = Clamp01(fLit - i);
        Part(kArrow[s], ax, y, kArrow[s].fW * k, kArrow[s].fH * k, Faded(c.rim, 0.22f * fThis));
        Part(kArrowGlow[s], ax, y, kArrowGlow[s].fW * k, kArrowGlow[s].fH * k, Faded(c.glow, fThis * fOne));
        Part(kArrow[s], ax, y, kArrow[s].fW * k, kArrow[s].fH * k, Faded(c.lit, fThis * fOne));
      }
  }
  if (nDigit < 0)
    return;
  // the digit: up at once, its glow settling, and out over its last three frames
  const float fOut = nDigit == 2 ? 1.0f - Seg(fLeave, 0.15f, 0.8f) : 1.0f - Seg(fThrough, 0.9f, 1.0f);
  const float a = Clamp01(fSince / 2.5f) * fOut;
  const UiColor glow = nDigit == 2 ? warmGlow : kScGlow;
  for (int n = 0; n < 2; ++n) {
    const Cell c = {SLOT_GLOWS, nDigit * kGlowSide, n * kGlowSide, kGlowSide, kGlowSide, kGlowUnits, kGlowUnits};
    Part(c, x, y, kGlowUnits * k, kGlowUnits * k, Faded(glow, a * (n == 0 ? 1.0f - fFlash : fFlash)));
  }
  UiPicture(x - g_afDigitW[nDigit] / 2 * k, y - kDigitTall / 2 * k, g_afDigitW[nDigit] * k, kDigitTall * k,
            SLOT_DIGIT3 + nDigit, {1.0f, 1.0f, 1.0f, a});
}

// The beep as each digit comes up, the 3, the 2 and the 1; once, for the last one reached, when
// a slow pass steps over more than one.
void Beep(double f)
{
  int nReached = 0;
  for (int i = 0; i < 3; ++i)
    if (f >= kDigitAt[i])
      nReached = i + 1;
  if (nReached > g_nBeeped) {
    g_nBeeped = nReached;
    sub_49E740(kSfxCountdown);
  }
}

}  // namespace

void PortIntroGameStarts(void)
{
  g_bHolding = false;
  g_nBeeped = 0;
  // the game a watched skirmish makes stops at its first frame (port_watchgame.h)
  const bool bSkirmish = PortFrontSkirmishGame() && !gbMultiPlayerMode && !PortWatchMaking();
  const bool bRoomMatch = PortLanLobbyActive() && gbMultiPlayerMode;
  g_nState = (bSkirmish || bRoomMatch) && gPlayback == 0 && !IsALoadedGame() ? INTRO_ARMED : INTRO_OFF;
  if (g_nState == INTRO_ARMED) {
    PortMotionArriveCancel();  // a room's match comes from under the lobby's cover (port_lanlobby.cpp)
    PortMotionArriveHold();
    FrontKit::FrontLog(bRoomMatch ? "intro: a room's match, held for its countdown\n"
                                  : "intro: a skirmish, held for its countdown\n");
  } else {
    PortMotionGameStarts();
  }
}

bool PortIntroArmed(void)
{
  return g_nState != INTRO_OFF;
}

bool PortIntroHolds(void)
{
  if (g_nState == INTRO_OFF)
    return false;
  if (g_nState == INTRO_ARMED) {
    g_nState = INTRO_PLAYING;
    g_nStartNs = SDL_GetTicksNS();
    g_fStartAt = PortMotionClock();
    g_bHolding = true;
    PortMotionArrive();
  }
  PortPresentRedraw();
  const double t = Since();
  const double f = (t - kCountdownAt) * kFps;
  if (t >= kConsoleAt)
    PortHudArrive();  // a HUD design comes in as the console would, before the countdown
  Beep(f);
  if (g_bHolding && f >= kGoFrame) {
    g_bHolding = false;
    // the held seconds back to the game's clock, as unpause_game(1) gives a pause's
    sub_47A620(static_cast<int>(static_cast<double>(SDL_GetTicksNS() - g_nStartNs) / 1e9 + 0.5));
    FrontKit::FrontLog("intro: the game goes after %.2f s\n", t);
  }
  if (f >= kGone)
    g_nState = INTRO_OFF;
  return g_bHolding;
}

// The player's keys and buttons wait while it holds the game.
static bool LayerHold(unsigned uMsg, unsigned long long wParam, long long lParam)
{
  (void)wParam;
  if (g_nState == INTRO_OFF || (g_nState == INTRO_PLAYING && !g_bHolding))
    return false;
  return PortMotionIsAction(uMsg, lParam);
}

// Over all of the target, the game's box aside; false when there is nothing to draw.
static bool LayerDraw(int nWidth, int nHeight, float fX, float fY, float fW, float fH)
{
  (void)fX;
  (void)fY;
  (void)fW;
  (void)fH;
  if (g_nState == INTRO_OFF)
    return false;
  MakeArt();  // under the black, before anything is seen
  // the black it starts in and the map coming out of it are the motion's (port_overlay.cpp)
  if (g_nState == INTRO_ARMED)
    return true;
  const double t = Since();
  const float f = static_cast<float>((t - kCountdownAt) * kFps);
  if (f >= 0.0f && f < kGone)
    Countdown(nWidth, nHeight, f);
  return true;
}

// The countdown as a layer over the game (port_overlay.h), the top one, holding the player's
// input while it holds the game.
const PortOverlayLayer kLayer = {
    "intro", PORT_OVERLAY_INTRO, 0,
    PortIntroArmed, NULL, LayerDraw, LayerHold, NULL, NULL, NULL};
PORT_OVERLAY_LAYER(kLayer);
