// Friday Night Funkin' V-Slice for the Nintendo 3DS: a small native engine that plays the game's own charts and
// audio with its scoring rules, using art baked from the official files by tools/convert_assets.py.
#include <3ds.h>
#include <citro2d.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <sys/stat.h>

#include "common.h"
#include "menus.h"
#include "play.h"
#include "stickers.h"

// Performance readout
static float fps, cpuMs, gpuMs;
static u32 frameCount;
static u64 fpsTick;

// Autotest (sdmc:/3ds/funkin3ds/autotest.txt), one of:
//   <song> <difficulty> <seconds>   plays the song with botplay and logs performance once a second
//   tour <seconds per screen>       walks every screen (title, menus, story, freeplay, a song, results, credits)
//   week <week id> <difficulty>     plays a whole story week with botplay
//   die <song> <difficulty>         plays without pressing anything: game over, retry, the song loads again
//   notes <song> <difficulty>       no botplay: 16 screenshots 33 ms apart as the first player note reaches its arrow
static enum { AT_NONE, AT_SONG, AT_TOUR, AT_WEEK, AT_DIE, AT_NOTES, AT_SUITE } autotest;
static float autotestSeconds;
static char autotestWeek[32];
static double autotestStart, sceneStart;
static int tourStep, weekStep;
static float worstCpu, sumFps, minFps = 1000;
static int fpsSamples;

// Saves both screens as one 400x480 BMP (top above bottom) in sdmc:/3ds/funkin3ds/shots/, from the frame buffers
// (BGR8, stored rotated: columns of 240 pixels). Used by the autotests.
static void saveScreenshot(const char *name)
{
  mkdir(WDATA "/shots", 0777);
  char path[96];
  snprintf(path, sizeof(path), WDATA "/shots/%s.bmp", name);
  FILE *f = fopen(path, "wb");
  if (!f) return;
  const int W = 400, H = 480, row = W * 3;
  u32 size = 54 + row * H;
  u8 hdr[54] = {'B', 'M'};
  memcpy(hdr + 2, &size, 4);
  hdr[10] = 54;
  hdr[14] = 40;
  memcpy(hdr + 18, &W, 4);
  memcpy(hdr + 22, &H, 4);
  hdr[26] = 1;
  hdr[28] = 24;
  fwrite(hdr, 1, 54, f);
  u8 *line = calloc(1, row);
  u16 fw, fh;
  u8 *topFb = gfxGetFramebuffer(GFX_TOP, GFX_LEFT, &fw, &fh);
  u8 *botFb = gfxGetFramebuffer(GFX_BOTTOM, GFX_LEFT, &fw, &fh);
  for (int y = H - 1; y >= 0; y--) // BMP rows go bottom-up
  {
    memset(line, 0, row);
    if (y < 240)
      for (int x = 0; x < 400; x++)
        memcpy(line + x * 3, topFb + (x * 240 + (239 - y)) * 3, 3);
    else
      for (int x = 0; x < 320; x++)
        memcpy(line + (x + 40) * 3, botFb + (x * 240 + (239 - (y - 240))) * 3, 3);
    fwrite(line, 1, row, f);
  }
  free(line);
  fclose(f);
}

static double nowMs(void)
{
  return svcGetSystemTick() / (double)CPU_TICKS_PER_MSEC;
}

static int splitFields(char *line, char **fields, int max)
{
  int n = 0;
  for (char *p = line; p && n < max;)
  {
    fields[n++] = p;
    p = strchr(p, '|');
    if (p) *p++ = 0;
  }
  return n;
}

