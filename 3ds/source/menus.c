// Menus: title, main menu, story mode, freeplay, credits and results, reduced from the game's own screens. Each
// screen loads its atlas when it is entered and frees it when it is left, so only one menu's art is in memory.
#include "menus.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define MENU_BPM 102.0f // freakyMenu

static const u32 WHITE = 0xFFFFFFFF;
static u32 rgba(int r, int g, int b, int a)
{
  return C2D_Color32(r, g, b, a);
}

static Atlas art, art2;
static bool musicOn;
static float menuMs, confirmMs = -1;
static int lastMenuBeat = -1;
static Scene pendingScene;

static void menuMusic(void)
{
  if (musicOn) return;
  if (audioOpen(0, DATA "/music/freakyMenu.ogg"))
  {
    audioSetLoop(0, true);
    audioPlay();
    musicOn = true;
  }
}

void menusStopMusic(void)
{
  audioClose(0);
  musicOn = false;
}

static float menuBeat(void)
{
  return (float)audioPositionMs() * MENU_BPM / 60000.0f;
}

static bool newBeat(void)
{
  int b = (int)menuBeat();
  if (b == lastMenuBeat) return false;
  lastMenuBeat = b;
  return true;
}

static void freeArt(void)
{
  atlasFree(&art);
  atlasFree(&art2);
}

static void startConfirm(Scene next)
{
  sfxPlay(sfxConfirm, 0.7f);
  confirmMs = 0;
  pendingScene = next;
}

// Returns the pending scene once the confirm animation has played.
static Scene confirmTick(float dt, Scene self, float lengthMs)
{
  if (confirmMs < 0) return self;
  confirmMs += dt;
  if (confirmMs < lengthMs) return self;
  confirmMs = -1;
  return pendingScene;
}

static void drawBottomHint(const char *hint)
{
  text(hint, BOT_W / 2, 222, 0.42f, rgba(200, 190, 230, 255), C2D_AlignCenter);
}

// ------------------------------------------------------------------ title

static Anim logo, gfDance, press;
static bool gfRight;

static void titleEnter(void)
{
  atlasLoad(&art, DATA "/gfx", "title");
  animSet(&logo, &art, "logo");
  animSet(&gfDance, &art, "danceLeft");
  animSet(&press, &art, "pressIdle");
  menuMusic();
}

static Scene titleUpdate(float dt, u32 down)
{
  if (newBeat())
  {
    animRestart(&logo);
    gfRight = !gfRight;
    animSet(&gfDance, &art, gfRight ? "danceRight" : "danceLeft");
  }
  animUpdate(&logo, dt);
  animUpdate(&gfDance, dt);
  animUpdate(&press, dt);
  if (confirmMs < 0 && (down & (KEY_A | KEY_START)))
  {
    animSet(&press, &art, "pressConfirm");
    startConfirm(SCENE_MAINMENU);
  }
  if (confirmMs < 0 && (down & KEY_B)) return SCENE_QUIT;
  return confirmTick(dt, SCENE_TITLE, 1000);
}

static void titleDraw(void)
{
  C2D_TargetClear(top, rgba(0, 0, 0, 255));
  C2D_SceneBegin(top);
  animDraw(&gfDance, 168, 14, 0.2f, 1.0f);
  animDraw(&logo, -12, -12, 0.3f, 1.0f);
  // The "press" text is centred at the bottom (the official one is placed for a 16:9 screen).
  float l, t, w, h;
  if (atlasAnimBounds(&art, atlasFind(&art, "pressIdle"), &l, &t, &w, &h)) animDraw(&press, 200 - (l + w / 2), 214 - (t + h / 2), 0.4f, 1.0f);
  if (confirmMs >= 0 && confirmMs < 400) C2D_DrawRectSolid(0, 0, 0.9f, TOP_W, TOP_H, rgba(255, 255, 255, (int)(255 * (1 - confirmMs / 400))));
  C2D_TargetClear(bottom, rgba(0, 0, 0, 255));
  C2D_SceneBegin(bottom);
  text("Friday Night Funkin'", BOT_W / 2, 70, 0.7f, WHITE, C2D_AlignCenter);
  text("V-Slice for Nintendo 3DS", BOT_W / 2, 98, 0.5f, rgba(255, 75, 180, 255), C2D_AlignCenter);
  text("Unofficial fan port, not affiliated\nwith The Funkin' Crew Inc.", BOT_W / 2, 140, 0.42f, rgba(170, 170, 170, 255), C2D_AlignCenter);
  drawBottomHint("A / START: begin    B: quit");
}

