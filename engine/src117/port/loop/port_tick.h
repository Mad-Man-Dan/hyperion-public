// port_tick.h -- the game's frame on a thread of its own (port_tick.cpp; docs/modules/loop.md,
// "The tick thread"), so the window's thread keeps showing the picture and taking the mouse
// while a long frame runs. The game is still one thread's work at a time: the window's thread
// hands a piece of it over and waits for it, and runs nothing of the game until it is back.
#pragma once

#include <functional>

// Whether the game's frames are handed to the tick thread, in a program with threads: while
// they are long (three pieces of 12 ms or more, until 1,500 in a row are under 6 ms), always
// with HYPERION_TICK_THREAD=1 and never with 0. A run under the replay harness, a hidden
// window and a presenter that cannot show a frame again run them where they are called, as
// does a game stepped as fast as it goes (PortTickInline); HYPERION_TICK_FORCE=1 hands them
// over there too, for testing.
bool PortTickOn(void);

// Whether the window's thread shows frames again while a frame runs: the tick thread on, in a
// window whose presenter can, not in a pass that steps the game as fast as it goes, and not
// under the replay harness (HYPERION_TICK_FORCE or not).
// What a frame shown again has to move by itself is drawn apart from the game's frame for it
// (the cursor, port_hwcursor.cpp).
bool PortTickShows(void);

// The loop's word each pass: the frames of this pass run where they are called (a benchmark
// as fast as it goes, a replay moved, a seek).
void PortTickInline(bool bInline);

// Runs fn on the tick thread and returns when it has run. Meanwhile the calling thread takes
// the system's input into the message queue and shows the last picture again when a frame is
// due (PortPresentAgain); it reads nothing of the game. Off, or called on the tick thread, fn
// runs where it is called.
void PortTickRun(const std::function<void()> &fn);

// Whether a piece of the game is running on the tick thread now, for what must not run beside
// it on the window's.
bool PortTickRunning(void);

// HYPERION_TICK_PAD_MS=<ms>: each frame handed over takes that much longer, so a small game
// shows what a long frame does. Never under the replay harness.
int PortTickPadMs(void);

// Whether a frame was shown again since this was last asked. Those frames take the frame rate's
// turns, so the loop asks after a frame has run and, where one was, draws the game's new frame at
// once: without that a game whose frames follow each other with no rest would seldom be drawn.
bool PortTickShownTake(void);

// Whether this pass's draw waits for a later pass. Where frames are shown again, a game frame
// that ended late (the next is already due) is drawn all the same while a step and a draw take
// no more than a quarter over the step's time on the game's clock, or the draw no more than
// 15% of the step: the game runs that much slower and every frame of it is seen, evenly. Past
// that a picture is drawn every second frame and the frame between is followed by the next at
// once. PortTickStepFrom and To go round the loop's step of the game, To with the ms the
// game's clock gives the step, and PortTickDrawFrom and To round a draw, for what each takes.
// HYPERION_DRAW_WAITS=0 draws every frame; HYPERION_DRAW_SLOW=<per cent> is how much longer a
// step with its draw may take before a draw waits (25).
bool PortTickDrawWaits(bool bLate);
void PortTickStepFrom(void);
void PortTickStepTo(int nDueMs);
void PortTickDrawFrom(void);
void PortTickDrawTo(void);
// Whether a draw of a game that has not stepped is left out: the next step is due before a
// draw as long as the last would end, and would wait for it, so the game's frames would come
// unevenly. Never under the harness, whose clock is not the wall's.
bool PortTickDrawHolds(int nDueInMs);

// Counts for hyperion_tick.log, which says every 600 frames shown again how many there were and
// in how many the cursor and the map moved: PORT_TICK_AGAIN a frame shown again, PORT_TICK_CURSOR
// the cursor put at a new place in one, PORT_TICK_SCROLL the map.
enum { PORT_TICK_AGAIN, PORT_TICK_CURSOR, PORT_TICK_SCROLL, PORT_TICK_WAITED, PORT_TICK_COUNTS };
void PortTickCount(int nWhat);
