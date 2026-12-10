#pragma once
#include <citro2d.h>

// A texture atlas written by tools/convert_assets.py: frames on one or more texture pages, plus named animations.

typedef struct
{
  C2D_Image image;
  Tex3DS_SubTexture sub;
  s16 left, top; // where the frame's top-left corner sits, relative to the animation origin
} AtlasFrame;

typedef struct
{
  char name[24];
  u16 count;
  u8 fps;
  u8 loop;
  s16 offX, offY;
  u16 *frames;
} AtlasAnim;

typedef struct
{
  C3D_Tex *pages;
  u16 pageCount, frameCount, animCount;
  AtlasFrame *frames;
  AtlasAnim *anims;
  s16 originX, originY, camX, camY; // character atlases: feet position and camera offset
  u16 singQuarterSteps, danceQuarterBeats;
  float drawScale; // art stored smaller than it is drawn (pixel art)
  s16 goffX, goffY, frameH; // characters: global offsets (not scaled by the stage's scale) and the frame's height
  bool pixel;      // nearest-neighbour filtering
  u32 textureBytes;
} Atlas;

// Darkness (0-1) applied to atlasDrawFrameScaled / atlasDrawFrameXY: stage scripts that darken the scene.
extern float atlasShade;

bool atlasLoad(Atlas *a, const char *dir, const char *name);
void atlasFree(Atlas *a);
int atlasFind(const Atlas *a, const char *anim);
void atlasDrawFrame(const Atlas *a, int frame, float x, float y, float depth, float alpha);
// Draws frame `frame` stretched to (w, h) from its top-left corner.
void atlasDrawStretched(const Atlas *a, int frame, float x, float y, float w, float h, float depth, float alpha);
void atlasDrawFrameScaled(const Atlas *a, int frame, float x, float y, float depth, float alpha, float scale);
// Position and size of an animation's first frame (relative to its origin).
bool atlasAnimBounds(const Atlas *a, int anim, float *left, float *top, float *w, float *h);
void atlasDrawFrameXY(const Atlas *a, int frame, float x, float y, float depth, float sx, float sy);
// Like atlasDrawFrameXY with opacity; a negative sx mirrors the frame inside the same box (x stays its left edge).
void atlasDrawFrameEx(const Atlas *a, int frame, float x, float y, float depth, float sx, float sy, float alpha);