// ------------------------------------------------------------------ main menu

#define MAIN_COUNT 4
static const char *MAIN_ITEMS[MAIN_COUNT] = {"storymode", "freeplay", "options", "credits"};
static const Scene MAIN_TARGETS[MAIN_COUNT] = {SCENE_STORY, SCENE_FREEPLAY, SCENE_OPTIONS, SCENE_CREDITS};
static int mainSel;
static Anim mainItems[MAIN_COUNT];
static float mainScrollY;

static void setMainItems(void)
{
  for (int i = 0; i < MAIN_COUNT; i++)
  {
    char name[32];
    snprintf(name, sizeof(name), "%s%s", MAIN_ITEMS[i], i == mainSel ? "Selected" : "Idle");
    animSet(&mainItems[i], &art, name);
  }
}

static void mainEnter(void)
{
  atlasLoad(&art, DATA "/gfx", "mainmenu");
  setMainItems();
  menuMusic();
}

static Scene mainUpdate(float dt, u32 down)
{
  if (confirmMs < 0)
  {
    if (down & (KEY_DOWN | KEY_UP))
    {
      mainSel = (mainSel + ((down & KEY_DOWN) ? 1 : MAIN_COUNT - 1)) % MAIN_COUNT;
      sfxPlay(sfxScroll, 0.6f);
      setMainItems();
    }
    if (down & KEY_A) startConfirm(MAIN_TARGETS[mainSel]);
    if (down & KEY_B)
    {
      sfxPlay(sfxCancel, 0.6f);
      return SCENE_TITLE;
    }
  }
  for (int i = 0; i < MAIN_COUNT; i++)
    animUpdate(&mainItems[i], dt);
  mainScrollY += ((mainSel - 1.5f) * 8 - mainScrollY) * (1 - powf(0.001f, dt / 1000));
  return confirmTick(dt, SCENE_MAINMENU, 900);
}

static void mainDraw(void)
{
  C2D_TargetClear(top, rgba(0, 0, 0, 255));
  C2D_SceneBegin(top);
  // The game flickers the magenta background when an item is picked.
  bool magenta = confirmMs >= 0 && ((int)(confirmMs / 80) % 2 == 0);
  int bg = atlasFind(&art, magenta ? "menuBGMagenta" : "menuBG");
  if (bg >= 0) atlasDrawFrame(&art, art.anims[bg].frames[0], 200, 120 - mainScrollY, 0.1f, 1.0f);
  for (int i = 0; i < MAIN_COUNT; i++)
  {
    if (confirmMs >= 0 && i != mainSel && confirmMs > 100) continue; // the others fade out
    if (confirmMs >= 0 && i == mainSel && (int)(confirmMs / 60) % 2) continue;
    animDraw(&mainItems[i], 200, 50 + i * 47 - mainScrollY, 0.3f, 1.0f);
  }
  C2D_TargetClear(bottom, rgba(0x1A, 0x10, 0x2E, 255));
  C2D_SceneBegin(bottom);
  static const char *desc[MAIN_COUNT] = {"Play the weeks in order,\nwith their cutscenes.", "Pick any song and difficulty.", "Downscroll, ghost tapping\nand note offset.",
                                         "The people who made the game."};
  text(desc[mainSel], BOT_W / 2, 80, 0.55f, WHITE, C2D_AlignCenter);
  drawBottomHint("Up/Down: choose   A: select   B: back");
}

// ------------------------------------------------------------------ story mode

static int weekSel;
static Anim weekProps[3];
static bool weekPlayable[MAX_WEEKS];
static float weekFlash = -1;

static void loadWeekArt(void)
{
  atlasFree(&art2);
  char name[40];
  snprintf(name, sizeof(name), "week-%s", weeks[weekSel].id);
  atlasLoad(&art2, DATA "/gfx", name);
  for (int k = 0; k < 3; k++)
  {
    char an[24];
    snprintf(an, sizeof(an), "p%d-idle", k);
    animSet(&weekProps[k], &art2, an);
    if (weekProps[k].anim < 0)
    {
      snprintf(an, sizeof(an), "p%d-danceLeft", k);
      animSet(&weekProps[k], &art2, an);
    }
  }
}

