#include "dialogue.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define MAX_LINES 24

typedef struct
{
  char speaker[24], speakerAnim[16], box[16], boxAnim[16], text[200];
  bool left;
  u32 color;
} Line;

static Atlas atlas;
static Line lines[MAX_LINES];
static int lineCount, current;
static bool active;
static u32 backdrop;
static float lineMs, typed, fadeMs;
static Anim boxAnim, speakerAnim;
static Sfx *typeSfx, *clickSfx;
static int lastTyped;

static u32 parseColor(const char *hex, bool argb)
{
  unsigned v = 0;
  sscanf(hex + (hex[0] == '#'), "%x", &v);
  if (argb) return C2D_Color32((v >> 16) & 0xFF, (v >> 8) & 0xFF, v & 0xFF, (v >> 24) & 0xFF);
  return C2D_Color32((v >> 16) & 0xFF, (v >> 8) & 0xFF, v & 0xFF, 0xFF);
}

static void startLine(int i)
{
  current = i;
  lineMs = typed = 0;
  lastTyped = 0;
  Line *l = &lines[i];
  char name[64];
  snprintf(name, sizeof(name), "box-%s-%s", l->box, l->boxAnim);
  if (atlasFind(&atlas, name) < 0) snprintf(name, sizeof(name), "box-%s-speaking", l->box);
  animSet(&boxAnim, &atlas, name);
  snprintf(name, sizeof(name), "sp-%s-%s", l->speaker, l->speakerAnim);
  if (atlasFind(&atlas, name) < 0) snprintf(name, sizeof(name), "sp-%s-talk", l->speaker);
  animSet(&speakerAnim, &atlas, name);
}

bool dialogueStart(const char *id)
{
  dialogueStop();
  char path[96];
  snprintf(path, sizeof(path), DATA "/gfx/dialogue-%s.txt", id);
  FILE *f = fopen(path, "r");
  if (!f) return false;
  char line[400], music[32] = "";
  lineCount = 0;
  backdrop = 0;
  if (fgets(line, sizeof(line), f))
  {
    char color[16] = "";
    sscanf(line, "%15[^|]|%31[^\r\n]", color, music);
    backdrop = parseColor(color, true);
  }
  while (lineCount < MAX_LINES && fgets(line, sizeof(line), f))
  {
    line[strcspn(line, "\r\n")] = 0;
    Line *l = &lines[lineCount];
    char side[4], color[16];
    if (sscanf(line, "%23[^|]|%15[^|]|%15[^|]|%15[^|]|%3[^|]|%15[^|]|%199[^\n]", l->speaker, l->speakerAnim, l->box, l->boxAnim, side, color, l->text) == 7)
    {
      l->left = side[0] == 'L';
      l->color = parseColor(color, false);
      lineCount++;
    }
  }
  fclose(f);
  snprintf(path, sizeof(path), "dialogue-%s", id);
  if (!lineCount || !atlasLoad(&atlas, DATA "/gfx", path)) return false;
  typeSfx = sfxLoad(DATA "/sfx/pixelText.pcm");
  clickSfx = sfxLoad(DATA "/sfx/clickText.pcm");
  if (music[0])
  {
    snprintf(path, sizeof(path), DATA "/music/%s.ogg", music);
    if (audioOpen(0, path))
    {
      audioSetLoop(0, true);
      audioPlay();
    }
  }
  active = true;
  fadeMs = 0;
  startLine(0);
  logLine("dialogue %s: %d lines, %luKB, linearFree=%luKB", id, lineCount, (unsigned long)(atlas.textureBytes / 1024), (unsigned long)linearFreeKB());
  return true;
}

void dialogueStop(void)
{
  if (!active) return;
  audioClose(0);
  atlasFree(&atlas);
  sfxFree(typeSfx);
  sfxFree(clickSfx);
  typeSfx = clickSfx = NULL;
  active = false;
}

