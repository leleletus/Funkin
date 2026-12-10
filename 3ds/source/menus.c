// Menus: title, main menu, story mode, freeplay, credits and results, reduced from the game's own screens. Each
// screen loads its atlas when it is entered and frees it when it is left, so only one menu's art is in memory.
#include "menus.h"

#include "cutscene.h"

#include <ctype.h>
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

static Anim logo, gfDance;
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
  menuMusic();
}

static float flashMs = 1000;
static float promptBeatMs = 1000, promptConfirmMs = -1; // TitleState's Switch prompt: beat pulse, confirm bounce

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
  promptBeatMs += dt;
  if (promptConfirmMs >= 0) promptConfirmMs += dt;
  if (newBeat())
  {
    promptBeatMs = 0;
    animRestart(&logo);
    gfRight = !gfRight;
    animSet(&gfDance, &art, gfRight ? "danceRight" : "danceLeft");
  }
  animUpdate(&logo, dt);
  animUpdate(&gfDance, dt);
  if (confirmMs < 0 && (down & (KEY_A | KEY_START)))
  {
    promptConfirmMs = 0;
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
      {
        // TitleState.createCoolText: AtlasText BOLD, centred, at y = 200 + 60 * i (a long line is shrunk to fit).
        float k = fminf(1.0f, 390 / fmaxf(1, fontWidth(FONT_BOLD, coolText[i], 1.0f)));
        fontDraw(FONT_BOLD, coolText[i], 200, (200 + 60 * i) * 0.3125f + 7.5f, 0.5f, k, WHITE, 1.0f, C2D_AlignCenter);
      }
    }
    C2D_TargetClear(bottom, rgba(0, 0, 0, 255));
    C2D_SceneBegin(bottom);
    drawBottomHint("A: skip");
    return;
  }
  animDraw(&gfDance, 168, 14, 0.2f, 1.0f);
  animDraw(&logo, -12, -12, 0.3f, 1.0f);
  // TitleState's Switch prompt: "PRESS A TO BEGIN" in AtlasText BOLD, centred at 82 % of the height; on every beat it
  // goes to 1.05 and back in 0.2 s (circOut), on confirm to 1.25 in 0.15 s (bounceOut).
  float ps = 1.0f;
  if (promptConfirmMs >= 0)
  {
    float t = fminf(1, promptConfirmMs / 150.0f), b;
    if (t < 1 / 2.75f) b = 7.5625f * t * t;
    else if (t < 2 / 2.75f) t -= 1.5f / 2.75f, b = 7.5625f * t * t + 0.75f;
    else if (t < 2.5f / 2.75f) t -= 2.25f / 2.75f, b = 7.5625f * t * t + 0.9375f;
    else t -= 2.625f / 2.75f, b = 7.5625f * t * t + 0.984375f;
    ps = 1 + 0.25f * b;
  }
  else if (promptBeatMs < 200)
  {
    float t = promptBeatMs / 200.0f - 1;
    ps = 1.05f - 0.05f * sqrtf(1 - t * t); // circOut from 1.05 to 1.0
  }
  const char *prompt = "PRESS A TO BEGIN";
  float ph = fontHeight(FONT_BOLD, 1.0f);
  fontDraw(FONT_BOLD, prompt, 200, 0.82f * 720 * 0.3125f + 7.5f + ph * (1 - ps) / 2, 0.4f, ps, WHITE, 1.0f, C2D_AlignCenter);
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
static int rowCount, freeSel;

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

// FreeplayState: one difficulty for the whole list (DifficultySelector) and a letter filter (LetterSort); the list
// shows the songs that have that difficulty and whose name matches the filter.
static const char *FREE_DIFFS[5] = {"easy", "normal", "hard", "erect", "nightmare"};
static const char *FILTERS[12] = {"#", "fav", "ALL", "A-B", "C-D", "E-H", "I-L", "M-N", "O-R", "S", "T", "U-Z"};
#define FILTER_ALL 2
static int freeDiffIdx = 1, freeFilter = FILTER_ALL;
static int visible[MAX_ROWS + 1], visibleCount; // rows, -1 for the Random capsule
static float capScroll; // the capsules' position, easing towards the selection

static int rowVariant(int r, const char *diff)
{
  for (int d = 0; d < rows[r].diffCount; d++)
    if (strcmp(rows[r].diff[d], diff) == 0) return rows[r].variant[d];
  return -1;
}

// FreeplayLetter.regexLetters: "#" a name that does not start with a letter, "A-B" one starting with A or B...;
// "fav" the songs marked with the heart.
static bool filterMatch(const char *name, const char *id, int filter)
{
  if (filter == FILTER_ALL) return true;
  const char *f = FILTERS[filter];
  char c = (char)toupper((unsigned char)name[0]);
  if (strcmp(f, "#") == 0) return !isalpha((unsigned char)c);
  if (strcmp(f, "fav") == 0) return favGet(id);
  char lo = f[0], hi = f[1] == '-' ? f[2] : f[0];
  return c >= lo && c <= hi;
}

static bool diffAvailable(int d)
{
  for (int r = 0; r < rowCount; r++)
    if (rowVariant(r, FREE_DIFFS[d]) >= 0) return true;
  return false;
}