static void loadLists(void)
{
  char line[512];
  char *fields[13];
  FILE *f = fopen(DATA "/songs.txt", "r");
  while (f && songCount < MAX_SONGS && fgets(line, sizeof(line), f))
  {
    line[strcspn(line, "\r\n")] = 0;
    int n = splitFields(line, fields, 13);
    if (n < 7) continue;
    SongInfo *s = &songs[songCount++];
    memset(s, 0, sizeof(*s));
    snprintf(s->id, sizeof(s->id), "%s", fields[0]);
    snprintf(s->name, sizeof(s->name), "%s", fields[1]);
    snprintf(s->player, sizeof(s->player), "%s", fields[3]);
    snprintf(s->opponent, sizeof(s->opponent), "%s", fields[4]);
    snprintf(s->gf, sizeof(s->gf), "%s", fields[5]);
    snprintf(s->stage, sizeof(s->stage), "%s", fields[6]);
    snprintf(s->variation, sizeof(s->variation), "%s", n > 7 ? fields[7] : "default");
    snprintf(s->base, sizeof(s->base), "%s", n > 8 ? fields[8] : fields[0]);
    snprintf(s->noteStyle, sizeof(s->noteStyle), "%s", n > 9 ? fields[9] : "funkin");
    for (char *tok = strtok(fields[2], ","); tok && s->diffCount < MAX_DIFFS; tok = strtok(NULL, ","))
      snprintf(s->diffs[s->diffCount++], sizeof(s->diffs[0]), "%s", tok);
    snprintf(s->artist, sizeof(s->artist), "%s", n > 10 ? fields[10] : "");
    s->bpm = n > 11 ? (float)atof(fields[11]) : 100;
    for (char *tok = n > 12 ? strtok(fields[12], ",") : NULL; tok; tok = strtok(NULL, ","))
    {
      char d[16];
      int r;
      if (sscanf(tok, "%15[^:]:%d", d, &r) != 2) continue;
      for (int k = 0; k < s->diffCount; k++)
        if (strcmp(s->diffs[k], d) == 0) s->rating[k] = (u8)r;
    }
  }
  if (f) fclose(f);

  // weeks.txt: id|name|#rrggbb|song,song|prop:x:y;prop:x:y
  f = fopen(DATA "/weeks.txt", "r");
  while (f && weekCount < MAX_WEEKS && fgets(line, sizeof(line), f))
  {
    line[strcspn(line, "\r\n")] = 0;
    int n = splitFields(line, fields, 5);
    if (n < 4) continue;
    WeekInfo *w = &weeks[weekCount++];
    memset(w, 0, sizeof(*w));
    snprintf(w->id, sizeof(w->id), "%s", fields[0]);
    snprintf(w->name, sizeof(w->name), "%s", fields[1]);
    unsigned rgb = 0xF9CF51;
    sscanf(fields[2], "#%x", &rgb);
    w->color = C2D_Color32((rgb >> 16) & 0xFF, (rgb >> 8) & 0xFF, rgb & 0xFF, 0xFF);
    for (char *tok = strtok(fields[3], ","); tok && w->songCount < MAX_WEEK_SONGS; tok = strtok(NULL, ","))
      snprintf(w->songs[w->songCount++], 32, "%s", tok);
    for (char *q = n > 4 ? fields[4] : NULL; q && *q;)
    {
      int k, x, y;
      if (sscanf(q, "%d:%d:%d", &k, &x, &y) == 3 && k >= 0 && k < 3)
      {
        w->propX[k] = x;
        w->propY[k] = y;
        if (k + 1 > w->propCount) w->propCount = k + 1;
      }
      q = strchr(q, ';');
      if (q) q++;
    }
  }
  if (f) fclose(f);
}

static void loadSounds(void)
{
  sfxScroll = sfxLoad(DATA "/sfx/scrollMenu.pcm");
  sfxConfirm = sfxLoad(DATA "/sfx/confirmMenu.pcm");
  sfxFav = sfxLoad(DATA "/sfx/fav.pcm");
  sfxUnfav = sfxLoad(DATA "/sfx/unfav.pcm");
  sfxCancel = sfxLoad(DATA "/sfx/cancelMenu.pcm");
  char p[64];
  for (int i = 0; i < 3; i++)
  {
    snprintf(p, sizeof(p), DATA "/sfx/missnote%d.pcm", i + 1);
    sfxMiss[i] = sfxLoad(p);
  }
  static const char *intro[4] = {"intro3", "intro2", "intro1", "introGo"};
  for (int i = 0; i < 4; i++)
  {
    snprintf(p, sizeof(p), DATA "/sfx/%s.pcm", intro[i]);
    sfxIntro[i] = sfxLoad(p);
    snprintf(p, sizeof(p), DATA "/sfx/%s-pixel.pcm", intro[i]);
    sfxIntroPixel[i] = sfxLoad(p);
  }
}