static void storyEnter(void)
{
  atlasLoad(&art, DATA "/gfx", "storyui");
  for (int w = 0; w < weekCount; w++)
  {
    weekPlayable[w] = weeks[w].songCount > 0;
    for (int s = 0; s < weeks[w].songCount; s++)
      if (findSong(weeks[w].songs[s]) < 0) weekPlayable[w] = false;
  }
  loadWeekArt();
  menuMusic();
  storyWeek = -1;
}

static Scene storyUpdate(float dt, u32 down)
{
  if (confirmMs < 0)
  {
    if ((down & (KEY_DOWN | KEY_UP)) && weekCount)
    {
      weekSel = (weekSel + ((down & KEY_DOWN) ? 1 : weekCount - 1)) % weekCount;
      sfxPlay(sfxScroll, 0.6f);
      loadWeekArt();
    }
    if (down & (KEY_LEFT | KEY_RIGHT))
    {
      diffSel = (diffSel + ((down & KEY_RIGHT) ? 1 : 2)) % 3;
      sfxPlay(sfxScroll, 0.6f);
    }
    if ((down & KEY_A) && weekCount)
    {
      if (weekPlayable[weekSel])
      {
        // Boyfriend's "hey" on the week's props, like the game.
        char an[24];
        snprintf(an, sizeof(an), "p1-confirm");
        if (atlasFind(&art2, an) >= 0) animSet(&weekProps[1], &art2, an);
        startConfirm(SCENE_PLAY);
        weekFlash = 0;
      }
      else
        sfxPlay(sfxCancel, 0.6f);
    }
    if (down & KEY_B)
    {
      sfxPlay(sfxCancel, 0.6f);
      return SCENE_MAINMENU;
    }
  }
  if (newBeat())
    for (int k = 0; k < 3; k++)
    {
      const char *cur = weekProps[k].anim >= 0 ? art2.anims[weekProps[k].anim].name : "";
      char an[24];
      if (strstr(cur, "dance"))
      {
        snprintf(an, sizeof(an), "p%d-%s", k, strstr(cur, "Left") ? "danceRight" : "danceLeft");
        animSet(&weekProps[k], &art2, an);
      }
      else if (strstr(cur, "idle"))
        animRestart(&weekProps[k]);
    }
  for (int k = 0; k < 3; k++)
    animUpdate(&weekProps[k], dt);
  if (weekFlash >= 0) weekFlash += dt;
  Scene next = confirmTick(dt, SCENE_STORY, 1100);
  if (next == SCENE_PLAY)
  {
    storyWeek = weekSel;
    storySong = 0;
    memset(&storyTotal, 0, sizeof(storyTotal));
    playSong = findSong(weeks[weekSel].songs[0]);
    weekFlash = -1;
  }
  return next;
}

