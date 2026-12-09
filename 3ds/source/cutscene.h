#pragma once
#include "common.h"

bool cutsceneStart(const char *name); // sdmc:/3ds/funkin3ds/videos/<name>.mpg + .ogg
// Looping video without its own sound (results screens): from the end back to `loopStart` seconds.
bool cutsceneStartLoop(const char *name, double loopStart, bool withSound);
void cutsceneDrawVideo(float x, float y, float width);
bool cutsceneUpdate(float dt, u32 down); // false once it has ended or been skipped
void cutsceneDraw(void);
void cutsceneStop(void);
bool cutsceneActive(void);
