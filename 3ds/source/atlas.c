#include "atlas.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

static bool readAll(FILE *f, void *dst, size_t n)
{
  return fread(dst, 1, n, f) == n;
}

bool atlasLoad(Atlas *a, const char *dir, const char *name)
{
  memset(a, 0, sizeof(*a));
  char path[256];
  snprintf(path, sizeof(path), "%s/%s.atl", dir, name);
  FILE *f = fopen(path, "rb");
  if (!f) return false;

  char magic[4];
  u16 counts[3];
  s16 meta[4];
  u16 timing[2], extra[2];
  s16 more[3] = {0, 0, 0}; // FAT3: global offsets x, y and the frame's height (characters)
  bool ok = readAll(f, magic, 4) && (memcmp(magic, "FAT2", 4) == 0 || memcmp(magic, "FAT3", 4) == 0) && readAll(f, counts, sizeof(counts)) &&
            readAll(f, meta, sizeof(meta)) && readAll(f, timing, sizeof(timing)) && readAll(f, extra, sizeof(extra)) &&
            (magic[3] != '3' || readAll(f, more, sizeof(more)));
  if (!ok)
  {
    fclose(f);
    return false;
  }
  a->pageCount = counts[0];
  a->frameCount = counts[1];
  a->animCount = counts[2];
  a->originX = meta[0];
  a->originY = meta[1];
  a->camX = meta[2];
  a->camY = meta[3];
  a->singQuarterSteps = timing[0];
  a->danceQuarterBeats = timing[1];
  a->drawScale = extra[0] ? extra[0] / 1000.0f : 1.0f;
  a->pixel = extra[1] & 1;
  a->goffX = more[0];
  a->goffY = more[1];
  a->frameH = more[2];

  u16 (*sizes)[2] = malloc(sizeof(u16[2]) * a->pageCount);
  ok = readAll(f, sizes, sizeof(u16[2]) * a->pageCount);

  a->pages = calloc(a->pageCount, sizeof(C3D_Tex));
  for (int p = 0; ok && p < a->pageCount; p++)
  {
    snprintf(path, sizeof(path), "%s/%s.%d.t3x", dir, name, p);
    FILE *tf = fopen(path, "rb");
    Tex3DS_Texture t3x = tf ? Tex3DS_TextureImportStdio(tf, &a->pages[p], NULL, false) : NULL;
    if (tf) fclose(tf);
    if (!t3x)
    {
      ok = false;
      break;
    }
    Tex3DS_TextureFree(t3x);
    C3D_TexSetFilter(&a->pages[p], a->pixel ? GPU_NEAREST : GPU_LINEAR, a->pixel ? GPU_NEAREST : GPU_LINEAR);
    a->textureBytes += a->pages[p].size;
  }

  a->frames = calloc(a->frameCount, sizeof(AtlasFrame));
  for (int i = 0; ok && i < a->frameCount; i++)
  {
    struct __attribute__((packed))
    {
      u8 page, pad;
      u16 x, y, w, h;
      s16 left, top;
    } rec;
    if (!readAll(f, &rec, sizeof(rec)))
    {
      ok = false;
      break;
    }
    AtlasFrame *fr = &a->frames[i];
    float pw = sizes[rec.page][0], ph = sizes[rec.page][1];
    fr->sub.width = rec.w;
    fr->sub.height = rec.h;
    fr->sub.left = rec.x / pw;
    fr->sub.right = (rec.x + rec.w) / pw;
    fr->sub.top = 1.0f - rec.y / ph;
    fr->sub.bottom = 1.0f - (rec.y + rec.h) / ph;
    fr->image.tex = &a->pages[rec.page];
    fr->image.subtex = &fr->sub;
    fr->left = rec.left;
    fr->top = rec.top;
  }

  a->anims = calloc(a->animCount, sizeof(AtlasAnim));
  for (int i = 0; ok && i < a->animCount; i++)
  {
    AtlasAnim *an = &a->anims[i];
    struct __attribute__((packed))
    {
      u16 count;
      u8 fps, loop;
      s16 offX, offY;
    } rec;
    if (!readAll(f, an->name, 24) || !readAll(f, &rec, sizeof(rec)))
    {
      ok = false;
      break;
    }
    an->name[23] = 0;
    an->count = rec.count;
    an->fps = rec.fps ? rec.fps : 24;
    an->loop = rec.loop;
    an->offX = rec.offX;
    an->offY = rec.offY;
    an->frames = malloc(sizeof(u16) * an->count);
    ok = readAll(f, an->frames, sizeof(u16) * an->count);
  }
  free(sizes);
  fclose(f);
  if (!ok) atlasFree(a);
  return ok;
}