static void storyDraw(void)
{
  WeekInfo *w = &weeks[weekSel];
  C2D_TargetClear(top, rgba(0, 0, 0, 255));
  C2D_SceneBegin(top);
  // The yellow band with the week's characters, the week's title under it (game layout, 1280x720 at 400/1280).
  C2D_DrawRectSolid(0, 18, 0.1f, TOP_W, 125, w->color);
  static const float slotX[3] = {53, 153, 253}; // (1280 * 0.25 * (1 + i) - 150) * 400 / 1280
  for (int k = 0; k < w->propCount && k < 3; k++)
    animDraw(&weekProps[k], slotX[k] + w->propX[k], 18 + w->propY[k], 0.2f, 1.0f);
  int t = atlasFind(&art2, "title");
  bool flash = weekFlash >= 0 && (int)(weekFlash / 60) % 2;
  if (t >= 0 && !flash) atlasDrawFrame(&art2, art2.anims[t].frames[0], 200, 165, 0.3f, 1.0f);
  char line[96];
  char key[40];
  snprintf(key, sizeof(key), "week:%s", w->id);
  snprintf(line, sizeof(line), "WEEK SCORE: %d", scoreGet(key, diffSel));
  text(line, 6, 2, 0.45f, WHITE, 0);
  text(w->name, TOP_W - 6, 2, 0.45f, rgba(255, 255, 255, 180), C2D_AlignRight);
  if (!weekPlayable[weekSel]) text("Not converted yet (run convert_assets.py --songs weeks)", 200, 205, 0.4f, rgba(255, 120, 120, 255), C2D_AlignCenter);

  C2D_TargetClear(bottom, rgba(0x1A, 0x10, 0x2E, 255));
  C2D_SceneBegin(bottom);
  for (int i = 0; i < weekCount; i++)
  {
    int y = 10 + (i - weekSel) * 22 + 60;
    if (y < -20 || y > 150) continue;
    u32 c = i == weekSel ? rgba(255, 75, 180, 255) : weekPlayable[i] ? WHITE : rgba(120, 110, 140, 255);
    text(weeks[i].id, 12, y, 0.55f, c, 0);
  }
  text("TRACKS", 230, 10, 0.5f, rgba(229, 87, 119, 255), C2D_AlignCenter);
  for (int s = 0; s < w->songCount; s++)
  {
    int idx = findSong(w->songs[s]);
    text(idx >= 0 ? songs[idx].name : w->songs[s], 230, 32 + s * 18, 0.48f, WHITE, C2D_AlignCenter);
  }
  char dn[16];
  snprintf(dn, sizeof(dn), "diff-%s", diffName(diffSel));
  int d = atlasFind(&art, dn);
  if (d >= 0) atlasDrawFrame(&art, art.anims[d].frames[0], 160, 180, 0.3f, 1.0f);
  int la = atlasFind(&art, "arrowleft"), ra = atlasFind(&art, "arrowright");
  if (la >= 0) atlasDrawFrame(&art, art.anims[la].frames[0], 70, 180, 0.3f, 1.0f);
  if (ra >= 0) atlasDrawFrame(&art, art.anims[ra].frames[0], 250, 180, 0.3f, 1.0f);
  drawBottomHint("Up/Down: week  Left/Right: difficulty  A: play  B: back");
}

// ------------------------------------------------------------------ freeplay

static int freeSel;

static void freeplayEnter(void)
{
  atlasLoad(&art, DATA "/gfx", "mainmenu");
  atlasLoad(&art2, DATA "/gfx", "icons");
  menuMusic();
  storyWeek = -1;
}

static Scene freeplayUpdate(float dt, u32 down)
{
  (void)dt;
  if (confirmMs < 0 && songCount)
  {
    if (down & (KEY_DOWN | KEY_UP))
    {
      freeSel = (freeSel + ((down & KEY_DOWN) ? 1 : songCount - 1)) % songCount;
      sfxPlay(sfxScroll, 0.6f);
    }
    if (down & (KEY_LEFT | KEY_RIGHT))
    {
      diffSel = (diffSel + ((down & KEY_RIGHT) ? 1 : 2)) % 3;
      sfxPlay(sfxScroll, 0.6f);
    }
    if (down & KEY_A)
    {
      playSong = freeSel;
      startConfirm(SCENE_PLAY);
    }
    if (down & KEY_B)
    {
      sfxPlay(sfxCancel, 0.6f);
      return SCENE_MAINMENU;
    }
  }
  return confirmTick(dt, SCENE_FREEPLAY, 600);
}

static void drawIcon(const char *who, float x, float y)
{
  char name[32];
  snprintf(name, sizeof(name), "icon-%s", who);
  int a = atlasFind(&art2, name);
  if (a >= 0) atlasDrawFrameScaled(&art2, art2.anims[a].frames[0], x, y, 0.4f, 1.0f, 1.6f);
}