bool dialogueUpdate(float dt, u32 down)
{
  if (!active) return false;
  fadeMs += dt;
  lineMs += dt;
  animUpdate(&boxAnim, dt);
  animUpdate(&speakerAnim, dt);
  int length = strlen(lines[current].text);
  if (lineMs > 300) typed += dt / 40.0f; // one letter every 40 ms, after the box has appeared
  if (typed > length) typed = length;
  if ((int)typed / 2 > lastTyped)
  {
    lastTyped = (int)typed / 2;
    sfxPlay(typeSfx, 0.4f);
  }
  if (down & (KEY_B | KEY_START))
  {
    dialogueStop();
    return false;
  }
  if (down & KEY_A)
  {
    if (typed < length)
      typed = length; // A first shows the whole line
    else
    {
      sfxPlay(clickSfx, 0.6f);
      if (current + 1 >= lineCount)
      {
        dialogueStop();
        return false;
      }
      startLine(current + 1);
    }
  }
  return true;
}

void dialogueDraw(void)
{
  if (!active) return;
  C2D_SceneBegin(top);
  float a = fadeMs < 600 ? fadeMs / 600 : 1;
  u32 bd = backdrop;
  u8 alpha = (bd >> 24) & 0xFF;
  C2D_DrawRectSolid(0, 0, 0.8f, TOP_W, TOP_H, (bd & 0x00FFFFFF) | ((u32)(alpha * a) << 24));
  float k = atlas.drawScale;
  Line *l = &lines[current];
  // Layout from the box at rest (its "idle" frame: the appear animation starts at another size): centred at the
  // bottom of the screen; every box animation is drawn from the same origin.
  char ref[48];
  snprintf(ref, sizeof(ref), "box-%s-idle", l->box);
  int refAnim = atlasFind(&atlas, ref);
  if (refAnim < 0) refAnim = boxAnim.anim;
  float bl, bt, bw, bh;
  if (!atlasAnimBounds(&atlas, refAnim, &bl, &bt, &bw, &bh)) return;
  float boxX = TOP_W / 2 - (bl + bw / 2) * k, boxY = TOP_H - 4 - (bt + bh) * k;
  float boxTop = boxY + bt * k, boxLeft = boxX + bl * k;
  // The speaker above the box, on its side.
  float sl, st, sw, sh;
  if (speakerAnim.anim >= 0 && atlasAnimBounds(&atlas, speakerAnim.anim, &sl, &st, &sw, &sh))
  {
    const AtlasAnim *an = &atlas.anims[speakerAnim.anim];
    int f = (int)(speakerAnim.ms * an->fps / 1000.0f);
    f = f < an->count ? f : an->count - 1;
    // Portraits stand on the box's top edge, on the speaker's side.
    float cx = l->left ? TOP_W * 0.30f : TOP_W * 0.70f;
    atlasDrawFrameScaled(&atlas, an->frames[f], cx - (sl + sw / 2) * k, boxTop + 14 - (st + sh) * k, 0.82f, 1.0f, k);
  }
  {
    const AtlasAnim *an = &atlas.anims[boxAnim.anim];
    int f = (int)(boxAnim.ms * an->fps / 1000.0f);
    f = an->loop ? f % an->count : (f < an->count ? f : an->count - 1);
    atlasDrawFrameScaled(&atlas, an->frames[f], boxX, boxY, 0.84f, 1.0f, k);
  }
  char shown[200];
  snprintf(shown, sizeof(shown), "%.*s", (int)typed, l->text);
  C2D_Text t;
  C2D_TextParse(&t, textBuf, shown);
  C2D_TextOptimize(&t);
  C2D_DrawText(&t, C2D_WithColor | C2D_WordWrap, boxLeft + bw * k * 0.08f, boxTop + bh * k * 0.22f, 0.86f, 0.55f, 0.55f, l->color, bw * k * 0.82f);
}