static void drawPlayBottom(void)
{
  const PlayStats *s = playStats();
  C2D_TargetClear(bottom, C2D_Color32(0x1A, 0x10, 0x2E, 255));
  C2D_SceneBegin(bottom);
  u32 white = C2D_Color32(255, 255, 255, 255), dim = C2D_Color32(180, 170, 210, 255);
  char line[200];
  snprintf(line, sizeof(line), "%s  (%s)%s", songs[playSong].name, playDiff, botplay ? "  BOTPLAY" : "");
  text(line, 10, 8, 0.6f, white, 0);
  int total = s->notesHit + s->misses;
  float acc = total ? (s->counts[0] + s->counts[1] * 0.75f + s->counts[2] * 0.5f + s->counts[3] * 0.25f) * 100.0f / total : 0;
  snprintf(line, sizeof(line), "Score %d   Combo %d (max %d)\nMisses %d   Accuracy %.1f%%\nSick %d  Good %d  Bad %d  Shit %d", s->score, s->combo,
           s->maxCombo, s->misses, acc, s->counts[0], s->counts[1], s->counts[2], s->counts[3]);
  text(line, 10, 32, 0.5f, white, 0);
  if (settings.perfInfo)
  {
    snprintf(line, sizeof(line), "Performance\n%.1f fps   CPU %.1f ms   GPU %.1f ms\nAudio decode %.1f%% of a core\nTextures %lu KB   Linear free %lu KB\nLoad %.0f ms",
             fps, cpuMs, gpuMs, audioDecodeUsecPerSec() / 10000.0f, (unsigned long)s->textureKB, (unsigned long)linearFreeKB(), s->loadMs);
    text(line, 10, 100, 0.45f, dim, 0);
  }
  else
  {
    // Player view: the two characters' icons and the score, big.
    drawPlayIcons(70, 150, 250, 150);
    snprintf(line, sizeof(line), "%d", s->score);
    text(line, 160, 140, 1.1f, white, C2D_AlignCenter);
    if (s->combo >= 10)
    {
      snprintf(line, sizeof(line), "%d combo", s->combo);
      text(line, 160, 176, 0.6f, C2D_Color32(255, 230, 120, 255), C2D_AlignCenter);
    }
  }
  text("D-pad / ABXY: notes   START: pause   SELECT: skip", 160, 222, 0.4f, dim, C2D_AlignCenter);
}

static Scene transitionFrom;

static void drawTransitionUnder(void)
{
  menuDraw(transitionFrom);
}

static Scene enterScene(Scene from, Scene to)
{
  gpuIdle(); // the screen being left may still be on the GPU: wait before its textures are freed
  sceneStart = nowMs();
  if (to == SCENE_PLAY)
  {
    // The stickers cover the menu while the song loads (not for a story week's next song or a retry).
    if (from != SCENE_PLAY)
    {
      transitionFrom = from;
      stickersCover(drawTransitionUnder);
      if (autotest) saveScreenshot("stickers");
    }
    menuExit();
    menusStopMusic();
    if (playSong >= 0 && playEnter(playSong, playDiff))
    {
      // A song that opens with a cutscene video: the video covers the screen, the stickers go now.
      if (playInCutscene())
      {
        gpuIdle();
        stickersRelease();
      }
      else
        stickersUncoverStart();
      return SCENE_PLAY;
    }
    logLine("could not start song %d", playSong);
    to = storyWeek >= 0 ? SCENE_STORY : SCENE_FREEPLAY;
  }
  if (from == SCENE_PLAY)
  {
    playExit();
    stickersRelease();
  }
  menuEnter(to);
  return to;
}

