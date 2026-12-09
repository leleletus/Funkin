#pragma once
#include "common.h"

bool cutsceneStart(const char *name); // sdmc:/3ds/funkin3ds/videos/<name>.mpg + .ogg
bool cutsceneUpdate(float dt, u32 down); // false once it has ended or been skipped
void cutsceneDraw(void);
void cutsceneStop(void);
bool cutsceneActive(void);