// Rebuilds the list for the difficulty and filter, keeping the selected song when it is still there.
static void buildVisible(void)
{
  const char *keep = visibleCount && freeSel < visibleCount && visible[freeSel] >= 0 ? rows[visible[freeSel]].base : NULL;
  char kept[32] = "";
  if (keep) snprintf(kept, sizeof(kept), "%s", keep);
  // SongMenuItem "Random" is always the first capsule.
  visibleCount = 0;
  visible[visibleCount++] = -1;
  for (int r = 0; r < rowCount; r++)
    if (rowVariant(r, FREE_DIFFS[freeDiffIdx]) >= 0 && filterMatch(songs[rows[r].variant[0]].name, rows[r].base, freeFilter))
      visible[visibleCount++] = r;
  freeSel = visibleCount > 1 ? 1 : 0; // the first song, else Random
  for (int i = 1; i < visibleCount; i++)
    if (strcmp(rows[visible[i]].base, kept) == 0) freeSel = i;
  capScroll = freeSel;
}

static Anim dj;
static bool djIntroDone;
static char djText[3][64];
static float freeMs;
// The song's preview (FreeplayState.playCurSongPreview): 0.5 s after the selection settles (the Switch build's
// delay), songs/<id>/preview.ogg fades in over 2 s to 70 % and loops.
static float previewWait = -1, previewMs = -1;

static void previewSchedule(void)
{
  previewWait = 500;
}

static void previewUpdate(float dt)
{
  if (previewWait >= 0 && (previewWait -= dt) < 0)
  {
    previewWait = -1;
    if (!visibleCount || visible[freeSel] < 0) return; // Random: no preview here
    int v = rowVariant(visible[freeSel], FREE_DIFFS[freeDiffIdx]);
    if (v < 0) return;
    char path[96];
    snprintf(path, sizeof(path), DATA "/songs/%s/preview.ogg", songs[v].id);
    menusStopMusic();
    if (audioOpen(0, path))
    {
      audioSetLoop(0, true);
      audioSetVolume(0, 0.0f);
      audioPlay();
      previewMs = 0;
      logLine("freeplay preview: %s", songs[v].id);
    }
    else
      logLine("freeplay preview: cannot open %s", path);
  }
  if (previewMs >= 0)
  {
    previewMs += dt;
    audioSetVolume(0, 0.7f * fminf(1, previewMs / 2000));
  }
}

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
  previewMs = -1;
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
  for (int d = 0; d < 5; d++)
    if (strcmp(FREE_DIFFS[d], diffName(diffSel)) == 0 && diffAvailable(d)) freeDiffIdx = d;
  if (!diffAvailable(freeDiffIdx))
    for (int d = 0; d < 5; d++)
      if (diffAvailable(d))
      {
        freeDiffIdx = d;
        break;
      }
  visibleCount = 0;
  buildVisible();
  previewSchedule();
}

static Scene freeplayUpdate(float dt, u32 down)
{
  freeMs += dt;
  animUpdate(&dj, dt);
  previewUpdate(dt);
  if (!djIntroDone && animDone(&dj))
  {
    animSet(&dj, &art, "djIdle");
    djIntroDone = true;
  }
  // The capsules ease to their places (SongMenuItem lerps towards targetPos).
  capScroll += (freeSel - capScroll) * (1 - powf(0.6f, dt * 60 / 1000.0f));
  if (confirmMs < 0)
  {
    if (visibleCount && (down & (KEY_DOWN | KEY_UP)))
    {
      freeSel = (freeSel + ((down & KEY_DOWN) ? 1 : visibleCount - 1)) % visibleCount;
      sfxPlay(sfxScroll, 0.6f);
      previewSchedule();
    }
    if (down & (KEY_LEFT | KEY_RIGHT)) // DifficultySelector: the next difficulty any song has
    {
      int step = (down & KEY_RIGHT) ? 1 : 4;
      for (int k = 0; k < 5; k++)
      {
        freeDiffIdx = (freeDiffIdx + step) % 5;
        if (diffAvailable(freeDiffIdx)) break;
      }
      buildVisible();
      sfxPlay(sfxScroll, 0.6f);
      previewSchedule();
    }
    if (down & (KEY_L | KEY_R)) // LetterSort
    {
      freeFilter = (freeFilter + ((down & KEY_R) ? 1 : 11)) % 12;
      buildVisible();
      sfxPlay(sfxScroll, 0.6f);
      previewSchedule();
    }
    if (visibleCount > 1 && (down & KEY_A))
    {
      // Random picks one of the listed songs.
      int row = visible[freeSel] >= 0 ? visible[freeSel] : visible[1 + rand() % (visibleCount - 1)];
      playSong = rowVariant(row, FREE_DIFFS[freeDiffIdx]);
      snprintf(playDiff, sizeof(playDiff), "%s", FREE_DIFFS[freeDiffIdx]);
      animSet(&dj, &art, "djConfirm");
      djIntroDone = true;
      startConfirm(SCENE_PLAY);
    }
    if (down & KEY_X)
    {
      sfxPlay(sfxConfirm, 0.5f);
      menusStopMusic();
      return SCENE_CHARSELECT;
    }
    if ((down & KEY_Y) && visibleCount > 1 && visible[freeSel] >= 0) // FreeplayState: the favourite key
    {
      const char *id = rows[visible[freeSel]].base;
      favToggle(id);
      sfxPlay(favGet(id) ? sfxFav : sfxUnfav, 1.0f);
      if (strcmp(FILTERS[freeFilter], "fav") == 0) buildVisible();
    }
  }
  if (confirmMs < 0 && (down & KEY_B))
  {
    sfxPlay(sfxCancel, 0.6f);
    menusStopMusic(); // the preview gives way to the menu music again
    return SCENE_MAINMENU;
  }
  return confirmTick(dt, SCENE_FREEPLAY, 1000);
}

