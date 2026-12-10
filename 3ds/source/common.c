#include "common.h"

#include <math.h>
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
Sfx *sfxScroll, *sfxConfirm, *sfxCancel, *sfxMiss[3], *sfxIntro[4], *sfxIntroPixel[4], *sfxFav, *sfxUnfav;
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
  int score, clear; // best score and best clear percentage (Save's song scores: score and accuracy)
} scores[MAX_SCORES];
static int scoreCount = -1;

static void scoresLoad(void)
{
  scoreCount = 0;
  FILE *f = fopen(WDATA "/scores.txt", "r");
  if (!f) return;
  char line[96];
  // "<song> <difficulty> <score> [<clear %>]" (older files have no percentage)
  while (scoreCount < MAX_SCORES && fgets(line, sizeof(line), f))
  {
    scores[scoreCount].clear = 0;
    if (sscanf(line, "%39s %15s %d %d", scores[scoreCount].id, scores[scoreCount].diff, &scores[scoreCount].score, &scores[scoreCount].clear) >= 3)
      scoreCount++;
  }
  fclose(f);
}

int scoreGet(const char *id, const char *diff)
{
  if (scoreCount < 0) scoresLoad();
  for (int i = 0; i < scoreCount; i++)
    if (strcmp(scores[i].diff, diff) == 0 && strcmp(scores[i].id, id) == 0) return scores[i].score;
  return 0;
}

int scoreClear(const char *id, const char *diff)
{
  if (scoreCount < 0) scoresLoad();
  for (int i = 0; i < scoreCount; i++)
    if (strcmp(scores[i].diff, diff) == 0 && strcmp(scores[i].id, id) == 0) return scores[i].clear;
  return 0;
}

void scoreSubmit(const char *id, const char *diff, int score, int clear)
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
    scores[i].clear = 0;
    scoreCount++;
  }
  if (score <= scores[i].score && clear <= scores[i].clear) return;
  if (score > scores[i].score) scores[i].score = score;
  if (clear > scores[i].clear) scores[i].clear = clear;
  FILE *f = fopen(WDATA "/scores.txt", "w");
  if (!f) return;
  for (int k = 0; k < scoreCount; k++)
    fprintf(f, "%s %s %d %d\n", scores[k].id, scores[k].diff, scores[k].score, scores[k].clear);
  fclose(f);
}

// ------------------------------------------------------------------ favourites

#define MAX_FAVS 256
static char favs[MAX_FAVS][40];
static int favCount = -1;

static void favsLoad(void)
{
  favCount = 0;
  FILE *f = fopen(WDATA "/favorites.txt", "r");
  if (!f) return;
  char line[64];
  while (favCount < MAX_FAVS && fgets(line, sizeof(line), f))
    if (sscanf(line, "%39s", favs[favCount]) == 1) favCount++;
  fclose(f);
}

bool favGet(const char *id)
{
  if (favCount < 0) favsLoad();
  for (int i = 0; i < favCount; i++)
    if (strcmp(favs[i], id) == 0) return true;
  return false;
}

