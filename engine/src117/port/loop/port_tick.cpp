// port_tick.cpp -- the game's frame on a thread of its own (port_tick.h; docs/modules/loop.md,
// "The tick thread").
//
// The window's thread owns the window: SDL gives the swapchain's image and the system's input
// only there. A frame of a large game takes longer than the display's refresh, so while it ran
// on that thread nothing was shown and the mouse stood still. Here the window's thread hands
// the frame to the tick thread and waits for it, and while it waits it pumps the system's
// input into the message queue and shows the last picture again from what the presenter kept
// (PortPresentAgain). It runs no game code and reads no game state until the frame is back, so
// the two threads share nothing live and the game needs no lock: it is still one thread's work
// at a time, in the same order.
//
// The thread starts at the first frame handed over and lives for the program. It has the
// floating point settings of the thread that started it and a stack as large as a main
// thread's, since the game's code was written for one.
#include "port_tick.h"

#include <stdlib.h>
#include <atomic>
#include <cfenv>
#include <chrono>
#include <condition_variable>
#include <mutex>
#include <SDL3/SDL.h>
#include "port_clock.h"
#include "port_perf.h"
#include "port_workers.h"
#include "../platform/port_log.h"
#include "../tools/port_crash.h"  // PortCrashGameThread
#include "../render/port_present.h"
#include "../render/port_view.h"  // the scroll while a piece is out

namespace {

int g_nOn = -1;      // HYPERION_TICK_THREAD: 0 never, 1 always, 2 (not set) while frames are long
bool g_bLong;        // the game's frames are long: what 2 goes by
int g_nLong, g_nShort;
// A piece of this many ms cannot be followed by a draw within a refresh of 60 Hz; three of
// them say the frames are long, and LONG_REST pieces in a row under SHORT_MS that they are not.
const double LONG_MS = 12.0, SHORT_MS = 6.0;
const int LONG_REST = 1500;
bool g_bForce;       // HYPERION_TICK_FORCE: also where a frame is not shown again
int g_nPadMs;        // HYPERION_TICK_PAD_MS
bool g_bInline;      // PortTickInline
std::atomic<bool> g_bRunning;
const PortLogger g_log("hyperion_tick.log");
unsigned int g_anCounts[PORT_TICK_COUNTS];
bool g_bShownAgain;  // a frame shown again since PortTickShownTake

#if !defined(__EMSCRIPTEN__)
std::mutex g_m;
std::condition_variable g_cvWork;  // a piece handed over
std::condition_variable g_cvDone;  // it has run
const std::function<void()> *g_pFn;
bool g_bDone = true;
bool g_bStarted;
std::fenv_t g_fenv;
thread_local bool t_bTick;

int SDLCALL TickThread(void *)
{
  t_bTick = true;
  std::fesetenv(&g_fenv);
  PortCrashGameThread();  // a fault in a frame here is the game's, reported with its replay
  PortCoresThreadHere();    // the game's cores hold this thread too (port_workers.cpp)
  PortPerfProfileThreadHere();  // HYPERION_PROFILE samples the thread the game runs on
  std::unique_lock<std::mutex> lock(g_m);
  for (;;) {
    g_cvWork.wait(lock, [] { return g_pFn != NULL; });
    const std::function<void()> *pFn = g_pFn;
    lock.unlock();
    (*pFn)();
    if (g_nPadMs > 0)
      SDL_Delay(static_cast<Uint32>(g_nPadMs));
    lock.lock();
    g_pFn = NULL;
    g_bDone = true;
    g_cvDone.notify_one();
  }
  return 0;
}

bool Start(void)
{
  if (g_bStarted)
    return true;
  std::fegetenv(&g_fenv);
  PortCoresThreadWindow();  // this thread stays on the game's cores with the tick thread
  SDL_PropertiesID props = SDL_CreateProperties();
  SDL_SetPointerProperty(props, SDL_PROP_THREAD_CREATE_ENTRY_FUNCTION_POINTER, reinterpret_cast<void *>(TickThread));
  SDL_SetStringProperty(props, SDL_PROP_THREAD_CREATE_NAME_STRING, "Hyperion tick");
  SDL_SetNumberProperty(props, SDL_PROP_THREAD_CREATE_STACKSIZE_NUMBER, 8 << 20);
  SDL_Thread *pThread = SDL_CreateThreadWithProperties(props);
  SDL_DestroyProperties(props);
  if (pThread == NULL) {
    g_nOn = 0;  // no thread to be had: the frames run where they are called
    return false;
  }
  SDL_DetachThread(pThread);
  g_bStarted = true;
  g_log("the game's frames run on the tick thread%s%s", g_bForce ? ", forced" : "",
        g_nPadMs > 0 ? ", each padded" : "");
  return true;
}
#endif

void Read(void)
{
  if (g_nOn >= 0)
    return;
  g_nOn = 0;
#if !defined(__EMSCRIPTEN__) && !defined(HX_DESIGN)
  const char *psz = getenv("HYPERION_TICK_THREAD");
  g_nOn = psz == NULL ? 2 : atoi(psz) == 1 ? 1 : 0;
  psz = getenv("HYPERION_TICK_FORCE");
  g_bForce = psz != NULL && atoi(psz) == 1;
  psz = getenv("HYPERION_TICK_PAD_MS");
  if (psz != NULL && !PortClockHarness())
    g_nPadMs = SDL_clamp(atoi(psz), 0, 1000);
#endif
}

// Whether the frames go to the tick thread where they can: always, or while they are long.
bool Wanted(void)
{
  Read();
  return g_nOn == 1 || (g_nOn == 2 && g_bLong);
}

// What a piece took, on the window's thread, for the frames' length.
void Took(double dMs)
{
  if (g_nOn != 2)
    return;
  if (dMs >= LONG_MS) {
    g_nShort = 0;
    if (++g_nLong >= 3 && !g_bLong) {
      g_bLong = true;
      g_log("the game's frames are long (%.1f ms): they go to the tick thread", dMs);
    }
  } else if (dMs < SHORT_MS && g_bLong && ++g_nShort >= LONG_REST) {
    g_bLong = false;
    g_nLong = g_nShort = 0;
    g_log("the game's frames are short again: they run on the window's thread");
  }
}

}  // namespace