static void freeplayDraw(void)
{
  C2D_TargetClear(top, rgba(0, 0, 0, 255));
  C2D_SceneBegin(top);
  int bg = atlasFind(&art, "menuDesat");
  if (bg >= 0) atlasDrawFrame(&art, art.anims[bg].frames[0], 200, 120, 0.1f, 1.0f);
  C2D_DrawRectSolid(0, 0, 0.15f, TOP_W, TOP_H, rgba(0x9A, 0x4D, 0xD1, 110));
  if (songCount)
  {
    SongInfo *s = &songs[freeSel];
    drawIcon(s->opponent, 200, 80);
    text(s->name, 200, 120, 1.0f, WHITE, C2D_AlignCenter);
    char line[64];
    snprintf(line, sizeof(line), "PERSONAL BEST: %d", scoreGet(s->id, diffSel));
    text(line, 200, 160, 0.55f, WHITE, C2D_AlignCenter);
    snprintf(line, sizeof(line), "< %s >", diffName(diffSel));
    text(line, 200, 186, 0.6f, rgba(255, 230, 120, 255), C2D_AlignCenter);
  }
  C2D_TargetClear(bottom, rgba(0x1A, 0x10, 0x2E, 255));
  C2D_SceneBegin(bottom);
  for (int i = 0; i < songCount; i++)
  {
    int y = 90 + (i - freeSel) * 26;
    if (y < -20 || y > 200) continue;
    if (i == freeSel) C2D_DrawRectSolid(4, y - 3, 0.2f, BOT_W - 8, 24, rgba(255, 255, 255, 40));
    text(songs[i].name, 16, y, 0.6f, i == freeSel ? rgba(255, 230, 120, 255) : WHITE, 0);
  }
  drawBottomHint("Up/Down: song  Left/Right: difficulty  A: play  B: back");
}

// ------------------------------------------------------------------ credits

static char *creditsText;
static float creditsScroll;

static void creditsEnter(void)
{
  menuMusic();
  free(creditsText);
  creditsText = NULL;
  FILE *f = fopen(DATA "/credits.txt", "rb");
  if (f)
  {
    fseek(f, 0, SEEK_END);
    long n = ftell(f);
    fseek(f, 0, SEEK_SET);
    creditsText = calloc(1, n + 1);
    if (fread(creditsText, 1, n, f) != (size_t)n) creditsText[0] = 0;
    fclose(f);
  }
  creditsScroll = -TOP_H;
}

static Scene creditsUpdate(float dt, u32 down, u32 held)
{
  creditsScroll += dt * 0.03f * ((held & KEY_DOWN) ? 5 : (held & KEY_UP) ? -4 : 1);
  if (down & KEY_B)
  {
    sfxPlay(sfxCancel, 0.6f);
    free(creditsText);
    creditsText = NULL;
    return SCENE_MAINMENU;
  }
  return SCENE_CREDITS;
}

static void creditsDraw(void)
{
  C2D_TargetClear(top, rgba(0, 0, 0, 255));
  C2D_SceneBegin(top);
  float y = -creditsScroll;
  const char *p = creditsText ? creditsText : "";
  char line[160];
  while (*p && y < TOP_H)
  {
    size_t n = strcspn(p, "\n");
    snprintf(line, sizeof(line), "%.*s", (int)(n < sizeof(line) - 1 ? n : sizeof(line) - 1), p);
    bool header = line[0] == '#';
    if (y > -20) text(header ? line + 1 : line, 200, y, header ? 0.6f : 0.5f, header ? rgba(255, 75, 180, 255) : WHITE, C2D_AlignCenter);
    y += header ? 20 : 16;
    p += n + (p[n] ? 1 : 0);
  }
  if (y < 0) creditsScroll = -TOP_H;
  C2D_TargetClear(bottom, rgba(0x1A, 0x10, 0x2E, 255));
  C2D_SceneBegin(bottom);
  text("Credits", BOT_W / 2, 60, 0.8f, WHITE, C2D_AlignCenter);
  drawBottomHint("Up/Down: scroll   B: back");
}

// ------------------------------------------------------------------ options

static int optSel;

static void optionsEnter(void)
{
  atlasLoad(&art, DATA "/gfx", "mainmenu");
  menuMusic();
}

static Scene optionsUpdate(float dt, u32 down)
{
  (void)dt;
  if (down & (KEY_UP | KEY_DOWN))
  {
    optSel = (optSel + ((down & KEY_DOWN) ? 1 : 2)) % 3;
    sfxPlay(sfxScroll, 0.6f);
  }
  int dir = (down & (KEY_RIGHT | KEY_A)) ? 1 : (down & KEY_LEFT) ? -1 : 0;
  if (dir)
  {
    if (optSel == 0) settings.downscroll = !settings.downscroll;
    if (optSel == 1) settings.ghostTapping = !settings.ghostTapping;
    if (optSel == 2)
    {
      settings.noteOffset += dir * 5;
      if (settings.noteOffset > 300) settings.noteOffset = 300;
      if (settings.noteOffset < -300) settings.noteOffset = -300;
    }
    sfxPlay(sfxScroll, 0.6f);
  }
  if (down & KEY_B)
  {
    settingsSave();
    sfxPlay(sfxCancel, 0.6f);
    return SCENE_MAINMENU;
  }
  return SCENE_OPTIONS;
}