// Draws the art3 picture <name> with its top-left offset at (x, y) in the game's 1280 x 720 units.
#define FP_K 0.3125f
static void fpPut(const char *name, float x, float y, float depth, float alpha, float scale)
{
  int a = atlasFind(&art3, name);
  if (a >= 0) atlasDrawFrameScaled(&art3, art3.anims[a].frames[0], x * FP_K, y * FP_K + 7.5f, depth, alpha, scale);
}

// SongMenuItem at the group position (x, y): capsule, pixel icon, name, BPM and difficulty rating.
static void drawCapsule(int row, float x, float y, bool selected, float depth)
{
  int cap = atlasFind(&art3, "capS");
  float capW = cap >= 0 ? art3.frames[art3.anims[cap].frames[0]].sub.width / (FP_K * 0.8f) : 600;
  if (row < 0) // the Random capsule: its name and the empty labels
  {
    fpPut(selected ? "capS" : "capU", x, y, depth, 1.0f, 1.0f);
    fontDraw(FONT_CAPSULE, "Random", (x + capW * 0.26f) * FP_K, (y + 45) * FP_K + 7.5f, depth + 0.002f, 1.0f, WHITE, selected ? 1.0f : 0.6f, 0);
    fpPut("bpmtext", x, y, depth + 0.001f, 1.0f, 1.0f);
    fpPut("difftext", x, y, depth + 0.001f, 1.0f, 1.0f);
    return;
  }
  int v = rowVariant(row, FREE_DIFFS[freeDiffIdx]);
  if (v < 0) return;
  const SongInfo *s = &songs[v];
  fpPut(selected ? "capS" : "capU", x, y, depth, 1.0f, 1.0f);
  // PixelatedIcon of the song's opponent: its id loses "-parts" until an icon exists (mom-car -> mom).
  char icon[40];
  snprintf(icon, sizeof(icon), "px%s", s->opponent);
  while (atlasFind(&art3, icon) < 0 && strrchr(icon, '-')) *strrchr(icon, '-') = 0;
  fpPut(icon, x, y, depth + 0.001f, 1.0f, 1.0f);
  fontDraw(FONT_CAPSULE, s->name, (x + capW * 0.26f) * FP_K, (y + 45) * FP_K + 7.5f, depth + 0.002f, 1.0f, WHITE, selected ? 1.0f : 0.6f, 0);
  fpPut("bpmtext", x, y, depth + 0.001f, 1.0f, 1.0f);
  fpPut("difftext", x, y, depth + 0.001f, 1.0f, 1.0f);
  if (favGet(rows[row].base)) fpPut("favHeart", x, y, depth + 0.002f, 1.0f, 1.0f);
  char digits[8], name[4];
  snprintf(digits, sizeof(digits), "%03d", (int)(s->bpm + 0.5f) % 1000);
  for (int i = 0; i < 3; i++)
  {
    snprintf(name, sizeof(name), "S%c", digits[i]);
    fpPut(name, x + 185 + i * 11, y + 88.5f, depth + 0.001f, 1.0f, 1.0f);
  }
  int rating = 0;
  for (int d = 0; d < s->diffCount; d++)
    if (strcmp(s->diffs[d], FREE_DIFFS[freeDiffIdx]) == 0) rating = s->rating[d];
  snprintf(digits, sizeof(digits), "%02d", rating % 100);
  for (int i = 0; i < 2; i++)
  {
    snprintf(name, sizeof(name), "B%c", digits[i]);
    fpPut(name, x + 466 + i * 30, y + 32, depth + 0.001f, 1.0f, 1.0f);
  }
}

