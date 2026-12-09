#include "stickers.h"

#include <math.h>
#include <stdlib.h>

#define MAX_STICKERS 64

static Atlas atlas;
static Sfx *clicks[5];
static struct
{
  float x, y, angle, timing;
  int anim;
} stickers[MAX_STICKERS];
static int count;
static bool loaded, uncovering, freeNextFrame;
static float uncoverMs;

static void load(void)
{
  if (loaded) return;
  atlasLoad(&atlas, DATA "/gfx", "stickers");
  for (int i = 0; i < 5; i++)
  {
    char path[64];
    snprintf(path, sizeof(path), DATA "/sfx/sticker%d.pcm", i + 1);
    clicks[i] = sfxLoad(path);
  }
  loaded = true;
  // Rows across the screen with random gaps and angles, shown in a shuffled order (StickerSubState.regenStickers).
  count = 0;
  float x = -30, y = -30;
  while (count < MAX_STICKERS && atlas.animCount > 0)
  {
    int a = rand() % atlas.animCount;
    float w = atlas.frames[atlas.anims[a].frames[0]].sub.width;
    stickers[count].x = x;
    stickers[count].y = y;
    stickers[count].angle = (float)((rand() % 131) - 60) * (float)M_PI / 180.0f;
    stickers[count].anim = a;
    count++;
    x += w * 0.5f;
    if (x >= TOP_W)
    {
      if (y > TOP_H) break;
      x = -30;
      y += 22 + rand() % 16;
    }
  }
  for (int i = count - 1; i > 0; i--)
  {
    int j = rand() % (i + 1);
    float tx = stickers[i].x, ty = stickers[i].y, ta = stickers[i].angle;
    int tn = stickers[i].anim;
    stickers[i].x = stickers[j].x, stickers[i].y = stickers[j].y, stickers[i].angle = stickers[j].angle, stickers[i].anim = stickers[j].anim;
    stickers[j].x = tx, stickers[j].y = ty, stickers[j].angle = ta, stickers[j].anim = tn;
  }
  for (int i = 0; i < count; i++)
    stickers[i].timing = 900.0f * i / count;
}

static void unload(void)
{
  atlasFree(&atlas);
  for (int i = 0; i < 5; i++)
  {
    sfxFree(clicks[i]);
    clicks[i] = NULL;
  }
  loaded = uncovering = false;
}

static void drawUpTo(float ms, bool reverse)
{
  for (int i = 0; i < count; i++)
  {
    bool shown = reverse ? stickers[i].timing * 0.6f >= ms : stickers[i].timing <= ms;
    if (!shown) continue;
    const AtlasFrame *fr = &atlas.frames[atlas.anims[stickers[i].anim].frames[0]];
    // StickerSubState: (x, y) is the sticker's top-left corner and it turns around its centre.
    C2D_DrawImageAtRotated(fr->image, stickers[i].x + fr->sub.width / 2.0f, stickers[i].y + fr->sub.height / 2.0f, 0.95f, stickers[i].angle,
                           NULL, 1.0f, 1.0f);
  }
}

void stickersCover(void (*drawUnder)(void))
{
  load();
  u64 start = svcGetSystemTick();
  int shown = 0;
  while (aptMainLoop())
  {
    float ms = (svcGetSystemTick() - start) / (float)CPU_TICKS_PER_MSEC;
    while (shown < count && stickers[shown].timing <= ms)
    {
      if (shown % 3 == 0) sfxPlay(clicks[rand() % 5], 0.5f);
      shown++;
    }
    C2D_TextBufClear(textBuf);
    C3D_FrameBegin(C3D_FRAME_SYNCDRAW);
    drawUnder();
    C2D_SceneBegin(top);
    drawUpTo(ms, false);
    C3D_FrameEnd(0);
    if (ms > 1000) break;
  }
}

void stickersUncoverStart(void)
{
  if (!loaded) return;
  uncovering = true;
  uncoverMs = 0;
}

void stickersDrawUncover(float dt)
{
  // Freed at the start of the frame after the last one that drew them: the GPU draws a frame after
  // C3D_FrameEnd, so freeing the textures in the frame that uses them would make it read freed memory.
  if (freeNextFrame)
  {
    freeNextFrame = false;
    unload();
    return;
  }
  if (!uncovering) return;
  uncoverMs += dt;
  if (uncoverMs > 700)
  {
    uncovering = false;
    freeNextFrame = true;
    return;
  }
  C2D_SceneBegin(top);
  drawUpTo(uncoverMs, true);
}

bool stickersActive(void)
{
  return loaded;
}

void stickersRelease(void)
{
  freeNextFrame = false;
  if (loaded) unload(); // callers make sure the GPU is idle (gpuIdle)
}