// Options > Performance test: every song (each version) in botplay for SUITE_SECONDS from its first beat, one
// "SUITE" line per song in log.txt (average and lowest FPS, worst CPU frame, textures, free memory).
#define SUITE_SECONDS 25
static int suiteIndex, suiteSongs, suiteBelow55, suiteLimit;
static bool suiteSkip; // R: on to the next song without waiting for the 25 s
static double suiteSongStart;
static float suiteWorstFps = 1000, suiteFpsTotal;
static char suiteWorstSong[32];

static void suiteBegin(Scene *scene)
{
  SongInfo *s = &songs[suiteIndex];
  const char *d = s->diffCount ? s->diffs[0] : "hard";
  for (int i = 0; i < s->diffCount; i++)
    if (strcmp(s->diffs[i], "hard") == 0 || strcmp(s->diffs[i], "erect") == 0) d = s->diffs[i];
  snprintf(playDiff, sizeof(playDiff), "%s", d);
  playSong = suiteIndex;
  sumFps = 0;
  fpsSamples = 0;
  minFps = 1000;
  worstCpu = 0;
  suiteSongStart = 0;
  *scene = enterScene(*scene, SCENE_PLAY);
}

static void suiteStart(Scene *scene)
{
  autotest = AT_SUITE;
  botplay = true;
  autotestStart = nowMs();
  suiteIndex = suiteSongs = suiteBelow55 = 0;
  suiteFpsTotal = 0;
  suiteWorstFps = 1000;
  suiteWorstSong[0] = 0;
  logLine("SUITE start: %d song versions, %d s each", songCount, SUITE_SECONDS);
  suiteBegin(scene);
}

static void suiteFinish(Scene *scene, bool stopped)
{
  autotest = AT_NONE;
  botplay = false;
  snprintf(perfTestSummary, sizeof(perfTestSummary), "%s %d songs: average %.1f fps\nlowest %.1f (%s)\n%d song(s) under 55 fps",
           stopped ? "Stopped after" : "Done,", suiteSongs, suiteSongs ? suiteFpsTotal / suiteSongs : 0, suiteWorstFps < 1000 ? suiteWorstFps : 0,
           suiteWorstSong, suiteBelow55);
  logLine("SUITE %s songs=%d avgFps=%.1f lowestFps=%.1f (%s) under55=%d", stopped ? "stopped" : "done", suiteSongs,
          suiteSongs ? suiteFpsTotal / suiteSongs : 0, suiteWorstFps, suiteWorstSong, suiteBelow55);
  *scene = enterScene(*scene, SCENE_OPTIONS);
}

// Called every frame while the suite runs: ends the current song after SUITE_SECONDS (or when it ended by itself).
static void suiteStep(Scene *scene)
{
  const PlayStats *s = playStats();
  if (*scene == SCENE_PLAY && s->started && suiteSongStart == 0) suiteSongStart = nowMs();
  bool over = *scene != SCENE_PLAY || (suiteSongStart > 0 && nowMs() - suiteSongStart > SUITE_SECONDS * 1000.0) || suiteSkip;
  if (!over) return;
  if (suiteSkip) logLine("SUITE skipped %s (R)", songs[suiteIndex].id);
  suiteSkip = false;
  float avg = fpsSamples ? sumFps / fpsSamples : 0;
  logLine("SUITE %s %s avgFps=%.1f minFps=%.1f worstCpu=%.2fms tex=%luKB linearFree=%luKB dead=%d", songs[suiteIndex].id, playDiff, avg,
          minFps < 1000 ? minFps : 0, worstCpu, (unsigned long)s->textureKB, (unsigned long)linearFreeKB(), s->dead);
  suiteSongs++;
  suiteFpsTotal += avg;
  if (avg < 55) suiteBelow55++;
  if (minFps < suiteWorstFps)
  {
    suiteWorstFps = minFps;
    snprintf(suiteWorstSong, sizeof(suiteWorstSong), "%s", songs[suiteIndex].id);
  }
  if (++suiteIndex >= (suiteLimit > 0 && suiteLimit < songCount ? suiteLimit : songCount))
  {
    suiteFinish(scene, false);
    return;
  }
  suiteBegin(scene);
}