void atlasFree(Atlas *a)
{
  for (int p = 0; a->pages && p < a->pageCount; p++)
    if (a->pages[p].data) C3D_TexDelete(&a->pages[p]);
  for (int i = 0; a->anims && i < a->animCount; i++)
    free(a->anims[i].frames);
  free(a->pages);
  free(a->frames);
  free(a->anims);
  memset(a, 0, sizeof(*a));
}

int atlasFind(const Atlas *a, const char *anim)
{
  for (int i = 0; i < a->animCount; i++)
    if (strcmp(a->anims[i].name, anim) == 0) return i;
  return -1;
}

void atlasDrawFrame(const Atlas *a, int frame, float x, float y, float depth, float alpha)
{
  if (frame < 0 || frame >= a->frameCount) return;
  const AtlasFrame *fr = &a->frames[frame];
  if (alpha >= 1.0f)
  {
    C2D_DrawImageAt(fr->image, x + fr->left, y + fr->top, depth, NULL, 1.0f, 1.0f);
    return;
  }
  C2D_ImageTint tint;
  C2D_AlphaImageTint(&tint, alpha);
  C2D_DrawImageAt(fr->image, x + fr->left, y + fr->top, depth, &tint, 1.0f, 1.0f);
}

void atlasDrawStretched(const Atlas *a, int frame, float x, float y, float w, float h, float depth, float alpha)
{
  if (frame < 0 || frame >= a->frameCount || h <= 0) return;
  const AtlasFrame *fr = &a->frames[frame];
  C2D_ImageTint tint;
  C2D_AlphaImageTint(&tint, alpha);
  C2D_DrawImageAt(fr->image, x, y, depth, alpha < 1.0f ? &tint : NULL, w / fr->sub.width, h / fr->sub.height);
}

float atlasShade;

// Tint for the darkness and alpha, or NULL when neither applies.
static const C2D_ImageTint *shadeTint(C2D_ImageTint *tint, float alpha)
{
  if (atlasShade <= 0.0f && alpha >= 1.0f) return NULL;
  C2D_PlainImageTint(tint, C2D_Color32f(0, 0, 0, alpha), atlasShade);
  return tint;
}

void atlasDrawFrameScaled(const Atlas *a, int frame, float x, float y, float depth, float alpha, float scale)
{
  if (frame < 0 || frame >= a->frameCount) return;
  const AtlasFrame *fr = &a->frames[frame];
  C2D_ImageTint tint;
  C2D_DrawImageAt(fr->image, x + fr->left * scale, y + fr->top * scale, depth, shadeTint(&tint, alpha), scale, scale);
}

bool atlasAnimBounds(const Atlas *a, int anim, float *left, float *top, float *w, float *h)
{
  if (anim < 0 || anim >= a->animCount || !a->anims[anim].count) return false;
  const AtlasFrame *fr = &a->frames[a->anims[anim].frames[0]];
  *left = fr->left;
  *top = fr->top;
  *w = fr->sub.width;
  *h = fr->sub.height;
  return true;
}

void atlasDrawFrameXY(const Atlas *a, int frame, float x, float y, float depth, float sx, float sy)
{
  if (frame < 0 || frame >= a->frameCount) return;
  const AtlasFrame *fr = &a->frames[frame];
  C2D_ImageTint tint;
  C2D_DrawImageAt(fr->image, x + fr->left * sx, y + fr->top * sy, depth, shadeTint(&tint, 1.0f), sx, sy);
}

void atlasDrawFrameEx(const Atlas *a, int frame, float x, float y, float depth, float sx, float sy, float alpha)
{
  if (frame < 0 || frame >= a->frameCount) return;
  const AtlasFrame *fr = &a->frames[frame];
  C2D_ImageTint tint;
  // citro2d draws a negatively scaled image towards +x from the given point, mirrored: the same box needs no shift.
  float left = sx < 0 ? x - fr->left * sx : x + fr->left * sx;
  C2D_DrawImageAt(fr->image, left, y + fr->top * sy, depth, shadeTint(&tint, alpha), sx, sy);
}
