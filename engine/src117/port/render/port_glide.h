// Sprites drawn part-way between their last two places (HYPERION_GLIDE=1). The game moves a
// unit once a step, 23.8 times a second at Fastest, and the window shows a picture at each
// refresh: a sprite that moved in the last step is drawn that step's way back, less the part
// of the step's time that has passed, so its motion shows at the display's rate. Presentation
// only: the tables here are of no game's state, in no hash, save or replay.
#pragma once

bool PortGlideOn(void);
// Before a step of the game.
void PortGlideStepBegin(void);
// Before a draw: the time to the next step and a step's length, in milliseconds; a draw with
// neither glides nothing.
void PortGlideLeft(int nDueInMs, int nStepMs);
// A sprite about to move from nX, nY (CSprite::SetPosition), on any thread: each sprite is
// moved by one.
void PortGlideMoved(unsigned int nSprite, int nX, int nY);
// A sprite made in a slot: what the slot's last one left is dropped.
void PortGlideNew(unsigned int nSprite);
// How far from its place at nX, nY the sprite is drawn now, in the map's pixels; false when
// it is drawn where it stands.
bool PortGlideOf(unsigned int nSprite, int nX, int nY, int *pnDx, int *pnDy);