static float shotAt[16];
static int shotCount, shotNext;

static void readAutotest(Scene *scene)
{
  FILE *at = fopen(WDATA "/autotest.txt", "r");
  if (!at) return;
  char a[32] = "", b[32] = "hard", c[16] = "", d[128] = "";
  int n = fscanf(at, "%31s %31s %15s %127s", a, b, c, d);
  fclose(at);
  if (n < 1) return;
  autotestStart = nowMs();
  botplay = true;
  if (strcmp(a, "suite") == 0) // the Options > Performance test, optionally on the first N songs only
  {
    suiteLimit = atoi(b);
    menusSkipIntro();
    suiteStart(scene);
    return;
  }
  if (strcmp(a, "tour") == 0)
  {
    autotest = AT_TOUR;
    autotestSeconds = atof(b) > 0 ? atof(b) : 4;
    return;
  }
  if (strcmp(a, "notes") == 0)
  {
    autotest = AT_NOTES;
    botplay = false;
    snprintf(playDiff, sizeof(playDiff), "%s", c[0] ? c : "hard");
    playSong = findSong(b);
    *scene = enterScene(*scene, SCENE_PLAY);
    return;
  }
  if (strcmp(a, "die") == 0)
  {
    autotest = AT_DIE;
    botplay = false;
    snprintf(playDiff, sizeof(playDiff), "%s", c[0] ? c : "hard");
    playSong = findSong(b);
    *scene = enterScene(*scene, SCENE_PLAY);
    return;
  }
  if (strcmp(a, "week") == 0)
  {
    menusSkipIntro();
    autotest = AT_WEEK;
    snprintf(autotestWeek, sizeof(autotestWeek), "%s", b);
    for (int d = 0; d < 3; d++)
      if (strcmp(diffName(d), c) == 0) diffSel = d;
    return;
  }
  snprintf(playDiff, sizeof(playDiff), "%s", b);
  autotest = AT_SONG;
  autotestSeconds = atof(c) > 0 ? atof(c) : 30;
  // Optional 4th field: song seconds to capture at ("28,48"), to compare with the original game's captures
  // (3ds/tools/compare_reference.py).
  shotCount = 0;
  for (char *tok = strtok(d, ","); tok && shotCount < 16; tok = strtok(NULL, ","))
    shotAt[shotCount++] = (float)atof(tok);
  playSong = findSong(a);
  *scene = enterScene(*scene, SCENE_PLAY);
}

