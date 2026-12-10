// Menus: title, main menu, story mode, freeplay, credits and results, reduced from the game's own screens. Each
// screen loads its atlas when it is entered and frees it when it is left, so only one menu's art is in memory.
#include "menus.h"

#include "cutscene.h"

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

static Atlas art, art2, art3;
// Freeplay: each song's album (freeplay.txt "album|<song>|<album>").
static char albumSong[48][32], albumName[48][16];
static int albumCount;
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
  // The music's position; without sound (no DSP firmware) the system timer keeps the beat.
  static u64 silentStart;
  if (!audioReady())
  {
    if (!silentStart) silentStart = svcGetSystemTick();
    return (svcGetSystemTick() - silentStart) / (float)CPU_TICKS_PER_MSEC * MENU_BPM / 60000.0f;
  }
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
  atlasFree(&art3);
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
bool lowMemory;
static bool gfRight;
static bool introDone; // the intro plays once, when the game starts
static char introLines[2][48];
static char coolText[4][48];
static int coolCount;

// A random pair of lines from introText.txt ("first--second"), like the game's curWacky.
static void pickIntroLines(void)
{
  snprintf(introLines[0], 48, "%s", "friday night funkin");
  snprintf(introLines[1], 48, "%s", "on the 3ds");
  FILE *f = fopen(DATA "/introText.txt", "r");
  if (!f) return;
  char line[128];
  int count = 0, pick;
  while (fgets(line, sizeof(line), f))
    count++;
  if (count == 0)
  {
    fclose(f);
    return;
  }
  pick = (int)(osGetTime() % count);
  rewind(f);
  for (int i = 0; fgets(line, sizeof(line), f); i++)
    if (i == pick)
    {
      line[strcspn(line, "\r\n")] = 0;
      char *sep = strstr(line, "--");
      if (sep)
      {
        *sep = 0;
        snprintf(introLines[0], 48, "%s", line);
        snprintf(introLines[1], 48, "%s", sep + 2);
      }
    }
  fclose(f);
}

static void coolSet(int n, const char *a, const char *b)
{
  coolCount = n;
  if (n > 0) snprintf(coolText[0], 48, "%s", a);
  if (n > 1) snprintf(coolText[1], 48, "%s", b);
}

static void coolAdd(const char *t)
{
  if (coolCount < 4) snprintf(coolText[coolCount++], 48, "%s", t);
}

// TitleState's intro: text on beats 1-15, the title on beat 16.
static void introBeat(int beat)
{
  switch (beat)
  {
    case 1: coolSet(2, "The", "Funkin Crew Inc"); break;
    case 3: coolAdd("presents"); break;
    case 4: coolCount = 0; break;
    case 5: coolSet(2, "In association", "with"); break;
    case 7: coolAdd("newgrounds"); break;
    case 8: coolCount = 0; break;
    case 9: coolSet(1, introLines[0], NULL); break;
    case 11: coolAdd(introLines[1]); break;
    case 12: coolCount = 0; break;
    case 13: coolAdd("Friday"); break;
    case 14: coolAdd("Night"); break;
    case 15: coolAdd("Funkin"); break;
    case 16: introDone = true; confirmMs = -1; break;
    default: break;
  }
}

static void titleEnter(void)
{
  if (!introDone) pickIntroLines();
  atlasLoad(&art, DATA "/gfx", "title");
  animSet(&logo, &art, "logo");
  animSet(&gfDance, &art, "danceLeft");
  animSet(&press, &art, "pressIdle");
  menuMusic();
}

static float flashMs = 1000;