static void freeplayDraw(void)
{
  C2D_TargetClear(top, rgba(0, 0, 0, 255));
  C2D_SceneBegin(top);
  bool pico = settings.character == 1;
  // Right: the background art; left: the backing card with its scrolling texts and the DJ (FreeplayState).
  int bg = atlasFind(&art, "bgArt");

  int card = atlasFind(&art, "card");
  if (card >= 0) atlasDrawFrame(&art, art.anims[card].frames[0], 0, 0, 0.15f, 1.0f);
  // Boyfriend: BackingCard's orange strip (orangeBackShit, y 440, 75 high, 0xFEDA00); Pico has no strip.
  if (!pico) C2D_DrawRectSolid(0, 440 * FP_K, 0.16f, 150, 75 * FP_K, rgba(0xFE, 0xDA, 0x00, 255));
  // backcard-bf.hxc's BGScrollingTexts (5by7): y, size, colour and speed (px per frame at 60 fps, + to the left);
  // they scroll inside the card only: GPU scissor (the top screen's buffer is 240x400, rotated, so screen x runs
  // along the buffer's height from its end).
  static const struct { int text; float y, size; u32 color; float speed; } SCROLL[6] = {
    {1, 160, 43, 0xFFF383, 6.8f}, {0, 220, 60, 0xFF9963, -3.8f}, {2, 285, 43, 0xFFFFFF, 3.5f},
    {0, 335, 60, 0xFF9963, -3.8f}, {1, 397, 43, 0xFFF383, 6.8f}, {0, 445, 60, 0xFEA400, -3.8f}};
  C2D_Flush();
  C3D_SetScissor(GPU_SCISSOR_NORMAL, 0, TOP_W - 150, TOP_H, TOP_W);
  if (pico)
  {
    // backcard-pico.hxc's FlxBackdrops: y, speed in px/s (+ to the right), alpha, flipped.
    static const struct { const char *anim; float y, speed, alpha; bool flip; } BANDS[4] = {
      {"picoLower", 200, 110, 0.39f, true}, {"picoLower", 406, -110, 1.0f, false}, {"picoTop", 80, -220, 1.0f, false},
      {"picoMiddle", 346, 220, 1.0f, false}};
    for (int i = 0; i < 4; i++)
    {
      int a = atlasFind(&art, BANDS[i].anim);
      if (a < 0) continue;
      int f = art.anims[a].frames[0];
      float w = art.frames[f].sub.width;
      float off = fmodf(freeMs / 1000.0f * BANDS[i].speed * FP_K, w);
      if (off < 0) off += w;
      for (float x = off - w; x < 150; x += w)
        atlasDrawFrameEx(&art, f, x, BANDS[i].y * FP_K, 0.17f, BANDS[i].flip ? -1.0f : 1.0f, 1.0f, BANDS[i].alpha);
    }
  }
  for (int i = 0; i < 6 && !pico; i++)
  {
    const char *t = djText[SCROLL[i].text];
    if (!t[0]) continue;
    float k = SCROLL[i].size / 48.0f, w = fontWidth(FONT_SCROLL, t, k) + 20;
    float off = fmodf(freeMs / (1000.0f / 60) * SCROLL[i].speed * FP_K, w);
    if (off < 0) off += w;
    u32 c = SCROLL[i].color;
    for (float x = -off; x < 150; x += w)
      fontDraw(FONT_SCROLL, t, x, SCROLL[i].y * FP_K + 7.5f, 0.17f, k, rgba((c >> 16) & 0xFF, (c >> 8) & 0xFF, c & 0xFF, 255), 1.0f, 0);
  }
  C2D_Flush();
  C3D_SetScissor(GPU_SCISSOR_DISABLE, 0, 0, 0, 0);
  // backingImage over the card and its texts (FreeplayState adds it after the backing card), at x = pinkBack.width
  // (524) * 0.74, full height, with AngleMask's diagonal edge baked in; the layout is centred in the 240 px (+7.5).
  if (bg >= 0) atlasDrawFrame(&art, art.anims[bg].frames[0], 524 * 0.74f * FP_K, 7.5f, 0.18f, 1.0f);
  float l, t, w, h;
  if (dj.anim >= 0 && atlasAnimBounds(&art, atlasFind(&art, "djIdle"), &l, &t, &w, &h)) animDraw(&dj, 75 - (l + w / 2), 238 - (t + h), 0.3f, 1.0f);
  // The capsules: SongMenuItem.intendedX / intendedY around the selection (x 270 + 60 sin(i), y 120 + i * (height
  // x 0.8 + 10)).
  int cap = atlasFind(&art3, "capS");
  float capH = cap >= 0 ? art3.frames[art3.anims[cap].frames[0]].sub.height / FP_K : 100;
  for (int i = 0; i < visibleCount; i++)
  {
    float idx = i - capScroll;
    if (idx < -2 || idx > 4) continue;
    drawCapsule(visible[i], 270 + 60 * sinf(idx), idx * (capH + 10) + 120, i == freeSel, 0.4f + 0.01f * (i == freeSel));
  }
  // The black band at the top (overhangStuff) with "FREEPLAY" and the OST's name (VCR OSD Mono, 48 px).
  C2D_DrawRectSolid(0, 0, 0.5f, TOP_W, 64 * FP_K + 7.5f, rgba(0, 0, 0, 255));
  fontDraw(FONT_VCR, "FREEPLAY", 8 * FP_K, 8 * FP_K + 7.5f, 0.51f, 1.5f, WHITE, 1.0f, 0);
  fontDraw(FONT_VCR, "OFFICIAL OST", (1280 - 8) * FP_K, 8 * FP_K + 7.5f, 0.51f, 1.5f, WHITE, 1.0f, C2D_AlignRight);
  // charSelectHint: 5by7 32 px, 0x5F5F5F, centred in (-40, 18, 1264 wide), alpha 0.3-0.9 with sin(t * 2).
  fontDraw(FONT_SCROLL, "Press [ X ] to change characters", (-40 + 1264 / 2.0f) * FP_K, 18 * FP_K + 7.5f, 0.51f, 32.0f / 48.0f,
           0x5F5F5F, 0.3f + 0.6f * (sinf(freeMs / 1000.0f * 2) + 1) / 2, C2D_AlignCenter);
  // LetterSort at (400, 75): five letters 80 apart (the sides at 0.8 and darker), separators and arrows.
  for (int i = 0; i < 5; i++)
  {
    char name[8];
    snprintf(name, sizeof(name), "L%s", FILTERS[(freeFilter + i - 2 + 12) % 12]);
    fpPut(name, 400 + 25 + i * 80, 75 + 25, 0.52f, i == 2 ? 1.0f : 1.0f - fabsf(i - 2) / 6, i == 2 ? 1.0f : 0.8f);
    if (i < 4) fpPut("sep", 400 + i * 80 + 60, 75 + 20, 0.52f, 0.7f, 1.0f);
  }
  int mini = atlasFind(&art3, "mini");
  if (mini >= 0)
  {
    const AtlasFrame *fr = &art3.frames[art3.anims[mini].frames[0]];
    atlasDrawFrameXY(&art3, art3.anims[mini].frames[0], (400 - 20) * FP_K + fr->sub.width, (75 + 15) * FP_K + 7.5f, 0.52f, -1.0f, 1.0f);
    fpPut("mini", 400 + 380, 75 + 15, 0.52f, 1.0f, 1.0f);
  }
  if (visibleCount && visible[freeSel] >= 0)
  {
    int v = rowVariant(visible[freeSel], FREE_DIFFS[freeDiffIdx]);
    const SongInfo *s = &songs[v];
    const char *d = FREE_DIFFS[freeDiffIdx];
    char name[24];
    // The top right: HIGH SCORE (1280 - 420, 70), its digital numbers (1280 - 353, 60), the clear box
    // (1280 - 115, 65) and the clear percentage (1280 - 95, 87).
    fpPut("hs", 1280 - 420, 70, 0.55f, 1.0f, 1.0f);
    char digits[12];
    snprintf(digits, sizeof(digits), "%07d", scoreGet(s->id, d) % 10000000);
    for (int i = 0; digits[i]; i++)
    {
      snprintf(name, sizeof(name), "n%c", digits[i]);
      fpPut(name, 1280 - 353 + i * 45, 60, 0.55f, 1.0f, 0.4f); // ScoreNum: 45 apart at 0.4
    }
    fpPut("clearbox", 1280 - 115, 65, 0.55f, 1.0f, 1.0f);
    snprintf(digits, sizeof(digits), "%d", scoreClear(s->id, d));
    float cx = 1280 - 95 + (strlen(digits) == 1 ? 15 : 0);
    for (int i = 0; digits[i]; i++)
    {
      snprintf(name, sizeof(name), "c%c", digits[i]);
      fpPut(name, cx + i * 30, 87, 0.56f, 1.0f, 1.0f);
    }
    // DifficultySelector: the difficulty picture with its corner at (90, 80) at full size (the frames are centred),
    // the arrows at (20, 70) and (325, 70), the right one mirrored in place.
    snprintf(name, sizeof(name), "d%s", d);
    int da = atlasFind(&art3, name);
    if (da >= 0)
    {
      const AtlasFrame *fr = &art3.frames[art3.anims[da].frames[0]];
      atlasDrawFrame(&art3, art3.anims[da].frames[0], 90 * FP_K + fr->sub.width / 2.0f, 80 * FP_K + 7.5f + fr->sub.height / 2.0f, 0.56f, 1.0f);
    }
    int ar = atlasFind(&art3, "arrow");
    if (ar >= 0)
    {
      atlasDrawFrameEx(&art3, art3.anims[ar].frames[0], 20 * FP_K, 70 * FP_K + 7.5f, 0.55f, 1.0f, 1.0f, 1.0f);
      atlasDrawFrameEx(&art3, art3.anims[ar].frames[0], 325 * FP_K, 70 * FP_K + 7.5f, 0.55f, -1.0f, 1.0f, 1.0f);
    }
    // DifficultyDot (refreshDots): one per difficulty, 30 apart, centred on 260 - 14.7 (n - 1), at y 170; white when
    // selected, grey otherwise; purple for Erect and Nightmare; nearly black at 33 % when the song does not have it.
    int sep = atlasFind(&art3, "sep");
    if (sep >= 0 && visible[freeSel] >= 0)
    {
      float groupX = 260 - 14.7f * 4;
      tintMultBegin(art3.frames[art3.anims[sep].frames[0]].image);
      for (int i = 0; i < 5; i++)
      {
        bool night = i >= 3, has = rowVariant(visible[freeSel], FREE_DIFFS[i]) >= 0, sel = i == freeDiffIdx;
        u32 c = !has ? 0x121212 : night ? (sel ? 0xC28AFF : 0x34296A) : (sel ? 0xFAFAFA : 0x484848);
        C2D_ImageTint tint;
        C2D_PlainImageTint(&tint, rgba((c >> 16) & 255, (c >> 8) & 255, c & 255, has ? 255 : 84), 1.0f);
        const AtlasFrame *fr = &art3.frames[art3.anims[sep].frames[0]];
        C2D_DrawImageAt(fr->image, (groupX + 30 * i - 75) * FP_K + fr->left, 170 * FP_K + 7.5f + fr->top, 0.56f, &tint, 1.0f, 1.0f);
      }
      tintMultEnd();
    }
    // AlbumRoll: the song's album cover and title at the bottom right.
    for (int i = 0; i < albumCount; i++)
      if (strcmp(albumSong[i], s->base) == 0)
      {
        snprintf(name, sizeof(name), "a%s", albumName[i]);
        int aa = atlasFind(&art3, name);
        if (aa >= 0) atlasDrawFrame(&art3, art3.anims[aa].frames[0], 272, 70, 0.45f, 1.0f);
        snprintf(name, sizeof(name), "t%s", albumName[i]);
        int ta = atlasFind(&art3, name);
        if (ta >= 0) atlasDrawFrame(&art3, art3.anims[ta].frames[0], 270, 160, 0.46f, 1.0f);
        break;
      }
  }
  // Bottom screen: the list is the top screen's capsules; here only the selected song and the controls.
  C2D_TargetClear(bottom, rgba(0x1A, 0x10, 0x2E, 255));
  C2D_SceneBegin(bottom);
  if (visibleCount && visible[freeSel] >= 0)
  {
    const SongInfo *s = &songs[rowVariant(visible[freeSel], FREE_DIFFS[freeDiffIdx])];
    fontDraw(FONT_CAPSULE, s->name, BOT_W / 2, 40, 0.4f, 1.2f, WHITE, 1.0f, C2D_AlignCenter);
    char line[96];
    if (s->artist[0])
    {
      snprintf(line, sizeof(line), "by %s", s->artist);
      fontDraw(FONT_VCR, line, BOT_W / 2, 80, 0.4f, 1.0f, WHITE, 1.0f, C2D_AlignCenter);
    }
    snprintf(line, sizeof(line), "%s   %s   %.0f BPM", FREE_DIFFS[freeDiffIdx], FILTERS[freeFilter], s->bpm);
    fontDraw(FONT_VCR, line, BOT_W / 2, 110, 0.4f, 1.0f, WHITE, 0.8f, C2D_AlignCenter);
  }
  else
    fontDraw(FONT_VCR, visibleCount > 1 ? "Random song" : "No songs here", BOT_W / 2, 80, 0.4f, 1.0f, WHITE, 1.0f, C2D_AlignCenter);
  // Two lines: one did not fit in the 320 px of the bottom screen.
  text("A: play   Left/Right: difficulty   L/R: letters", BOT_W / 2, 206, 0.42f, rgba(200, 190, 230, 255), C2D_AlignCenter);
  drawBottomHint("Y: favourite   X: character   B: back");
}