// Scripted button presses for the autotests.
static u32 autotestInput(Scene scene, u32 down)
{
  double inScene = nowMs() - sceneStart;
  if (autotest == AT_TOUR)
  {
    static double lastPress = -1;
    if (lastPress < 0) lastPress = nowMs();
    if (nowMs() - lastPress < autotestSeconds * 1000) return down;
    lastPress = nowMs();
    char name[24];
    snprintf(name, sizeof(name), "tour-%02d-scene%d", tourStep, scene);
    saveScreenshot(name);
    static const u32 script[] = {
      KEY_A,                       // skip the intro
      KEY_A,                       // title -> main menu
      KEY_A,                       // story mode
      KEY_DOWN, KEY_DOWN,          // next weeks (loads their art)
      KEY_B,                       // main menu
      KEY_DOWN, KEY_A,             // freeplay (Boyfriend)
      KEY_DOWN,                    // Bopeebo
      KEY_Y, KEY_L, KEY_R,         // favourite (heart), the "fav" filter, back to ALL
      KEY_RIGHT, KEY_RIGHT,        // from normal to erect
      KEY_A,                       // play Bopeebo Erect
      KEY_SELECT,                  // skip to the results
      KEY_A,                       // freeplay
      KEY_X,                       // character select (the grid: Pico is left of Boyfriend)
      KEY_RIGHT, KEY_A,            // a locked cell: denied
      KEY_LEFT, KEY_LEFT, KEY_A,   // Pico
      KEY_A,                       // play the first Pico song
      KEY_SELECT, KEY_A,           // results, freeplay
      KEY_X, KEY_RIGHT, KEY_A,     // back to Boyfriend
      KEY_B,                       // main menu
      KEY_DOWN, KEY_A,             // options
      KEY_DOWN, KEY_DOWN, KEY_RIGHT, KEY_UP, KEY_UP, // note offset +5, back to the top
      KEY_B,                       // save, main menu
      KEY_DOWN, KEY_A,             // credits
      KEY_B,                       // main menu
      KEY_B,                       // title
    };
    if (tourStep < (int)(sizeof(script) / sizeof(script[0]))) return script[tourStep++];
    logLine("SUMMARY tour done");
    autotest = AT_NONE;
    return 0;
  }
  if (autotest == AT_SONG && scene == SCENE_PLAY && playTrainPassing())
  {
    static bool trainShot;
    if (!trainShot)
    {
      trainShot = true;
      saveScreenshot("train");
    }
  }
  if (autotest == AT_SONG && scene == SCENE_PLAY && playDopMs() >= 0)
  {
    // Pico (Pico Mix)'s doppelganger cutscene: one picture each time the camera moves.
    static const float at[4] = {2000, 5000, 7500, 11800};
    static int dopShot;
    if (dopShot < 4 && playDopMs() >= at[dopShot])
    {
      char name[16];
      snprintf(name, sizeof(name), "dop-%d", dopShot++);
      saveScreenshot(name);
    }
  }
  if (autotest == AT_NOTES && scene == SCENE_PLAY)
  {
    static int shots;
    static double lastShot;
    float target = playFirstPlayerNote() - 250;
    const PlayStats *ps = playStats();
    if (ps->songPos >= target && shots < 16 && nowMs() - lastShot >= 33)
    {
      char name[32];
      snprintf(name, sizeof(name), "notes-%02d-%05d", shots++, (int)ps->songPos);
      saveScreenshot(name);
      lastShot = nowMs();
    }
    if (shots >= 16)
    {
      logLine("SUMMARY notes captured around %.0f ms", target + 250);
      autotest = AT_NONE;
    }
  }
  if (autotest == AT_DIE)
  {
    static double deathSeen;
    static int phase;
    if (phase == 0 && playInDeath())
    {
      phase = 1;
      deathSeen = nowMs();
      logLine("game over reached at %.1fs", (nowMs() - autotestStart) / 1000.0);
    }
    if (phase == 1 && nowMs() - deathSeen > 6000)
    {
      saveScreenshot("death-loop");
      phase = 2;
      return KEY_A; // retry
    }
    if (phase == 2 && !playInDeath() && scene == SCENE_PLAY)
    {
      logLine("SUMMARY retry loaded the song again, linearFree=%luKB", (unsigned long)linearFreeKB());
      autotest = AT_NONE;
    }
    if (phase == 1 && nowMs() - deathSeen > 1200 && nowMs() - deathSeen < 1300) saveScreenshot("death-fall");
  }
  if (autotest == AT_WEEK)
  {
    if (inScene < 1500) return down;
    if (scene == SCENE_TITLE && weekStep == 0) return weekStep++, KEY_A;
    if (scene == SCENE_MAINMENU && weekStep == 1) return weekStep++, KEY_A;
    if (scene == SCENE_STORY && weekStep == 2)
    {
      for (int i = 0; i < weekCount; i++)
        if (strcmp(weeks[i].id, autotestWeek) == 0) storySelectWeek(i);
      return weekStep++, KEY_A;
    }
    if (scene == SCENE_PLAY && playInDialogue())
    {
      // Read each line for a moment, then A (the first A completes the line, the second goes on).
      static double lastA;
      static int dialogueShots;
      if (nowMs() - lastA > 1800)
      {
        lastA = nowMs();
        if (dialogueShots < 6)
        {
          char name[24];
          snprintf(name, sizeof(name), "dialogue-%d", dialogueShots++);
          saveScreenshot(name);
        }
        return KEY_A;
      }
    }
    if (scene == SCENE_RESULTS && inScene > 2500)
    {
      saveScreenshot("week-results");
      logLine("SUMMARY week=%s score=%d misses=%d notes=%d cleared=%d", autotestWeek, lastResult.score, lastResult.misses, lastResult.totalNotes,
              lastResult.cleared);
      autotest = AT_NONE;
    }
  }
  return down;
}

