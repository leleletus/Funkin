#include "common.h"

#include <stdarg.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

C3D_RenderTarget *top, *bottom;
C2D_TextBuf textBuf;
SongInfo songs[MAX_SONGS];
int songCount;
WeekInfo weeks[MAX_WEEKS];
int weekCount;
int diffSel = 1;
char playDiff[16] = "normal";
Sfx *sfxScroll, *sfxConfirm, *sfxCancel, *sfxMiss[3], *sfxIntro[4], *sfxIntroPixel[4];
bool botplay;
int storyWeek = -1, storySong;
ResultData storyTotal, lastResult;
int playSong;

static FILE *logFile;

const char *diffName(int d)
{
  static const char *n[3] = {"easy", "normal", "hard"};
  return n[d < 0 ? 0 : d > 2 ? 2 : d];
}

int findSong(const char *id)
{
  for (int i = 0; i < songCount; i++)
    if (strcmp(songs[i].id, id) == 0) return i;
  return -1;
}

void text(const char *s, float x, float y, float size, u32 color, u32 flags)
{
  C2D_Text t;
  C2D_TextParse(&t, textBuf, s);
  C2D_TextOptimize(&t);
  C2D_DrawText(&t, C2D_WithColor | flags, x, y, 0.9f, size, size, color);
}

float textWidth(const char *s, float size)
{
  C2D_Text t;
  float w = 0, h = 0;
  C2D_TextParse(&t, textBuf, s);
  C2D_TextGetDimensions(&t, size, size, &w, &h);
  return w;
}

void gpuIdle(void)
{
  // A frame that draws nothing: C3D_FrameBegin(SYNCDRAW) waits for the previous frame to finish on the GPU.
  C3D_FrameBegin(C3D_FRAME_SYNCDRAW);
  C3D_FrameEnd(0);
}

u32 linearFreeKB(void)
{
  return linearSpaceFree() / 1024;
}

void logLine(const char *fmt, ...)
{
  if (!logFile) logFile = fopen(WDATA "/log.txt", "a");
  if (!logFile) return;
  va_list ap;
  va_start(ap, fmt);
  vfprintf(logFile, fmt, ap);
  va_end(ap);
  fputc('\n', logFile);
  fflush(logFile);
}

// ------------------------------------------------------------------ scores

#define MAX_SCORES 256
static struct
{
  char id[40], diff[16];
  int score;
} scores[MAX_SCORES];
static int scoreCount = -1;

static void scoresLoad(void)
{
  scoreCount = 0;
  FILE *f = fopen(WDATA "/scores.txt", "r");
  if (!f) return;
  while (scoreCount < MAX_SCORES && fscanf(f, "%39s %15s %d", scores[scoreCount].id, scores[scoreCount].diff, &scores[scoreCount].score) == 3)
    scoreCount++;
  fclose(f);
}

int scoreGet(const char *id, const char *diff)
{
  if (scoreCount < 0) scoresLoad();
  for (int i = 0; i < scoreCount; i++)
    if (strcmp(scores[i].diff, diff) == 0 && strcmp(scores[i].id, id) == 0) return scores[i].score;
  return 0;
}

void scoreSubmit(const char *id, const char *diff, int score)
{
  if (scoreCount < 0) scoresLoad();
  int i = 0;
  while (i < scoreCount && !(strcmp(scores[i].diff, diff) == 0 && strcmp(scores[i].id, id) == 0))
    i++;
  if (i == scoreCount)
  {
    if (scoreCount == MAX_SCORES) return;
    snprintf(scores[i].id, sizeof(scores[i].id), "%s", id);
    snprintf(scores[i].diff, sizeof(scores[i].diff), "%s", diff);
    scores[i].score = 0;
    scoreCount++;
  }
  if (score <= scores[i].score) return;
  scores[i].score = score;
  FILE *f = fopen(WDATA "/scores.txt", "w");
  if (!f) return;
  for (int k = 0; k < scoreCount; k++)
    fprintf(f, "%s %s %d\n", scores[k].id, scores[k].diff, scores[k].score);
  fclose(f);
}

// ------------------------------------------------------------------ animations

void animSet(Anim *a, const Atlas *atlas, const char *name)
{
  a->atlas = atlas;
  a->anim = atlasFind(atlas, name);
  a->ms = 0;
}

void animRestart(Anim *a)
{
  a->ms = 0;
}

void animUpdate(Anim *a, float dt)
{
  a->ms += dt;
}

static int animFrame(const Anim *a)
{
  const AtlasAnim *an = &a->atlas->anims[a->anim];
  int f = (int)(a->ms * an->fps / 1000.0f);
  return an->loop ? f % an->count : (f < an->count ? f : an->count - 1);
}

bool animDone(const Anim *a)
{
  if (!a->atlas || a->anim < 0) return true;
  const AtlasAnim *an = &a->atlas->anims[a->anim];
  return !an->loop && a->ms * an->fps / 1000.0f >= an->count;
}

void animDraw(const Anim *a, float x, float y, float depth, float alpha)
{
  if (!a->atlas || a->anim < 0) return;
  const AtlasAnim *an = &a->atlas->anims[a->anim];
  atlasDrawFrame(a->atlas, an->frames[animFrame(a)], x - an->offX, y - an->offY, depth, alpha);
}

// ------------------------------------------------------------------ settings

Settings settings = {false, true, 0, 0, true};

void settingsLoad(void)
{
  FILE *f = fopen(WDATA "/settings.txt", "r");
  if (!f) return;
  char key[32];
  int v;
  while (fscanf(f, "%31s %d", key, &v) == 2)
  {
    if (strcmp(key, "downscroll") == 0) settings.downscroll = v;
    else if (strcmp(key, "ghostTapping") == 0) settings.ghostTapping = v;
    else if (strcmp(key, "noteOffset") == 0) settings.noteOffset = v;
    else if (strcmp(key, "character") == 0) settings.character = v;
    else if (strcmp(key, "perfInfo") == 0) settings.perfInfo = v;
  }
  fclose(f);
}

void settingsSave(void)
{
  FILE *f = fopen(WDATA "/settings.txt", "w");
  if (!f) return;
  fprintf(f, "downscroll %d\nghostTapping %d\nnoteOffset %d\ncharacter %d\nperfInfo %d\n", settings.downscroll, settings.ghostTapping,
          settings.noteOffset, settings.character, settings.perfInfo);
  fclose(f);
}

bool songIsPico(const SongInfo *s)
{
  return strncmp(s->player, "pico", 4) == 0;
}