bool PortTickOn(void)
{
  if (!Wanted())
    return false;
  return g_bForce || (!PortClockHarness() && !g_bInline && PortPresentAgainCan());
}

bool PortTickShows(void)
{
  return Wanted() && !g_bInline && !PortClockHarness() && PortPresentAgainCan();
}

void PortTickInline(bool bInline)
{
  g_bInline = bInline;
}

bool PortTickRunning(void)
{
  return g_bRunning.load(std::memory_order_relaxed);
}

int PortTickPadMs(void)
{
  Read();
  return g_nPadMs;
}

void PortTickRun(const std::function<void()> &fn)
{
#if defined(__EMSCRIPTEN__)
  fn();
#else
  if (t_bTick) {
    fn();
    return;
  }
  const std::chrono::steady_clock::time_point t0 = std::chrono::steady_clock::now();
  if (!PortTickOn() || !Start()) {
    fn();
    Took(std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count());
    return;
  }
  // what the scroll's steps meanwhile need of the game is read now, before the piece is out
  PortViewTickScrollBegin();
  std::unique_lock<std::mutex> lock(g_m);
  g_pFn = &fn;
  g_bDone = false;
  g_bRunning.store(true, std::memory_order_relaxed);
  g_cvWork.notify_one();
  // a short frame is back before anything is due; a long one is waited for a frame's period
  // at a time, the input pumped and the picture shown again between the waits
  while (!g_bDone) {
    const double dDue = PortPresentAgainDueIn();
    const long long nUs = dDue <= 0.0 ? 200 : dDue > 0.004 ? 4000 : static_cast<long long>(dDue * 1e6) + 50;
    if (g_cvDone.wait_for(lock, std::chrono::microseconds(nUs), [] { return g_bDone; }))
      break;
    lock.unlock();
    PortPresentAgain();
    lock.lock();
  }
  g_bRunning.store(false, std::memory_order_relaxed);
  lock.unlock();
  PortViewTickScrollEnd();  // and the game's view takes them
  Took(std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - t0).count());
#endif
}

