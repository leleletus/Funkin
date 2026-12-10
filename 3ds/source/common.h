#pragma once
#include <3ds.h>
#include <citro2d.h>

#include "atlas.h"
#include "audio.h"

// Writable files (log, scores, settings, autotest, captures) always go to the SD card. The game's data is read from
// there too, except in the installable version (.cia, built with ROMFS_DATA), which carries it in its RomFS.
// Options > Performance test: set by the menu, run by main.c (every song in botplay, a SUITE line per song in log.txt).
extern bool perfTestRequested;
extern char perfTestSummary[128];

#define WDATA "sdmc:/3ds/funkin3ds"
#ifdef ROMFS_DATA
#define DATA "romfs:"
#else
#define DATA WDATA
#endif
#define TOP_W 400
#define TOP_H 240
#define BOT_W 320
#define BOT_H 240
#define MAX_SONGS 96
#define MAX_WEEKS 16
#define MAX_WEEK_SONGS 8

typedef enum
{
  SCENE_TITLE,
  SCENE_MAINMENU,
  SCENE_STORY,
  SCENE_FREEPLAY,
  SCENE_CREDITS,
  SCENE_OPTIONS,
  SCENE_CHARSELECT,
  SCENE_PLAY,
  SCENE_RESULTS,
  SCENE_QUIT,
} Scene;

#define MAX_DIFFS 6
typedef struct
{
  char id[40], name[48], player[24], opponent[24], gf[24], stage[32];
  char variation[16], base[32]; // "default", "erect", "pico"...; base: the song's id without the variation
  char noteStyle[16];           // "funkin", "pixel"
  char artist[40];             // metadata's artist (the results screen's "<song> by <artist>")
  float bpm;                    // the first BPM (Freeplay's capsule)
  u8 rating[MAX_DIFFS];         // playData.ratings per difficulty, in the order of diffs (Freeplay's big number)
  int diffCount;
  char diffs[MAX_DIFFS][12];
} SongInfo;

typedef struct
{
  char id[24], name[48];
  u32 color;
  int songCount;
  char songs[MAX_WEEK_SONGS][32];
  int propCount;
  s16 propX[3], propY[3];
} WeekInfo;

typedef struct
{
  int score, misses, sick, good, bad, shit, maxCombo, totalNotes;
  bool cleared, pico;
  char title[96], diff[16]; // "<song> by <artist>" (or the week in Story Mode) and the difficulty, for the results screen
} ResultData;

extern C3D_RenderTarget *top, *bottom;
extern C2D_TextBuf textBuf;
extern SongInfo songs[MAX_SONGS];
extern int songCount;
extern WeekInfo weeks[MAX_WEEKS];
extern int weekCount;
extern int diffSel;          // story mode: easy, normal, hard
extern char playDiff[16];    // difficulty of the song being played
extern Sfx *sfxScroll, *sfxConfirm, *sfxCancel, *sfxMiss[3], *sfxIntro[4], *sfxIntroPixel[4], *sfxFav, *sfxUnfav;
extern bool botplay;

const char *diffName(int d);
int findSong(const char *id);
void text(const char *s, float x, float y, float size, u32 color, u32 flags);
float textWidth(const char *s, float size);

// The game's own fonts (fonts.atl, convert_assets.py bake_fonts), at the game's size x 0.3125 for scale 1:
//   FONT_BOLD     AtlasText BOLD: menus, the title's lines and prompt (upper case, letters wobble at 24 fps)
//   FONT_DEFAULT  AtlasText DEFAULT
//   FONT_VCR      vcr.ttf 32 px with a black outline (score, pause, story tracks)
//   FONT_CAPSULE  5by7.ttf 32 px with a blue glow (Freeplay capsules)
//   FONT_RESULTS  ResultState's song name lettering
//   FONT_SCROLL   5by7.ttf 48 px, plain (Freeplay's scrolling texts, tinted by color)
// x, y is the top-left of the line (or its top-centre / top-right with C2D_AlignCenter / C2D_AlignRight); color
// tints the white letters (0xFFFFFFFF keeps them as they are), alpha fades them.
typedef enum { FONT_BOLD, FONT_DEFAULT, FONT_VCR, FONT_CAPSULE, FONT_RESULTS, FONT_SCROLL, FONT_COUNT } Font;
void fontsInit(void);
float fontWidth(Font font, const char *s, float scale);
float fontHeight(Font font, float scale);
// Images drawn between these two are multiplied by their tint colour (FlxSprite.color); `prime` is any image of the
// same kind, drawn invisible to set citro2d up. Between them, draw images only.
void tintMultBegin(C2D_Image prime);
void tintMultEnd(void);
void fontDraw(Font font, const char *s, float x, float y, float depth, float scale, u32 color, float alpha, u32 flags);
// One line with extra space between letters (FlxBitmapText.letterSpacing, in the font's own pixels x scale) and turned
// by angle degrees around its start (x, y: the line's top-left before turning).
void fontDrawTurned(Font font, const char *s, float x, float y, float depth, float scale, float spacing, float angle, float alpha);
float fontWidthSpaced(Font font, const char *s, float scale, float spacing);
u32 linearFreeKB(void);
// Waits until the GPU has finished drawing: call before freeing textures outside the drawing of a frame.
void gpuIdle(void);
void logLine(const char *fmt, ...);

// Best scores, kept in sdmc:/3ds/funkin3ds/scores.txt.
int scoreGet(const char *id, const char *diff);
void scoreSubmit(const char *id, const char *diff, int score, int clear); // keeps the best of each
int scoreClear(const char *id, const char *diff);                         // best clear percentage (Freeplay)
// Freeplay favourites (the heart), kept in sdmc:/3ds/funkin3ds/favorites.txt, one song id per line.
bool favGet(const char *id);
void favToggle(const char *id); // returns nothing; the list is saved at once

// A sprite animation from an atlas.
typedef struct
{
  const Atlas *atlas;
  int anim;
  float ms;
} Anim;

void animSet(Anim *a, const Atlas *atlas, const char *name);
void animRestart(Anim *a);
void animUpdate(Anim *a, float dt);
bool animDone(const Anim *a);
void animDraw(const Anim *a, float x, float y, float depth, float alpha);

// Story mode playlist (empty for freeplay).
extern int storyWeek, storySong;
extern ResultData storyTotal;
extern ResultData lastResult;
extern int playSong;

// Preferences, kept in sdmc:/3ds/funkin3ds/settings.txt.
typedef struct
{
  bool downscroll, ghostTapping;
  int noteOffset; // ms, positive = notes later
  int character;  // freeplay character: 0 Boyfriend, 1 Pico
  bool perfInfo;  // bottom screen while playing: performance readout instead of the player view
} Settings;
extern Settings settings;
void settingsLoad(void);
void settingsSave(void);
bool songIsPico(const SongInfo *s);