// ------------------------------------------------------------------ character select

// CharSelectSubState: the stage with GF on the speakers and the chosen player, the CHOOSE banner, the 3x3 grid (the
// players at their charSelect.position: Pico 3, Boyfriend 4; a lock elsewhere), the cursor and the nametag, at the
// top screen's scale from the converter's pieces (bake_charselect).
#define CS_K 0.3125f
#define CS_TOP 24.0f
static const int CS_PLAYER_CELL[2] = {4, 3}; // settings.character 0 = Boyfriend, 1 = Pico
static int charSel, csCell;
static float charMs, csCursorX, csCursorY;
static Anim csGf, csPlayer;

static void csCellTarget(int cell, float *x, float *y)
{
  // CharSelectSubState.cursorLocIntended: 110 px per column/row around the screen centre, offset (-16, -48).
  int cursor = atlasFind(&art, "cursor");
  float w = cursor >= 0 ? art.frames[art.anims[cursor].frames[0]].sub.width / CS_K : 0;
  float h = cursor >= 0 ? art.frames[art.anims[cursor].frames[0]].sub.height / CS_K : 0;
  *x = (110 * (cell % 3 - 1) + 640 - w / 2 - 16) * CS_K;
  *y = (110 * (cell / 3 - 1) + 360 - h / 2 - 48 + CS_TOP) * CS_K;
}