static std::chrono::steady_clock::time_point g_tDrawFrom, g_tStepFrom;
static double g_dDrawMs;  // what the last draw took
// what a draw, a step of the game and the clock's time for a step come to, each smoothed over
// some eight of them
static double g_dDrawAvg, g_dStepAvg, g_dDueAvg;

static void Smooth(double *pdAvg, double d)
{
  *pdAvg = *pdAvg == 0.0 ? d : *pdAvg + (d - *pdAvg) * 0.125;
}

void PortTickStepFrom(void)
{
  g_tStepFrom = std::chrono::steady_clock::now();
}

void PortTickStepTo(int nDueMs)
{
  if (nDueMs <= 0)
    return;  // a paused game's pass
  Smooth(&g_dStepAvg, std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - g_tStepFrom).count());
  Smooth(&g_dDueAvg, nDueMs);
}

void PortTickDrawFrom(void)
{
  g_tDrawFrom = std::chrono::steady_clock::now();
}

void PortTickDrawTo(void)
{
  g_dDrawMs = std::chrono::duration<double, std::milli>(std::chrono::steady_clock::now() - g_tDrawFrom).count();
  Smooth(&g_dDrawAvg, g_dDrawMs);
}

bool PortTickDrawWaits(bool bLate)
{
  const int EVERY_MOST = 2;
  const double DRAW_OF_STEP = 0.15;  // a draw this much of the step never waits
  static int s_nWaited;
  static int s_nEvery = 1;  // a picture every so many game frames
  // HYPERION_DRAW_WAITS=0: never; HYPERION_DRAW_SLOW: the per cent slower the game may run
  static const bool s_bOff = [] {
    const char *psz = getenv("HYPERION_DRAW_WAITS");
    return psz != NULL && atoi(psz) == 0;
  }();
  static const double s_dSlow = [] {
    const char *psz = getenv("HYPERION_DRAW_SLOW");
    return 1.0 + SDL_clamp(psz != NULL ? atoi(psz) : 25, 0, 100) / 100.0;
  }();
  if (s_bOff || !bLate || !PortTickShows() || g_dDueAvg <= 0.0) {
    s_nWaited = 0;
    return false;
  }
  // with a picture every n frames a frame costs the step and an nth of the draw; the fewest n
  // that leaves the game the speed it may have, and one fewer only once that fits with a tenth
  // to spare, so the beat does not go to and fro
  const double dRoom = SDL_max(g_dDueAvg * s_dSlow - g_dStepAvg, g_dStepAvg * DRAW_OF_STEP);
  auto fits = [dRoom](int n, double dSpare) { return g_dDrawAvg * dSpare <= dRoom * n; };
  while (s_nEvery < EVERY_MOST && !fits(s_nEvery, 1.0))
    ++s_nEvery;
  while (s_nEvery > 1 && fits(s_nEvery - 1, 1.1))
    --s_nEvery;
  if (s_nWaited + 1 >= s_nEvery) {
    s_nWaited = 0;
    return false;
  }
  ++s_nWaited;
  PortTickCount(PORT_TICK_WAITED);
  return true;
}

bool PortTickDrawHolds(int nDueInMs)
{
  static const bool s_bOff = [] {
    const char *psz = getenv("HYPERION_DRAW_HOLDS");
    return psz != NULL && atoi(psz) == 0;
  }();
  if (s_bOff || PortClockHarness() || nDueInMs < 0)
    return false;
  return static_cast<double>(nDueInMs) < g_dDrawMs;
}

bool PortTickShownTake(void)
{
  const bool bShown = g_bShownAgain;
  g_bShownAgain = false;
  return bShown;
}

void PortTickCount(int nWhat)
{
  if (nWhat < 0 || nWhat >= PORT_TICK_COUNTS)
    return;
  ++g_anCounts[nWhat];
  if (nWhat == PORT_TICK_AGAIN)
    g_bShownAgain = true;
  if (nWhat == PORT_TICK_AGAIN && g_anCounts[PORT_TICK_AGAIN] % 600 == 0)
    g_log("%u frames shown again while a frame ran; the cursor moved in %u of them, the map in %u; %u draws waited "
          "for a late game", g_anCounts[PORT_TICK_AGAIN], g_anCounts[PORT_TICK_CURSOR], g_anCounts[PORT_TICK_SCROLL],
          g_anCounts[PORT_TICK_WAITED]);
}
