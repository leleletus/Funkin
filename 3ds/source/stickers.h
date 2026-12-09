#pragma once
#include "common.h"

// The sticker transition (StickerSubState): stickers cover the top screen while a song loads, then go away.
void stickersCover(void (*drawUnder)(void)); // draws the stickers appearing for 0.9 s over drawUnder's screen
void stickersUncoverStart(void);
void stickersDrawUncover(float dt);          // over the next screen until they are gone, then frees them
bool stickersActive(void);
void stickersRelease(void);                  // frees them now (leaving the song early)