static void csShowPlayer(int character)
{
  charSel = character;
  animSet(&csPlayer, &art, character ? "pico" : "bf");
}

static void charselectEnter(void)
{
  atlasLoad(&art, DATA "/gfx", "charselect");
  animSet(&csGf, &art, "gf");
  csShowPlayer(settings.character);
  csCell = CS_PLAYER_CELL[settings.character];
  csCellTarget(csCell, &csCursorX, &csCursorY);
  charMs = 0;
  menuMusic();
}

static Scene charselectUpdate(float dt, u32 down)
{
  charMs += dt;
  animUpdate(&csGf, dt);
  animUpdate(&csPlayer, dt);
  float tx, ty;
  csCellTarget(csCell, &tx, &ty);
  float ease = 1 - powf(0.001f, dt / 1000); // cursors.lerpToLocation
  csCursorX += (tx - csCursorX) * ease;
  csCursorY += (ty - csCursorY) * ease;
  if (confirmMs < 0)
  {
    int col = csCell % 3, row = csCell / 3;
    if (down & KEY_LEFT) col = (col + 2) % 3;
    if (down & KEY_RIGHT) col = (col + 1) % 3;
    if (down & KEY_UP) row = (row + 2) % 3;
    if (down & KEY_DOWN) row = (row + 1) % 3;
    if (row * 3 + col != csCell)
    {
      csCell = row * 3 + col;
      sfxPlay(sfxScroll, 0.6f);
      for (int c = 0; c < 2; c++)
        if (CS_PLAYER_CELL[c] == csCell && c != charSel) csShowPlayer(c);
    }
    bool locked = csCell != CS_PLAYER_CELL[0] && csCell != CS_PLAYER_CELL[1];
    if (down & KEY_A)
    {
      if (locked)
        sfxPlay(sfxCancel, 0.6f); // cursors.deny()
      else
      {
        settings.character = charSel;
        settingsSave();
        freeSel = 0;
        freeFilter = FILTER_ALL;
        startConfirm(SCENE_FREEPLAY);
      }
    }
    if (down & KEY_B)
    {
      sfxPlay(sfxCancel, 0.6f);
      return SCENE_FREEPLAY;
    }
  }
  return confirmTick(dt, SCENE_CHARSELECT, 700);
}