static Scene titleUpdate(float dt, u32 down)
{
  flashMs += dt;
  if (!introDone)
  {
    if (newBeat()) introBeat(lastMenuBeat);
    if (introDone || (down & (KEY_A | KEY_START)))
    {
      introDone = true;
      flashMs = 0; // the white flash when the title appears
    }
    return SCENE_TITLE;
  }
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
  if (!introDone)
  {
    for (int i = 0; i < coolCount; i++)
    {
      bool ng = strcmp(coolText[i], "newgrounds") == 0;
      if (ng)
      {
        int a = atlasFind(&art, "ngLogo");
        if (a >= 0) atlasDrawFrame(&art, art.anims[a].frames[0], 200, 60 + i * 38 + 30, 0.5f, 1.0f);
      }
      else
        text(coolText[i], 200, 50 + i * 38, 1.1f, WHITE, C2D_AlignCenter);
    }
    C2D_TargetClear(bottom, rgba(0, 0, 0, 255));
    C2D_SceneBegin(bottom);
    drawBottomHint("A: skip");
    return;
  }
  animDraw(&gfDance, 168, 14, 0.2f, 1.0f);
  animDraw(&logo, -12, -12, 0.3f, 1.0f);
  // The "press" text is centred at the bottom (the official one is placed for a 16:9 screen).
  float l, t, w, h;
  if (atlasAnimBounds(&art, atlasFind(&art, "pressIdle"), &l, &t, &w, &h)) animDraw(&press, 200 - (l + w / 2), 214 - (t + h / 2), 0.4f, 1.0f);
  if (flashMs < 600) C2D_DrawRectSolid(0, 0, 0.95f, TOP_W, TOP_H, rgba(255, 255, 255, (int)(255 * (1 - flashMs / 600))));
  if (confirmMs >= 0 && confirmMs < 400) C2D_DrawRectSolid(0, 0, 0.9f, TOP_W, TOP_H, rgba(255, 255, 255, (int)(255 * (1 - confirmMs / 400))));
  C2D_TargetClear(bottom, rgba(0, 0, 0, 255));
  C2D_SceneBegin(bottom);
  text("Friday Night Funkin'", BOT_W / 2, 70, 0.7f, WHITE, C2D_AlignCenter);
  text("V-Slice for Nintendo 3DS", BOT_W / 2, 98, 0.5f, rgba(255, 75, 180, 255), C2D_AlignCenter);
  text("Unofficial fan port, not affiliated\nwith The Funkin' Crew Inc.", BOT_W / 2, 140, 0.42f, rgba(170, 170, 170, 255), C2D_AlignCenter);
  if (!audioReady())
    text("No sound: sdmc:/3ds/dspfirm.cdc is missing.\nDump it once with the DSP1 app.", BOT_W / 2, 176, 0.42f, rgba(255, 200, 120, 255), C2D_AlignCenter);
  // Started without title takeover (from the Album, for example) the console gives far less memory.
  else if (lowMemory)
    text("Low memory: open the Homebrew Launcher\nby holding R while starting a game.", BOT_W / 2, 176, 0.42f, rgba(255, 120, 120, 255), C2D_AlignCenter);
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
    if (weekProps[k].anim < 0) // the level's starting animation (the spinning spaghetti), looping by itself
    {
      snprintf(an, sizeof(an), "p%d-start", k);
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
    snprintf(playDiff, sizeof(playDiff), "%s", diffName(diffSel));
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
  // Level.buildProps: prop i at (offsets.x + 1280 * 0.25 * i, offsets.y), its frame's corner there (x 0.3125).
  static const float slotX[3] = {0, 100, 200};
  for (int k = 0; k < w->propCount && k < 3; k++)
    animDraw(&weekProps[k], slotX[k] + w->propX[k], w->propY[k], 0.2f, 1.0f);
  int t = atlasFind(&art2, "title");
  bool flash = weekFlash >= 0 && (int)(weekFlash / 60) % 2;
  if (t >= 0 && !flash) atlasDrawFrame(&art2, art2.anims[t].frames[0], 200, 165, 0.3f, 1.0f);
  char line[96];
  char key[40];
  snprintf(key, sizeof(key), "week:%s", w->id);
  snprintf(line, sizeof(line), "WEEK SCORE: %d", scoreGet(key, diffName(diffSel)));
  text(line, 6, 2, 0.45f, WHITE, 0);
  text(w->name, TOP_W - 6, 2, 0.45f, rgba(255, 255, 255, 180), C2D_AlignRight);
  if (!weekPlayable[weekSel]) text("Not converted yet (run convert_assets.py --songs weeks)", 200, 205, 0.4f, rgba(255, 120, 120, 255), C2D_AlignCenter);

  C2D_TargetClear(bottom, rgba(0x1A, 0x10, 0x2E, 255));
  C2D_SceneBegin(bottom);
  // StoryMenuState: the weeks as their title pictures in a column, the selected one lit and the others dimmed;
  // the tracks to the right; the difficulty between its arrows below.
  for (int i = 0; i < weekCount; i++)
  {
    float y = 60 + (i - weekSel) * 34;
    if (y < -20 || y > 150) continue;
    char tn[40];
    snprintf(tn, sizeof(tn), "wt-%s", weeks[i].id);
    int ta = atlasFind(&art, tn);
    float alpha = i == weekSel ? 1.0f : weekPlayable[i] ? 0.55f : 0.3f;
    if (ta >= 0)
    {
      const AtlasFrame *fr = &art.frames[art.anims[ta].frames[0]];
      float sc = fr->sub.width > 190 ? 190.0f / fr->sub.width : 1.0f;
      C2D_ImageTint tint;
      C2D_AlphaImageTint(&tint, alpha);
      C2D_DrawImageAt(fr->image, 105 - fr->sub.width * sc / 2, y - fr->sub.height * sc / 2, 0.3f, alpha < 1 ? &tint : NULL, sc, sc);
    }
    else
      text(weeks[i].name, 105, y - 8, 0.5f, i == weekSel ? rgba(255, 75, 180, 255) : WHITE, C2D_AlignCenter);
  }
  text("TRACKS", 262, 10, 0.5f, rgba(229, 87, 119, 255), C2D_AlignCenter);
  for (int s = 0; s < w->songCount; s++)
  {
    int idx = findSong(w->songs[s]);
    text(idx >= 0 ? songs[idx].name : w->songs[s], 262, 32 + s * 18, 0.42f, rgba(229, 87, 119, 255), C2D_AlignCenter);
  }
  char dn[16];
  snprintf(dn, sizeof(dn), "diff-%s", diffName(diffSel));
  int d = atlasFind(&art, dn);
  if (d >= 0) atlasDrawFrame(&art, art.anims[d].frames[0], 160, 180, 0.3f, 1.0f);
  int la = atlasFind(&art, "leftIdle"), ra = atlasFind(&art, "rightIdle");
  if (la >= 0) atlasDrawFrame(&art, art.anims[la].frames[0], 70, 180, 0.3f, 1.0f);
  if (ra >= 0) atlasDrawFrame(&art, art.anims[ra].frames[0], 250, 180, 0.3f, 1.0f);
  drawBottomHint("Up/Down: week  Left/Right: difficulty  A: play  B: back");
}

// ------------------------------------------------------------------ freeplay
// One row per song for the chosen character (Boyfriend: default and erect versions; Pico: pico versions and the
// songs Pico sings by default); the difficulty list joins the versions: easy, normal, hard, erect, nightmare.

#define MAX_ROWS 48
static struct
{
  int variant[MAX_DIFFS * 3]; // song index for each difficulty below
  const char *diff[MAX_DIFFS * 3];
  int diffCount;
  char base[32];
} rows[MAX_ROWS];
static int rowCount, freeSel, freeDiff;

static void buildRows(void)
{
  rowCount = 0;
  bool pico = settings.character == 1;
  for (int i = 0; i < songCount; i++)
  {
    SongInfo *s = &songs[i];
    if (songIsPico(s) != pico) continue;
    int r = 0;
    while (r < rowCount && strcmp(rows[r].base, s->base) != 0)
      r++;
    if (r == rowCount)
    {
      if (rowCount == MAX_ROWS) continue;
      memset(&rows[r], 0, sizeof(rows[r]));
      snprintf(rows[r].base, sizeof(rows[r].base), "%s", s->base);
      rowCount++;
    }
    for (int d = 0; d < s->diffCount && rows[r].diffCount < MAX_DIFFS * 3; d++)
    {
      rows[r].variant[rows[r].diffCount] = i;
      rows[r].diff[rows[r].diffCount++] = s->diffs[d];
    }
  }
  if (freeSel >= rowCount) freeSel = 0;
}

static int rowDefaultDiff(int r)
{
  for (int d = 0; d < rows[r].diffCount; d++)
    if (strcmp(rows[r].diff[d], diffName(diffSel)) == 0) return d;
  return 0;
}

static Anim dj;
static bool djIntroDone;
static char djText[3][64];
static float freeMs;

static void freeplayEnter(void)
{
  bool pico = settings.character == 1;
  atlasLoad(&art, DATA "/gfx", pico ? "freeplay-pico" : "freeplay-bf");
  atlasLoad(&art2, DATA "/gfx", "icons");
  atlasLoad(&art3, DATA "/gfx", "freeplayui");
  albumCount = 0;
  animSet(&dj, &art, "djIntro");
  djIntroDone = false;
  freeMs = 0;
  memset(djText, 0, sizeof(djText));
  FILE *f = fopen(DATA "/freeplay.txt", "r");
  char line[200];
  while (f && fgets(line, sizeof(line), f))
  {
    line[strcspn(line, "\r\n")] = 0;
    char *field[4] = {line, NULL, NULL, NULL};
    for (int i = 1; i < 4 && field[i - 1]; i++)
    {
      field[i] = strchr(field[i - 1], '|');
      if (field[i]) *field[i]++ = 0;
    }
    if (strcmp(field[0], "album") == 0 && field[1] && field[2] && albumCount < 48)
    {
      snprintf(albumSong[albumCount], sizeof(albumSong[0]), "%s", field[1]);
      snprintf(albumName[albumCount], sizeof(albumName[0]), "%s", field[2]);
      albumCount++;
    }
    else if (strcmp(field[0], pico ? "pico" : "bf") == 0)
      for (int i = 0; i < 3; i++)
        snprintf(djText[i], sizeof(djText[i]), "%s", field[i + 1] ? field[i + 1] : "");
  }
  if (f) fclose(f);
  menuMusic();
  storyWeek = -1;
  buildRows();
  if (rowCount && freeDiff >= rows[freeSel].diffCount) freeDiff = rowDefaultDiff(freeSel);
}

static Scene freeplayUpdate(float dt, u32 down)
{
  freeMs += dt;
  animUpdate(&dj, dt);
  if (!djIntroDone && animDone(&dj))
  {
    animSet(&dj, &art, "djIdle");
    djIntroDone = true;
  }
  if (confirmMs < 0 && rowCount)
  {
    if (down & (KEY_DOWN | KEY_UP))
    {
      const char *keep = rows[freeSel].diff[freeDiff];
      freeSel = (freeSel + ((down & KEY_DOWN) ? 1 : rowCount - 1)) % rowCount;
      freeDiff = 0;
      for (int d = 0; d < rows[freeSel].diffCount; d++)
        if (strcmp(rows[freeSel].diff[d], keep) == 0) freeDiff = d;
      sfxPlay(sfxScroll, 0.6f);
    }
    if (down & (KEY_LEFT | KEY_RIGHT))
    {
      int n = rows[freeSel].diffCount;
      freeDiff = (freeDiff + ((down & KEY_RIGHT) ? 1 : n - 1)) % n;
      sfxPlay(sfxScroll, 0.6f);
    }
    if (down & KEY_A)
    {
      playSong = rows[freeSel].variant[freeDiff];
      snprintf(playDiff, sizeof(playDiff), "%s", rows[freeSel].diff[freeDiff]);
      animSet(&dj, &art, "djConfirm");
      djIntroDone = true;
      startConfirm(SCENE_PLAY);
    }
    if (down & KEY_X)
    {
      sfxPlay(sfxConfirm, 0.5f);
      return SCENE_CHARSELECT;
    }
  }
  if (confirmMs < 0 && (down & KEY_B))
  {
    sfxPlay(sfxCancel, 0.6f);
    return SCENE_MAINMENU;
  }
  return confirmTick(dt, SCENE_FREEPLAY, 1000);
}

__attribute__((unused)) static void drawIcon(const char *who, float x, float y)
{
  char name[32];
  snprintf(name, sizeof(name), "icon-%s", who);
  int a = atlasFind(&art2, name);
  if (a >= 0) atlasDrawFrameScaled(&art2, art2.anims[a].frames[0], x, y, 0.4f, 1.0f, 1.3f);
}

static void freeplayDraw(void)
{
  C2D_TargetClear(top, rgba(0, 0, 0, 255));
  C2D_SceneBegin(top);
  bool pico = settings.character == 1;
  // Right: the background art; left: the backing card with its scrolling texts and the DJ (FreeplayState).
  int bg = atlasFind(&art, "bgArt");
  if (bg >= 0) atlasDrawFrame(&art, art.anims[bg].frames[0], 110, 26, 0.1f, 1.0f);
  int card = atlasFind(&art, "card");
  if (card >= 0) atlasDrawFrame(&art, art.anims[card].frames[0], 0, 0, 0.15f, 1.0f);
  C2D_DrawRectSolid(0, 138, 0.16f, 150, 23, pico ? rgba(0x9A, 0xD2, 0x3C, 255) : rgba(0xFE, 0xDA, 0x00, 255));
  // The card's texts scroll inside the card only: GPU scissor (the top screen's buffer is 240x400, rotated, so
  // screen x runs along the buffer's height from the bottom).
  float scroll = fmodf(freeMs * 0.04f, 200.0f);
  C2D_Flush();
  C3D_SetScissor(GPU_SCISSOR_NORMAL, 0, TOP_W - 150, TOP_H, TOP_W);
  for (int k = -1; k < 2; k++)
  {
    text(djText[0], k * 200 - scroll, 28, 1.0f, rgba(255, 255, 255, 140), 0);
    text(djText[1], k * 200 + scroll - 100, 141, 0.45f, rgba(120, 60, 0, 255), 0);
    text(djText[2], k * 200 - scroll * 0.7f, 166, 0.5f, rgba(255, 255, 255, 110), 0);
  }
  C2D_Flush();
  C3D_SetScissor(GPU_SCISSOR_DISABLE, 0, 0, 0, 0);
  float l, t, w, h;
  if (dj.anim >= 0 && atlasAnimBounds(&art, atlasFind(&art, "djIdle"), &l, &t, &w, &h)) animDraw(&dj, 75 - (l + w / 2), 238 - (t + h), 0.3f, 1.0f);
  C2D_DrawRectSolid(0, 0, 0.5f, TOP_W, 18, rgba(0, 0, 0, 200));
  text("FREEPLAY", 6, 1, 0.5f, WHITE, 0);
  if (rowCount)
  {
    SongInfo *s = &songs[rows[freeSel].variant[freeDiff]];
    const char *d = rows[freeSel].diff[freeDiff];
    char name[24];
    // FreeplayState's top right (x 0.3125): the HIGH SCORE label (1280 - 420, 70) and its digital numbers.
    int hs = atlasFind(&art3, "hs");
    if (hs >= 0) atlasDrawFrameScaled(&art3, art3.anims[hs].frames[0], 300, 18, 0.55f, 1.0f, 0.8f);
    char digits[12];
    snprintf(digits, sizeof(digits), "%07d", scoreGet(s->id, d) % 10000000);
    for (int i = 0; digits[i]; i++)
    {
      snprintf(name, sizeof(name), "n%c", digits[i]);
      int a = atlasFind(&art3, name);
      if (a >= 0) atlasDrawFrameScaled(&art3, art3.anims[a].frames[0], 312 + i * 11, 27, 0.55f, 1.0f, 0.5f);
    }
    // The difficulty picture between the selector arrows, over the DJ's card (DifficultySelector).
    snprintf(name, sizeof(name), "d%s", d);
    int da = atlasFind(&art3, name);
    if (da >= 0) atlasDrawFrameScaled(&art3, art3.anims[da].frames[0], 75, 50, 0.56f, 1.0f, 0.8f);
    int ar = atlasFind(&art3, "arrow");
    if (ar >= 0)
    {
      const AtlasFrame *fr = &art3.frames[art3.anims[ar].frames[0]];
      // The selector's arrow points left; the right one is mirrored (a negative scale draws to the right of x).
      atlasDrawFrameXY(&art3, art3.anims[ar].frames[0], 2, 50 - fr->sub.height / 2, 0.55f, 1.0f, 1.0f);
      atlasDrawFrameXY(&art3, art3.anims[ar].frames[0], 148 - 2 * fr->sub.width, 50 - fr->sub.height / 2, 0.55f, -1.0f, 1.0f);
    }
    // AlbumRoll: the song's album cover and title at the bottom right.
    for (int i = 0; i < albumCount; i++)
      if (strcmp(albumSong[i], s->base) == 0)
      {
        snprintf(name, sizeof(name), "a%s", albumName[i]);
        int aa = atlasFind(&art3, name);
        if (aa >= 0) atlasDrawFrame(&art3, art3.anims[aa].frames[0], 272, 70, 0.55f, 1.0f);
        snprintf(name, sizeof(name), "t%s", albumName[i]);
        int ta = atlasFind(&art3, name);
        if (ta >= 0) atlasDrawFrame(&art3, art3.anims[ta].frames[0], 270, 160, 0.56f, 1.0f);
        break;
      }
    text(s->name, 160, 222, 0.5f, WHITE, 0);
  }
  else
    text("No songs for this character", 280, 110, 0.5f, WHITE, C2D_AlignCenter);
  C2D_TargetClear(bottom, rgba(0x1A, 0x10, 0x2E, 255));
  C2D_SceneBegin(bottom);
  for (int i = 0; i < rowCount; i++)
  {
    int y = 90 + (i - freeSel) * 24;
    if (y < -20 || y > 196) continue;
    SongInfo *first = &songs[rows[i].variant[0]];
    // The game's song capsule behind each row (SongMenuItem), the selected one lit.
    int cap = atlasFind(&art, i == freeSel ? "capsuleSel" : "capsuleUnsel");
    if (cap >= 0)
    {
      // Stretched to the list's width and the row's height.
      const AtlasFrame *fr = &art.frames[art.anims[cap].frames[0]];
      float sx = 300.0f / fr->sub.width, sy = 23.0f / fr->sub.height;
      atlasDrawFrameXY(&art, art.anims[cap].frames[0], 10 - fr->left * sx, y - 4 - fr->top * sy, 0.2f, sx, sy);
    }
    else if (i == freeSel)
      C2D_DrawRectSolid(4, y - 3, 0.2f, BOT_W - 8, 22, rgba(255, 255, 255, 40));
    char name[32];
    snprintf(name, sizeof(name), "icon-%s", first->opponent);
    int ia = atlasFind(&art2, name);
    if (ia >= 0) atlasDrawFrameScaled(&art2, art2.anims[ia].frames[0], 286, y + 8, 0.3f, 1.0f, 0.45f);
    text(first->name, 44, y, 0.55f, i == freeSel ? rgba(255, 255, 255, 255) : rgba(200, 200, 220, 255), 0);
  }
  drawBottomHint("A: play  L/R pad: difficulty  X: character  B: back");
}

// ------------------------------------------------------------------ character select

static int charSel;
static float charMs;

static void charselectEnter(void)
{
  atlasLoad(&art, DATA "/gfx", "charselect");
  charSel = settings.character;
  charMs = 0;
  menuMusic();
}

static Scene charselectUpdate(float dt, u32 down)
{
  charMs += dt;
  if (confirmMs < 0)
  {
    if (down & (KEY_LEFT | KEY_RIGHT))
    {
      charSel = !charSel;
      sfxPlay(sfxScroll, 0.6f);
    }
    if (down & KEY_A)
    {
      settings.character = charSel;
      settingsSave();
      freeSel = freeDiff = 0;
      startConfirm(SCENE_FREEPLAY);
    }
    if (down & KEY_B)
    {
      sfxPlay(sfxCancel, 0.6f);
      return SCENE_FREEPLAY;
    }
  }
  return confirmTick(dt, SCENE_CHARSELECT, 700);
}

static void charselectDraw(void)
{
  C2D_TargetClear(top, rgba(0x14, 0x0C, 0x24, 255));
  C2D_SceneBegin(top);
  text("CHOOSE YOUR CHARACTER", 200, 6, 0.6f, WHITE, C2D_AlignCenter);
  static const char *who[2] = {"bfChill", "picoChill"};
  static const char *names[2] = {"BOYFRIEND", "PICO"};
  for (int i = 0; i < 2; i++)
  {
    int a = atlasFind(&art, who[i]);
    bool sel = i == charSel;
    float bob = sel ? 3 * sinf(charMs / 160.0f) : 0;
    if (sel) C2D_DrawRectSolid(30 + i * 190, 40, 0.1f, 150, 170, rgba(255, 255, 255, confirmMs >= 0 && (int)(confirmMs / 70) % 2 ? 90 : 40));
    if (a >= 0) atlasDrawFrame(&art, art.anims[a].frames[0], 105 + i * 190, 120 + bob, 0.3f, sel ? 1.0f : 0.45f);
    text(names[i], 105 + i * 190, 214, 0.6f, sel ? rgba(255, 230, 120, 255) : rgba(150, 150, 150, 255), C2D_AlignCenter);
  }
  C2D_TargetClear(bottom, rgba(0x1A, 0x10, 0x2E, 255));
  C2D_SceneBegin(bottom);
  text(charSel ? "Pico's remixes of the weeks\nand Weekend 1." : "Boyfriend's songs, with the\nErect and Nightmare remixes.", BOT_W / 2, 80, 0.55f, WHITE,
       C2D_AlignCenter);
  drawBottomHint("Left/Right: choose   A: confirm   B: back");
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
bool perfTestRequested;
char perfTestSummary[128];
#define OPTION_COUNT 5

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
    optSel = (optSel + ((down & KEY_DOWN) ? 1 : OPTION_COUNT - 1)) % OPTION_COUNT;
    sfxPlay(sfxScroll, 0.6f);
  }
  if (optSel == 4)
  {
    if (down & KEY_A)
    {
      settingsSave();
      perfTestRequested = true;
      sfxPlay(sfxConfirm, 0.6f);
    }
    if (down & KEY_B)
    {
      sfxPlay(sfxCancel, 0.6f);
      return SCENE_MAINMENU;
    }
    return SCENE_OPTIONS;
  }
  int dir = (down & (KEY_RIGHT | KEY_A)) ? 1 : (down & KEY_LEFT) ? -1 : 0;
  if (dir)
  {
    if (optSel == 0) settings.downscroll = !settings.downscroll;
    if (optSel == 1) settings.ghostTapping = !settings.ghostTapping;
    if (optSel == 3) settings.perfInfo = !settings.perfInfo;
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
  const char *names[OPTION_COUNT] = {"Downscroll", "Ghost Tapping", "Note Offset", "Performance Info", "Performance Test"};
  for (int i = 0; i < OPTION_COUNT; i++)
  {
    if (i == 0) snprintf(line, sizeof(line), "%s:  %s", names[i], settings.downscroll ? "ON" : "OFF");
    else if (i == 1) snprintf(line, sizeof(line), "%s:  %s", names[i], settings.ghostTapping ? "ON" : "OFF");
    else if (i == 2) snprintf(line, sizeof(line), "%s:  %d ms", names[i], settings.noteOffset);
    else if (i == 3) snprintf(line, sizeof(line), "%s:  %s", names[i], settings.perfInfo ? "ON" : "OFF");
    else snprintf(line, sizeof(line), "%s  (A)", names[i]);
    text(line, 200, 56 + i * 34, i == optSel ? 0.85f : 0.7f, i == optSel ? rgba(255, 255, 140, 255) : WHITE, C2D_AlignCenter);
  }
  C2D_TargetClear(bottom, rgba(0x1A, 0x10, 0x2E, 255));
  C2D_SceneBegin(bottom);
  static const char *help[OPTION_COUNT] = {"Notes come from the top and the\nstrumline sits at the bottom.",
                                           "Pressing a key with no note\nis not counted as a miss.",
                                           "Move the notes if they feel early\nor late (positive: later).",
                                           "Bottom screen while playing:\nperformance numbers or the score.",
                                           "Plays every song by itself for\n25 s (about 35 min) and writes\nthe numbers to log.txt.\nSTART stops it."};
  text(help[optSel], BOT_W / 2, 60, 0.55f, WHITE, C2D_AlignCenter);
  if (optSel == 4 && perfTestSummary[0]) text(perfTestSummary, BOT_W / 2, 150, 0.5f, rgba(255, 255, 140, 255), C2D_AlignCenter);
  if (optSel == 4) text("During the test: R = next song, START = stop", BOT_W / 2, 175, 0.45f, rgba(200, 200, 200, 255), C2D_AlignCenter);
  drawBottomHint("Up/Down: choose   Left/Right/A: change   B: save");
}

// ------------------------------------------------------------------ results

// The game's ranks (Scoring.calculateRank) and the video and music of each.
typedef enum { RANK_LOSS, RANK_GOOD, RANK_GREAT, RANK_EXCELLENT, RANK_PERFECT } Rank;

static Rank rankOf(const ResultData *r)
{
  if (r->totalNotes == 0 || !r->cleared) return RANK_LOSS;
  if (r->sick == r->totalNotes) return RANK_PERFECT;
  // Scoring.tallyCompletion: (sick + good - missed) / total notes.
  float c = (float)(r->sick + r->good - r->misses) / r->totalNotes;
  return c >= 1.0f ? RANK_PERFECT : c >= 0.9f ? RANK_EXCELLENT : c >= 0.8f ? RANK_GREAT : c >= 0.6f ? RANK_GOOD : RANK_LOSS;
}

static const char *RANK_VIDEO[5] = {"loss", "good", "great", "excellent", "perfect"};
static const char *RANK_MUSIC[5] = {"resultsSHIT", "resultsNORMAL", "resultsNORMAL", "resultsEXCELLENT", "resultsPERFECT"};

static float resultsMs;
static bool resultsVideo;

static void resultsEnter(void)
{
  resultsMs = 0;
  Rank rank = rankOf(&lastResult);
  const char *who = lastResult.pico ? "pico" : "bf";
  char name[48], path[96];
  snprintf(path, sizeof(path), DATA "/music/%s%s.ogg", RANK_MUSIC[rank], lastResult.pico ? "-pico" : "");
  musicOn = false;
  if (audioOpen(0, path))
  {
    audioSetLoop(0, true);
    audioPlay();
  }
  snprintf(name, sizeof(name), "results-%s-%s", who, RANK_VIDEO[rank]);
  resultsVideo = cutsceneStartLoop(name, 4.0, false);
  atlasLoad(&art, DATA "/gfx", "resultsui"); // the numbers drawn over the video
}

// ResultState's numbers over the video (game px -> top screen: x 0.3125, 7.5 px down): a string of digit frames
// named <prefix><digit>, `step` game px apart.
static void resultDigits(const char *prefix, const char *digits, float x, float y, float step)
{
  for (int i = 0; digits[i]; i++)
  {
    char name[16];
    snprintf(name, sizeof(name), "%s%c", prefix, digits[i] == ' ' ? 'X' : digits[i]);
    int a = atlasFind(&art, name);
    if (a >= 0) atlasDrawFrame(&art, art.anims[a].frames[0], (x + step * i) * 0.3125f, y * 0.3125f + 7.5f, 0.7f, 1.0f);
  }
}

// TallyCounter: counts up over 0.5 s once its timer (0.3 s apart from 1.2 s) fires.
static int tallyAt(int value, int index)
{
  float t = (resultsMs / 1000.0f - (1.2f + 0.3f * index)) / 0.5f;
  if (t <= 0) return -1;
  return t >= 1 ? value : (int)(value * t);
}

static Scene resultsUpdate(float dt, u32 down)
{
  resultsMs += dt;
  if (resultsVideo) cutsceneUpdate(dt, 0);
  if (resultsMs > 500 && (down & (KEY_A | KEY_B | KEY_START)))
  {
    cutsceneStop();
    audioClose(0);
    Scene back = storyWeek >= 0 ? SCENE_STORY : SCENE_FREEPLAY;
    storyWeek = -1;
    return back;
  }
  return SCENE_RESULTS;
}

static void resultsDraw(void)
{
  ResultData *r = &lastResult;
  Rank rank = rankOf(r);
  C2D_TargetClear(top, rgba(0xFE, 0xCC, 0x5C, 255));
  C2D_SceneBegin(top);
  // The video holds the background, the character, the sound system, the RESULTS title, the tally labels and the
  // top bar; the numbers, the song and the difficulty go on top, where ResultState puts them.
  cutsceneDrawVideo(0, (TOP_H - 225) / 2.0f, TOP_W);
  (void)rank;
  char digits[16];
  static const char *tallyKey[7] = {"tw", "tw", "tsick", "tgood", "tbad", "tshit", "tmissed"};
  static const float tallyPos[7][2] = {{375, 150}, {375, 200}, {230, 277}, {210, 331}, {190, 385}, {220, 439}, {260, 493}};
  int tallyValue[7] = {r->sick + r->good + r->bad + r->shit, r->maxCombo, r->sick, r->good, r->bad, r->shit, r->misses};
  for (int i = 0; i < 7; i++)
  {
    int v = tallyAt(tallyValue[i], i);
    if (v < 0) continue;
    snprintf(digits, sizeof(digits), "%d", v);
    float x = tallyPos[i][0] - (i < 2 && tallyValue[0] >= 1000 ? 30 : 0);
    resultDigits(tallyKey[i], digits, x, tallyPos[i][1], 43);
  }
  // ResultScore at (35, 305) adds its digits at (x + 65 * i, y) to a sprite group, which adds its own position again:
  // they end up at (70 + 65 * i, 610), under the SCORE label. 10 digital digits, the unused ones dimmed.
  if (resultsMs > 37 * 1000.0f / 24)
  {
    char sd[12];
    snprintf(sd, sizeof(sd), "%10d", r->score > 0 ? r->score : 0);
    for (int i = 0; i < 10; i++)
      if (sd[i] == ' ') sd[i] = 'X';
    for (int i = 0; i < 10; i++)
    {
      char name[8];
      snprintf(name, sizeof(name), "s%s", sd[i] == 'X' ? "10" : (char[]){sd[i], 0});
      int a = atlasFind(&art, name);
      if (a >= 0) atlasDrawFrame(&art, art.anims[a].frames[0], (70 + 65 * i) * 0.3125f, 610 * 0.3125f + 7.5f, 0.7f, 1.0f);
    }
  }
  // ClearPercentCounter at (830, 290): counts from 36 below to the clear percentage over 58 / 24 s (quartOut), its
  // "CLEAR %" picture at its corner and the digits a row lower (+72), 72 apart (one digit one place right, three one
  // place left). Done, it fades out 0.75 s later over 0.5 s; then the small counter shows on the top bar.
  int target = r->totalNotes ? (int)(100.0f * (r->sick + r->good) / r->totalNotes + 0.5f) : 0;
  if (target > 100) target = 100;
  const float K = 0.3125f;
  float ct = (resultsMs / 1000.0f - 2.6f) / (58.0f / 24.0f);
  float after = (resultsMs / 1000.0f - 2.6f - 58.0f / 24.0f); // seconds since the count ended
  float bigAlpha = after < 0.75f ? 1.0f : fmaxf(0.0f, 1.0f - (after - 0.75f) / 0.5f);
  if (ct > 0 && bigAlpha > 0)
  {
    float e = ct >= 1 ? 1 : 1 - powf(1 - ct, 4);
    int from = target > 36 ? target - 36 : 0;
    snprintf(digits, sizeof(digits), "%d", ct >= 1 ? target : from + (int)((target - from) * e + 0.5f));
    int n = strlen(digits), off = n == 1 ? 1 : n == 3 ? -1 : 0;
    int pa = atlasFind(&art, "cpct");
    if (pa >= 0) atlasDrawFrame(&art, art.anims[pa].frames[0], 830 * K, 290 * K + 7.5f, 0.7f, bigAlpha);
    for (int i = 0; i < n; i++)
    {
      char name[8] = {'c', digits[i], 0};
      int a = atlasFind(&art, name);
      if (a >= 0) atlasDrawFrame(&art, art.anims[a].frames[0], (830 + 72 * (i + off)) * K, (290 + 72) * K + 7.5f, 0.7f, bigAlpha);
    }
  }
  // The top bar (ResultState): the difficulty at (555, 123), then the small clear percentage 60 to its right (its text
  // 40 in, the digits 32 apart from -24, 4 higher each) and the song's name 94 further, sliding down from above.
  char dn[24];
  snprintf(dn, sizeof(dn), "d%s", r->diff);
  int da = atlasFind(&art, dn);
  float dw = da >= 0 ? art.frames[art.anims[da].frames[0]].sub.width / K : 0;
  float barT = resultsMs / 1000.0f - 0.8f;
  float slide = barT <= 0 ? 1.0f : barT >= 0.5f ? 0.0f : powf(2.0f, -10.0f * barT / 0.5f); // expoOut from above
  float dy = -60.0f * slide;
  if (da >= 0) atlasDrawFrame(&art, art.anims[da].frames[0], 555 * K, 123 * K + 7.5f + dy, 0.7f, 1.0f);
  float sx = 555 + dw + 60, sy = 118;
  if (after >= 1.25f)
  {
    int pa = atlasFind(&art, "cpcts");
    if (pa >= 0) atlasDrawFrame(&art, art.anims[pa].frames[0], (sx + 40) * K, sy * K + 7.5f, 0.7f, 1.0f);
    snprintf(digits, sizeof(digits), "%d", target);
    int n = strlen(digits), off = n == 1 ? 1 : n == 3 ? -1 : 0;
    for (int i = 0; i < n; i++)
    {
      char name[8] = {'k', digits[i], 0};
      int a = atlasFind(&art, name);
      if (a >= 0) atlasDrawFrame(&art, art.anims[a].frames[0], (sx + 32 * (i + off) - 24) * K, (sy - 4 * (i + off)) * K + 7.5f, 0.7f, 1.0f);
    }
  }
  float tx = (sx + 94) * K, ts = 0.45f, tw = textWidth(r->title, ts);
  if (tw > TOP_W - 4 - tx) ts = fmaxf(0.28f, ts * (TOP_W - 4 - tx) / tw); // long names shrink to fit
  text(r->title, tx, 97 * K + 7.5f + dy, ts, WHITE, 0);
  C2D_TargetClear(bottom, rgba(0x1A, 0x10, 0x2E, 255));
  C2D_SceneBegin(bottom);
  char line[64];
  int shown = resultsMs < 1200 ? (int)(r->score * resultsMs / 1200) : r->score;
  snprintf(line, sizeof(line), "SCORE  %d", shown);
  text(line, 20, 8, 0.75f, WHITE, 0);
  snprintf(line, sizeof(line), "TOTAL NOTES  %d     MAX COMBO  %d", r->totalNotes, r->maxCombo);
  text(line, 20, 40, 0.5f, WHITE, 0);
  const char *names[5] = {"SICK", "GOOD", "BAD", "SHIT", "MISSED"};
  int values[5] = {r->sick, r->good, r->bad, r->shit, r->misses};
  static const u32 tint[5] = {0xFFFFDC82, 0xFF82FF82, 0xFF78DCFF, 0xFF64A0FF, 0xFF6E6EFF};
  for (int i = 0; i < 5; i++)
  {
    // The tallies count up one after another, like the game's.
    float t = (resultsMs - 300 - i * 150) / 500;
    if (t <= 0) continue;
    int v = t >= 1 ? values[i] : (int)(values[i] * t);
    snprintf(line, sizeof(line), "%s  %d", names[i], v);
    text(line, 30, 70 + i * 26, 0.6f, tint[i], 0);
  }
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
    case SCENE_CHARSELECT: charselectEnter(); break;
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
    case SCENE_CHARSELECT: return charselectUpdate(dt, down);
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
    case SCENE_CHARSELECT: charselectDraw(); break;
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

void menusSkipIntro(void)
{
  introDone = true;
}