static void optionsDraw(void)
{
  C2D_TargetClear(top, rgba(0, 0, 0, 255));
  C2D_SceneBegin(top);
  int bg = atlasFind(&art, "menuDesat");
  if (bg >= 0) atlasDrawFrame(&art, art.anims[bg].frames[0], 200, 120, 0.1f, 1.0f);
  C2D_DrawRectSolid(0, 0, 0.15f, TOP_W, TOP_H, rgba(0xEA, 0x71, 0xFD, 120));
  text("OPTIONS", 200, 20, 1.0f, WHITE, C2D_AlignCenter);
  char line[64];
  const char *names[3] = {"Downscroll", "Ghost Tapping", "Note Offset"};
  for (int i = 0; i < 3; i++)
  {
    if (i == 0) snprintf(line, sizeof(line), "%s:  %s", names[i], settings.downscroll ? "ON" : "OFF");
    else if (i == 1) snprintf(line, sizeof(line), "%s:  %s", names[i], settings.ghostTapping ? "ON" : "OFF");
    else snprintf(line, sizeof(line), "%s:  %d ms", names[i], settings.noteOffset);
    text(line, 200, 80 + i * 40, i == optSel ? 0.85f : 0.7f, i == optSel ? rgba(255, 255, 140, 255) : WHITE, C2D_AlignCenter);
  }
  C2D_TargetClear(bottom, rgba(0x1A, 0x10, 0x2E, 255));
  C2D_SceneBegin(bottom);
  static const char *help[3] = {"Notes come from the top and the\nstrumline sits at the bottom.",
                                "Pressing a key with no note\nis not counted as a miss.",
                                "Move the notes if they feel early\nor late (positive: later)."};
  text(help[optSel], BOT_W / 2, 80, 0.55f, WHITE, C2D_AlignCenter);
  drawBottomHint("Up/Down: choose   Left/Right/A: change   B: save");
}

// ------------------------------------------------------------------ results

static const char *rankName(const ResultData *r, u32 *color)
{
  if (r->totalNotes == 0 || !r->cleared)
  {
    *color = rgba(170, 170, 170, 255);
    return "LOSS";
  }
  if (r->sick == r->totalNotes)
  {
    *color = rgba(255, 215, 80, 255);
    return "PERFECT!!";
  }
  // Scoring.tallyCompletion: (sick + good - missed) / total notes.
  float c = (float)(r->sick + r->good - r->misses) / r->totalNotes;
  if (c >= 1.0f) return *color = rgba(255, 200, 255, 255), "PERFECT";
  if (c >= 0.9f) return *color = rgba(255, 220, 120, 255), "EXCELLENT";
  if (c >= 0.8f) return *color = rgba(120, 220, 255, 255), "GREAT";
  if (c >= 0.6f) return *color = rgba(150, 255, 150, 255), "GOOD";
  *color = rgba(255, 120, 120, 255);
  return "SHIT";
}

static float resultsMs;

static void resultsEnter(void)
{
  resultsMs = 0;
  sfxPlay(sfxConfirm, 0.5f);
}

static Scene resultsUpdate(float dt, u32 down)
{
  resultsMs += dt;
  if (resultsMs > 500 && (down & (KEY_A | KEY_B | KEY_START)))
  {
    Scene back = storyWeek >= 0 ? SCENE_STORY : SCENE_FREEPLAY;
    storyWeek = -1;
    return back;
  }
  return SCENE_RESULTS;
}