int main(void)
{
  osSetSpeedupEnable(true); // New 3DS: 804 MHz and the L2 cache
  APT_SetAppCpuTimeLimit(30);
  gfxInitDefault();
  C3D_Init(C3D_DEFAULT_CMDBUF_SIZE);
  C2D_Init(C2D_DEFAULT_MAX_OBJECTS * 2);
  C2D_Prepare();
  // citro2d sorts by depth and writes depth for every pixel of a quad, transparent ones included, so a sprite drawn
  // first at a higher depth would erase whatever comes later below it inside its whole rectangle (note splashes and
  // popups cutting notes in half). Fully transparent pixels are discarded instead.
  C3D_AlphaTest(true, GPU_GREATER, 0);
  top = C2D_CreateScreenTarget(GFX_TOP, GFX_LEFT);
  bottom = C2D_CreateScreenTarget(GFX_BOTTOM, GFX_LEFT);
  textBuf = C2D_TextBufNew(4096);
#ifdef ROMFS_DATA
  romfsInit(); // the installable / all-in-one version carries the game's data in its RomFS
#endif
  fontsInit(); // the game's own fonts (after the RomFS is mounted)
  mkdir("sdmc:/3ds", 0777);
  mkdir(WDATA, 0777); // scores, settings and logs
  remove(WDATA "/log.txt");
  bool audioOk = audioInit();
  loadLists();
  settingsLoad();
  if (audioOk) loadSounds();
  logLine("start songs=%d weeks=%d audio=%d linearFree=%luKB", songCount, weekCount, audioOk, (unsigned long)linearFreeKB());
  extern bool lowMemory;
  lowMemory = linearFreeKB() < 20 * 1024; // a song needs up to ~7 MB of textures plus audio and video buffers

  Scene scene = SCENE_TITLE;
  menuEnter(scene);
  sceneStart = nowMs();
  readAutotest(&scene);

  double last = nowMs();
  fpsTick = svcGetSystemTick();
  while (aptMainLoop())
  {
    hidScanInput();
    u32 down = hidKeysDown(), held = hidKeysHeld();
    if (autotest == AT_SUITE && (down & KEY_START))
    {
      suiteFinish(&scene, true); // START stops the performance test
      down = 0;
    }
    if (autotest == AT_SUITE && (down & KEY_R)) suiteSkip = true; // R: next song
    if (autotest) down = autotestInput(scene, down);
    double now = nowMs();
    float dt = (float)(now - last);
    last = now;
    if (dt > 100) dt = 100;

    Scene next = scene == SCENE_PLAY ? playUpdate(dt, down, held) : menuUpdate(scene, dt, down, held);
    if (next == SCENE_QUIT) break;
    if (next != scene) scene = enterScene(scene, next);
    if (perfTestRequested)
    {
      perfTestRequested = false;
      suiteStart(&scene);
    }
    else if (autotest == AT_SUITE)
      suiteStep(&scene);

    C2D_TextBufClear(textBuf);
    C3D_FrameBegin(C3D_FRAME_SYNCDRAW);
    if (scene == SCENE_PLAY)
    {
      playDraw();
      stickersDrawUncover(dt);
      if (playInDeath())
      {
        C2D_TargetClear(bottom, C2D_Color32(0, 0, 0, 255));
        C2D_SceneBegin(bottom);
        text("A: retry    B: exit", 160, 110, 0.6f, C2D_Color32(200, 200, 200, 255), C2D_AlignCenter);
      }
      else if (!playInCutscene())
        drawPlayBottom();
    }
    else
      menuDraw(scene);
    C3D_FrameEnd(0);

    cpuMs = C3D_GetProcessingTime();
    gpuMs = C3D_GetDrawingTime();
    frameCount++;
    u64 t = svcGetSystemTick();
    if (t - fpsTick >= SYSCLOCK_ARM11)
    {
      fps = frameCount * (float)SYSCLOCK_ARM11 / (t - fpsTick);
      frameCount = 0;
      fpsTick = t;
      const PlayStats *s = playStats();
      if (autotest && scene == SCENE_PLAY && s->started)
      {
        sumFps += fps;
        fpsSamples++;
        if (fps < minFps) minFps = fps;
      }
      if (autotest == AT_SONG && scene == SCENE_PLAY && s->started && ((int)((nowMs() - autotestStart) / 1000) % 10) == 0)
      {
        char name[48];
        snprintf(name, sizeof(name), "song-%s-%03d", songs[playSong].id, (int)((nowMs() - autotestStart) / 1000));
        saveScreenshot(name);
      }
      if (autotest == AT_WEEK && ((int)((nowMs() - autotestStart) / 1000) % 15) == 0)
      {
        char name[48];
        snprintf(name, sizeof(name), "week-%03d-scene%d", (int)((nowMs() - autotestStart) / 1000), scene);
        saveScreenshot(name);
      }
      if (autotest || settings.perfInfo) // also when playing by hand with Options > Performance info (real hardware)
        logLine("t=%.1fs scene=%d pos=%.0fms fps=%.1f cpu=%.2fms gpu=%.2fms decode=%.1f%% score=%d hit=%d miss=%d health=%.2f tex=%luKB linearFree=%luKB",
                (nowMs() - autotestStart) / 1000.0, scene, scene == SCENE_PLAY ? s->songPos : 0, fps, cpuMs, gpuMs, audioDecodeUsecPerSec() / 10000.0f, s->score,
                s->notesHit, s->misses, s->health, (unsigned long)(scene == SCENE_PLAY ? s->textureKB : menuTextureKB()), (unsigned long)linearFreeKB());
    }
    if (autotest == AT_SONG && scene == SCENE_PLAY && shotNext < shotCount && playStats()->songPos >= shotAt[shotNext] * 1000)
    {
      char name[64];
      // ref-<song>-<seconds>, or ref-<song>-<milliseconds>ms for a time between seconds
      if (shotAt[shotNext] == (int)shotAt[shotNext]) snprintf(name, sizeof(name), "ref-%s-%d", songs[playSong].id, (int)shotAt[shotNext]);
      else snprintf(name, sizeof(name), "ref-%s-%dms", songs[playSong].id, (int)(shotAt[shotNext] * 1000 + 0.5f));
      saveScreenshot(name);
      shotNext++;
    }
    if (autotest && scene == SCENE_PLAY && playStats()->started && cpuMs > worstCpu) worstCpu = cpuMs;
    if (autotest == AT_SONG && (nowMs() - autotestStart > autotestSeconds * 1000.0 || scene != SCENE_PLAY))
    {
      const PlayStats *s = playStats();
      logLine("SUMMARY avgFps=%.1f minFps=%.1f worstCpu=%.2fms decode=%.1f%% score=%d hit=%d miss=%d dead=%d", fpsSamples ? sumFps / fpsSamples : 0, minFps,
              worstCpu, audioDecodeUsecPerSec() / 10000.0f, s->score, s->notesHit, s->misses, s->dead);
      autotest = AT_NONE;
    }
  }

  if (scene == SCENE_PLAY) playExit();
  menuExit();
  menusStopMusic();
  audioExit();
  C2D_TextBufDelete(textBuf);
  C2D_Fini();
  C3D_Fini();
  gfxExit();
  return 0;
}
