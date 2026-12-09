#pragma once
#include "common.h"

// Story conversations before a song (DialogueBox / Conversation): gfx/dialogue-<id>.atl + .txt.
bool dialogueStart(const char *id);
bool dialogueUpdate(float dt, u32 down); // false once it has ended or been skipped
void dialogueDraw(void);                 // over the stage, on the top screen
void dialogueStop(void);