static void resultsDraw(void)
{
  ResultData *r = &lastResult;
  C2D_TargetClear(top, rgba(0xF4, 0xC2, 0x32, 255));
  C2D_SceneBegin(top);
  C2D_DrawRectSolid(0, 0, 0.1f, TOP_W, 46, rgba(0, 0, 0, 255));
  text("RESULTS", 14, 8, 0.95f, WHITE, 0);
  u32 color;
  const char *rank = rankName(r, &color);
  float pop = resultsMs < 300 ? resultsMs / 300 : 1;
  text(rank, 200, 80, 1.6f * pop + 0.01f, color, C2D_AlignCenter);
  char line[64];
  int shown = resultsMs < 1200 ? (int)(r->score * resultsMs / 1200) : r->score;
  snprintf(line, sizeof(line), "SCORE %d", shown);
  text(line, 200, 150, 0.9f, rgba(40, 20, 60, 255), C2D_AlignCenter);
  C2D_TargetClear(bottom, rgba(0x1A, 0x10, 0x2E, 255));
  C2D_SceneBegin(bottom);
  int total = r->totalNotes;
  snprintf(line, sizeof(line), "TOTAL NOTES  %d", total);
  text(line, 30, 20, 0.6f, WHITE, 0);
  snprintf(line, sizeof(line), "MAX COMBO  %d", r->maxCombo);
  text(line, 30, 44, 0.6f, WHITE, 0);
  snprintf(line, sizeof(line), "SICK  %d", r->sick);
  text(line, 30, 80, 0.6f, rgba(130, 220, 255, 255), 0);
  snprintf(line, sizeof(line), "GOOD  %d", r->good);
  text(line, 30, 102, 0.6f, rgba(130, 255, 130, 255), 0);
  snprintf(line, sizeof(line), "BAD  %d", r->bad);
  text(line, 30, 124, 0.6f, rgba(255, 220, 120, 255), 0);
  snprintf(line, sizeof(line), "SHIT  %d", r->shit);
  text(line, 30, 146, 0.6f, rgba(255, 160, 100, 255), 0);
  snprintf(line, sizeof(line), "MISSED  %d", r->misses);
  text(line, 30, 168, 0.6f, rgba(255, 110, 110, 255), 0);
  drawBottomHint("A: continue");
}

// ------------------------------------------------------------------ dispatch

void menuEnter(Scene s)
{
  freeArt();
  confirmMs = -1;
  lastMenuBeat = -1;
  menuMs = 0;
  switch (s)
  {
    case SCENE_TITLE: titleEnter(); break;
    case SCENE_MAINMENU: mainEnter(); break;
    case SCENE_STORY: storyEnter(); break;
    case SCENE_FREEPLAY: freeplayEnter(); break;
    case SCENE_CREDITS: creditsEnter(); break;
    case SCENE_OPTIONS: optionsEnter(); break;
    case SCENE_RESULTS: resultsEnter(); break;
    default: break;
  }
  logLine("enter scene=%d textures=%luKB linearFree=%luKB", s, (unsigned long)((art.textureBytes + art2.textureBytes) / 1024),
          (unsigned long)linearFreeKB());
}

void menuExit(void)
{
  freeArt();
}

Scene menuUpdate(Scene s, float dt, u32 down, u32 held)
{
  menuMs += dt;
  switch (s)
  {
    case SCENE_TITLE: return titleUpdate(dt, down);
    case SCENE_MAINMENU: return mainUpdate(dt, down);
    case SCENE_STORY: return storyUpdate(dt, down);
    case SCENE_FREEPLAY: return freeplayUpdate(dt, down);
    case SCENE_CREDITS: return creditsUpdate(dt, down, held);
    case SCENE_OPTIONS: return optionsUpdate(dt, down);
    case SCENE_RESULTS: return resultsUpdate(dt, down);
    default: return s;
  }
}

void menuDraw(Scene s)
{
  switch (s)
  {
    case SCENE_TITLE: titleDraw(); break;
    case SCENE_MAINMENU: mainDraw(); break;
    case SCENE_STORY: storyDraw(); break;
    case SCENE_FREEPLAY: freeplayDraw(); break;
    case SCENE_CREDITS: creditsDraw(); break;
    case SCENE_OPTIONS: optionsDraw(); break;
    case SCENE_RESULTS: resultsDraw(); break;
    default: break;
  }
}

u32 menuTextureKB(void)
{
  return (art.textureBytes + art2.textureBytes) / 1024;
}

void storySelectWeek(int w)
{
  if (w < 0 || w >= weekCount || w == weekSel) return;
  weekSel = w;
  loadWeekArt();
}