static void csPut(const char *name, float x, float y, float depth)
{
  int a = atlasFind(&art, name);
  if (a >= 0) atlasDrawFrame(&art, art.anims[a].frames[0], x, y, depth, 1.0f);
}

static void charselectDraw(void)
{
  C2D_TargetClear(top, rgba(0, 0, 0, 255));
  C2D_SceneBegin(top);
  csPut("back", 0, 0, 0.1f);
  animDraw(&csGf, 0, 0, 0.2f, 1.0f);
  animDraw(&csPlayer, 0, 0, 0.21f, 1.0f);
  csPut("speakers", 0, 0, 0.3f);
  // foregroundBlur multiplies what is under it; the CHOOSE glow is added.
  C2D_Flush();
  C3D_AlphaBlend(GPU_BLEND_ADD, GPU_BLEND_ADD, GPU_DST_COLOR, GPU_ONE_MINUS_SRC_ALPHA, GPU_ZERO, GPU_ONE);
  csPut("fgBlur", 0, 0, 0.31f);
  C2D_Flush();
  C3D_AlphaBlend(GPU_BLEND_ADD, GPU_BLEND_ADD, GPU_SRC_ALPHA, GPU_ONE, GPU_SRC_ALPHA, GPU_ONE);
  csPut("chooseBacking", 0, 0, 0.32f);
  C2D_Flush();
  C3D_AlphaBlend(GPU_BLEND_ADD, GPU_BLEND_ADD, GPU_SRC_ALPHA, GPU_ONE_MINUS_SRC_ALPHA, GPU_SRC_ALPHA, GPU_ONE_MINUS_SRC_ALPHA);
  csPut("choose", 0, 0, 0.33f);
  for (int i = 0; i < 9; i++)
  {
    float gx = (450 + (i % 3) * 107) * CS_K, gy = (120 + (i / 3) * 127 + CS_TOP) * CS_K;
    char name[24];
    int c = i == CS_PLAYER_CELL[0] ? 0 : i == CS_PLAYER_CELL[1] ? 1 : -1;
    if (c >= 0)
    {
      snprintf(name, sizeof(name), "icon-%s%s", c ? "pico" : "bf", i == csCell ? "-sel" : "");
      csPut(name, gx + 64 * CS_K, gy + 64 * CS_K, 0.4f);
    }
    else
    {
      snprintf(name, sizeof(name), "lock%d", i);
      csPut(name, gx, gy, 0.4f);
    }
  }
  csPut("cursor", csCursorX, csCursorY, 0.45f);
  csPut(charSel ? "tag-pico" : "tag-boyfriend", 0, 0, 0.46f);
  C2D_TargetClear(bottom, rgba(0x1A, 0x10, 0x2E, 255));
  C2D_SceneBegin(bottom);
  bool locked = csCell != CS_PLAYER_CELL[0] && csCell != CS_PLAYER_CELL[1];
  text(locked ? "Locked." : charSel ? "Pico's remixes of the weeks\nand Weekend 1." : "Boyfriend's songs, with the\nErect and Nightmare remixes.", BOT_W / 2, 80, 0.55f, WHITE,
       C2D_AlignCenter);
  drawBottomHint("D-Pad: move   A: confirm   B: back");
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

// ResultState's top bar marquee (resultsBarDraw): since the cycle started / since it started scrolling (-1: not yet).
static float barCycleMs = -1, barScrollMs = -1;
static bool barFirstCycle = true;

static void resultsEnter(void)
{
  resultsMs = 0;
  barCycleMs = 0;
  barScrollMs = -1;
  barFirstCycle = true;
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

// ResultState's top bar marquee (see resultsDraw): one cycle = slide in, wait, scroll until the name is past x 100.

static void resultsBarDraw(const ResultData *r, int target, float K)
{
  const float angle = -4.4f, rad = angle * (float)M_PI / 180, smallShowsAt = 95.0f / 24 * 1000;
  float now = resultsMs;
  // Scrolling starts 2.5 s after the small percentage shows (first cycle, at full speed) or 3 s after a new cycle.
  if (barScrollMs < 0 && (barFirstCycle ? now >= smallShowsAt + 2500 : barCycleMs >= 3000)) barScrollMs = 0;
  char dn[24];
  snprintf(dn, sizeof(dn), "d%s", r->diff);
  int da = atlasFind(&art, dn);
  float dw = da >= 0 ? art.frames[art.anims[da].frames[0]].sub.width / K : 0;
  const float spacing = -15;
  float nameW = fontWidthSpaced(FONT_RESULTS, r->title, 1.0f / K, spacing * K); // game px (the font is baked x K)
  // Distance scrolled (game px): 60 px/s, ramped up over 0.7 s (quadIn) except on the first cycle.
  float dist = 0;
  if (barScrollMs >= 0)
  {
    float t = barScrollMs / 1000.0f;
    dist = barFirstCycle ? 60 * t : (t < 0.7f ? 60 * t * t * t / (3 * 0.49f) : 60 * (0.7f / 3 + (t - 0.7f)));
  }
  float dx = -cosf(rad) * dist, dy = -sinf(rad) * dist;
  float diffX = 555 + dx, smallX = 555 + dw + 60 + dx, nameX = smallX + 94;
  if (barScrollMs >= 0 && nameX + nameW < 100)
  {
    barFirstCycle = false; // timerThenSongName(): down again, scroll in 3 s
    barCycleMs = 0;
    barScrollMs = -1;
    return;
  }
  // Slide down from above: expoOut over 0.5 s after each item's delay.
  #define SLIDE(delay, h) ({ float st = (barCycleMs - (delay)) / 500.0f; st <= 0 ? -(h) : st >= 1 ? 0.0f : -(h) * powf(2.0f, -10 * st); })
  float fudge = -(nameW * 0.5f) * sinf(rad) - 10;
  float diffY = 123 + dy + SLIDE(800, 160), smallY = 118 + dy + SLIDE(850, 160), nameY = 98 - fudge + dy + SLIDE(900, 200);
  #undef SLIDE
  // FlxRect clips at x 520: only the bar's right part shows them (the buffer is rotated: screen x runs from its end).
  C2D_Flush();
  C3D_SetScissor(GPU_SCISSOR_NORMAL, 0, 0, TOP_H, TOP_W - (int)(520 * K));
  if (da >= 0) atlasDrawFrame(&art, art.anims[da].frames[0], diffX * K, diffY * K + 7.5f, 0.7f, 1.0f);
  if (now >= smallShowsAt)
  {
    int pa = atlasFind(&art, "cpcts");
    if (pa >= 0) atlasDrawFrame(&art, art.anims[pa].frames[0], (smallX + 40) * K, smallY * K + 7.5f, 0.7f, 1.0f);
    char digits[8];
    snprintf(digits, sizeof(digits), "%d", target);
    int n = strlen(digits), off = n == 1 ? 1 : n == 3 ? -1 : 0;
    for (int i = 0; i < n; i++)
    {
      char name[8] = {'k', digits[i], 0};
      int a = atlasFind(&art, name);
      if (a >= 0) atlasDrawFrame(&art, art.anims[a].frames[0], (smallX + 32 * (i + off) - 24) * K, (smallY - 4 * (i + off)) * K + 7.5f, 0.7f, 1.0f);
    }
  }
  fontDrawTurned(FONT_RESULTS, r->title, nameX * K, nameY * K + 7.5f, 0.7f, 1.0f, spacing * K, angle, 1.0f);
  C2D_Flush();
  C3D_SetScissor(GPU_SCISSOR_DISABLE, 0, 0, 0, 0);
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
  if (barCycleMs >= 0) barCycleMs += dt;
  if (barScrollMs >= 0) barScrollMs += dt;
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
  // startRankTallySequence runs at 37 / 24 s.
  float ct = (resultsMs / 1000.0f - 37.0f / 24) / (58.0f / 24.0f);
  float after = (resultsMs / 1000.0f - 37.0f / 24 - 58.0f / 24.0f); // seconds since the count ended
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
  // The top bar (ResultState): the difficulty at (555, 123), the small clear percentage 60 to its right (its text 40
  // in, the digits 32 apart from -24, 4 higher each) and "<song> by <artist>" 94 further, in the results lettering
  // (49 x 61 cells, letterSpacing -15, turned -4.4 degrees). timerThenSongName slides them down from above (0.8,
  // 0.85, 0.9 s, 0.5 s expoOut); they scroll together at 60 px/s along the angle, cut at x 520 (the masks), from
  // 2.5 s after the small percentage shows (95 / 24 s); once the name is past x 100 they come down again and start
  // scrolling 3 s later, speeding up over 0.7 s (quadIn).
  resultsBarDraw(r, target, K);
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
