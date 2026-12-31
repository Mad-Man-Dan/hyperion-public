// port_hxai.h -- Hyperion AI: the computer that plays a command seat (h/hxseat.h;
// docs/modules/gameplay.md).
//
// A seat decides from an observation of what its player has and sees, made on the game's
// thread at one frame, and its thinking runs on the worker pool from that observation and
// the seat's own memory alone, never the game's state. Its answer is commands, the bytes a
// person's clicks send, given a fixed number of frames after the observation, the seats in slot
// order. So the game is the same on any number of threads, and the replay, which records the
// commands under the seat's source byte, plays the seat without any of this running.
#pragma once

// As a game starts (game_init): the last game's seats and the jobs in flight are let go.
void HxAiGameBegin(void);
// Before a game frame (gameloop_update, beside the trainer's feed): the commands due.
void HxAiFeed(void);
// After a game frame: the due seats' observations, and their think jobs posted.
void HxAiFrameEnd(void);
// Every think job in flight is joined, its commands kept for their frame.
void HxAiSettle(void);