void favToggle(const char *id)
{
  if (favCount < 0) favsLoad();
  int i = 0;
  while (i < favCount && strcmp(favs[i], id) != 0)
    i++;
  if (i < favCount)
    memmove(favs[i], favs[i + 1], (size_t)(favCount-- - i - 1) * sizeof(favs[0]));
  else if (favCount < MAX_FAVS)
    snprintf(favs[favCount++], sizeof(favs[0]), "%s", id);
  FILE *f = fopen(WDATA "/favorites.txt", "w");
  if (!f) return;
  for (int k = 0; k < favCount; k++)
    fprintf(f, "%s\n", favs[k]);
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

// ------------------------------------------------------------------ the game's fonts

static Atlas fontAtlas;
static s16 fontGlyph[FONT_COUNT][128]; // atlas animation per character, -1: none
static float fontSpace[FONT_COUNT], fontLine[FONT_COUNT];
static const char FONT_PREFIX[FONT_COUNT] = {'b', 'd', 'v', 'c', 'r', 'f'};

void fontsInit(void)
{
  if (!atlasLoad(&fontAtlas, DATA "/gfx", "fonts")) return;
  for (int f = 0; f < FONT_COUNT; f++)
  {
    char name[8];
    for (int c = 0; c < 128; c++)
    {
      snprintf(name, sizeof(name), "%c%d", FONT_PREFIX[f], c);
      fontGlyph[f][c] = c > 32 ? atlasFind(&fontAtlas, name) : -1;
    }
    snprintf(name, sizeof(name), "%c_", FONT_PREFIX[f]);
    int sp = atlasFind(&fontAtlas, name);
    fontSpace[f] = sp >= 0 ? fontAtlas.anims[sp].offX : 8;
    fontLine[f] = sp >= 0 ? fontAtlas.anims[sp].offY : 12;
  }
}

// AtlasText BOLD only has capital letters (its caseAllowed is Upper).
static int fontChar(Font font, char ch)
{
  int c = (unsigned char)ch;
  if (font == FONT_BOLD && c >= 'a' && c <= 'z') c -= 32;
  if (c >= 128 || fontGlyph[font][c] < 0)
  {
    // A missing letter takes the other case (the results lettering has no lower case "i"... and so on).
    if (c >= 'a' && c <= 'z' && fontGlyph[font][c - 32] >= 0) c -= 32;
    else if (c >= 'A' && c <= 'Z' && fontGlyph[font][c + 32] >= 0) c += 32;
  }
  return c < 128 ? c : '?';
}

float fontHeight(Font font, float scale)
{
  return fontLine[font] * scale;
}

static float fontLineWidth(Font font, const char *s, float scale)
{
  float w = 0;
  for (; *s && *s != '\n'; s++)
  {
    int c = fontChar(font, *s);
    int a = fontGlyph[font][c];
    w += (a >= 0 ? fontAtlas.anims[a].offX : fontSpace[font]) * scale;
  }
  return w;
}

float fontWidth(Font font, const char *s, float scale)
{
  float w = 0;
  while (*s)
  {
    float lw = fontLineWidth(font, s, scale);
    if (lw > w) w = lw;
    while (*s && *s != '\n') s++;
    if (*s) s++;
  }
  return w;
}

void tintMultBegin(C2D_Image prime)
{
  // citro2d's C2D_TintMult is texenv 0 = texture * vertex colour, then texenv 1 = mix(texture, texenv 0, blend) with
  // the blend from its procedural texture, which reads 0 here (neither C2D_TintSolid nor C2D_TintMult tinted anything,
  // checked in Azahar). So: let citro2d program the Mult stages with an invisible image of the same kind, then make
  // texenv 1 keep texenv 0. The images drawn until tintMultEnd() keep this mode, so citro2d does not reprogram it.
  C2D_Flush();
  C2D_SetTintMode(C2D_TintMult);
  C2D_ImageTint none;
  C2D_PlainImageTint(&none, C2D_Color32(0, 0, 0, 0), 1.0f);
  C2D_DrawImageAt(prime, -64, -64, 0, &none, 0.01f, 0.01f);
  C2D_Flush();
  C3D_TexEnvInit(C3D_GetTexEnv(1)); // passes the previous stage through
}

void tintMultEnd(void)
{
  C2D_Flush();
  C2D_SetTintMode(C2D_TintSolid);
  C2D_Prepare(); // citro2d reprograms its whole state at the next draw
}

void fontDraw(Font font, const char *s, float x, float y, float depth, float scale, u32 color, float alpha, u32 flags)
{
  if (!fontAtlas.frameCount || alpha <= 0) return;
  // Every letter of a wobbling font shows the same frame (AtlasText plays them all at 24 fps).
  int tick = (int)(osGetTime() * 24 / 1000);
  C2D_ImageTint tint;
  bool white = (color & 0xFFFFFF) == 0xFFFFFF;
  C2D_PlainImageTint(&tint, (color & 0x00FFFFFF) | ((u32)(alpha * 255) << 24), white ? 0.0f : 1.0f);
  // Coloured text multiplies the white letters by the colour (FlxText.color); outlines stay dark. The tint mode is
  // read when citro2d draws its batch, so the batch is flushed around the change (else the mode set back at the end
  // applied to these letters too and coloured text came out white).
  bool primed = false;
  float lineY = y;
  while (*s)
  {
    float w = fontLineWidth(font, s, scale);
    float cx = (flags & C2D_AlignCenter) ? x - w / 2 : (flags & C2D_AlignRight) ? x - w : x;
    for (; *s && *s != '\n'; s++)
    {
      int a = fontGlyph[font][fontChar(font, *s)];
      if (a < 0)
      {
        cx += fontSpace[font] * scale;
        continue;
      }
      const AtlasAnim *an = &fontAtlas.anims[a];
      if (an->count)
      {
        const AtlasFrame *fr = &fontAtlas.frames[an->frames[tick % an->count]];
        if (!white && !primed)
        {
          tintMultBegin(fr->image);
          primed = true;
        }
        C2D_DrawImageAt(fr->image, cx + fr->left * scale, lineY + (an->offY + fr->top) * scale, depth, &tint, scale, scale);
      }
      cx += an->offX * scale;
    }
    if (*s) s++;
    lineY += fontLine[font] * scale;
  }
  if (primed) tintMultEnd();
}

float fontWidthSpaced(Font font, const char *s, float scale, float spacing)
{
  float w = 0;
  for (; *s && *s != '\n'; s++)
  {
    int a = fontGlyph[font][fontChar(font, *s)];
    w += ((a >= 0 ? fontAtlas.anims[a].offX : fontSpace[font]) + spacing) * scale;
  }
  return w;
}

void fontDrawTurned(Font font, const char *s, float x, float y, float depth, float scale, float spacing, float angle, float alpha)
{
  if (!fontAtlas.frameCount || alpha <= 0) return;
  float rad = angle * (float)M_PI / 180, c = cosf(rad), sn = sinf(rad), pen = 0;
  C2D_ImageTint tint;
  C2D_AlphaImageTint(&tint, alpha);
  int tick = (int)(osGetTime() * 24 / 1000);
  for (; *s && *s != '\n'; s++)
  {
    int a = fontGlyph[font][fontChar(font, *s)];
    if (a < 0)
    {
      pen += (fontSpace[font] + spacing) * scale;
      continue;
    }
    const AtlasAnim *an = &fontAtlas.anims[a];
    if (an->count)
    {
      const AtlasFrame *fr = &fontAtlas.frames[an->frames[tick % an->count]];
      // The letter's centre in the line, turned around the line's start.
      float lx = pen + (fr->left + fr->sub.width / 2.0f) * scale, ly = (an->offY + fr->top + fr->sub.height / 2.0f) * scale;
      C2D_DrawImageAtRotated(fr->image, x + lx * c - ly * sn, y + lx * sn + ly * c, depth, rad, &tint, scale, scale);
    }
    pen += (an->offX + spacing) * scale;
  }
}
