#pragma once
#include "common.h"

void menuEnter(Scene s);
void menuExit(void);
Scene menuUpdate(Scene s, float dt, u32 down, u32 held);
void menuDraw(Scene s);
void menusStopMusic(void);
u32 menuTextureKB(void);
void storySelectWeek(int w); // autotests
void menusSkipIntro(void);     // autotests
