#pragma once
#include "common.h"

bool playEnter(int song, const char *diff);
Scene playUpdate(float dt, u32 down, u32 held);
void playDraw(void);
void playExit(void);
bool playInCutscene(void);
bool playInDeath(void);
bool playInDialogue(void);
float playDopMs(void);
float playFirstPlayerNote(void); // autotests
void drawPlayIcons(float ox, float oy, float px, float py);
bool playTrainPassing(void); // autotests

// Read by the performance screen and the autotest log.
typedef struct
{
  double songPos;
  bool started, paused, dead, finished;
  int score, combo, maxCombo, misses, notesHit, counts[4];
  float health, loadMs;
  u32 textureKB;
} PlayStats;
const PlayStats *playStats(void);
