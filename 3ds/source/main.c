// Friday Night Funkin' V-Slice for the Nintendo 3DS: a small native engine that plays the game's own charts and
// audio with its scoring rules (PBOT1), using art baked from the official files by tools/convert_assets.py.
#include <3ds.h>
#include <citro2d.h>
#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "atlas.h"
#include "audio.h"
#include "chart.h"

#define DATA "sdmc:/3ds/funkin3ds"
#define TOP_W 400
#define TOP_H 240
#define BOT_W 320
#define MAX_SONGS 64
#define MAX_PROPS 16

// Gameplay constants from the game (funkin.util.Constants, funkin.play.scoring.Scoring).
#define HIT_WINDOW 160.0f
#define PIXELS_PER_MS (0.45f * 400.0f / 1280.0f) // 0.45 px/ms at 1280x720, on a 400 px wide screen
#define HEALTH_MAX 2.0f
#define SCORE_HOLD_PER_SEC 250.0f
#define HEALTH_HOLD_PER_SEC (0.06f * HEALTH_MAX)
#define HEALTH_MISS (-0.04f * HEALTH_MAX)

static const char *DIR_NAMES[4] = {"Left", "Down", "Up", "Right"};
static const char *SING[4] = {"singLEFT", "singDOWN", "singUP", "singRIGHT"};
static const u32 LANE_KEYS[4] = {KEY_DLEFT | KEY_Y, KEY_DDOWN | KEY_B, KEY_DUP | KEY_X, KEY_DRIGHT | KEY_A};

typedef struct
{
  char id[32], name[48], diffs[48], player[24], opponent[24], gf[24], stage[32];
} SongInfo;

typedef struct
{
  Atlas atlas;
  bool loaded;
  float x, y, camOffX, camOffY;
  int z, anim, frame, idleHeight;
  float animMs, singUntil;
  bool danceRight, singing;
  int idle, danceL, danceR, sing[4], miss[4], hey;
} Character;

typedef struct
{
  int frame, x, y, z;
  float scrollX, scrollY;
} Prop;

typedef struct
{
  const char *rating;
  int combo;
  float age;
} Popup;

static C3D_RenderTarget *top, *bottom;
static C2D_TextBuf textBuf;
static Atlas hud;
static SongInfo songs[MAX_SONGS];
static int songCount, songSel, diffSel = 1;

// Song state
static Chart chart;
static Atlas stageAtlas;
static Prop props[MAX_PROPS];
static int propCount;
static Character chars[3]; // 0 player, 1 opponent, 2 girlfriend
static float camX, camY, camTargetX, camTargetY;
static double songPos;
static u64 startTick;
static bool audioStarted, paused, dead, finished, hasVoices;
static int score, combo, maxCombo, misses, counts[4], notesHit;
static float health;
static float strumConfirm[8];
static bool strumPressed[4];
static Popup popup;
static u32 nextNote, nextEvent;
static int lastBeat;
static double lastAudioPos;
static u64 lastAudioTick;
static float loadMs;
static char status[96];

// Autotest (sdmc:/3ds/funkin3ds/autotest.txt: "<song> <difficulty> <seconds>"): plays with botplay and logs
// performance once a second to log.txt, then quits.
static bool botplay, autotest;
static float autotestSeconds;
static FILE *logFile;

// Performance readout
static float fps, cpuMs, gpuMs;
static u32 frameCount;
static u64 fpsTick;

static double nowMs(void)
{
  return svcGetSystemTick() / (double)CPU_TICKS_PER_MSEC;
}

static void text(const char *s, float x, float y, float size, u32 color, u32 flags)
{
  C2D_Text t;
  C2D_TextParse(&t, textBuf, s);
  C2D_TextOptimize(&t);
  C2D_DrawText(&t, C2D_WithColor | flags, x, y, 0.9f, size, size, color);
}

// ------------------------------------------------------------------ songs list

static void loadSongList(void)
{
  FILE *f = fopen(DATA "/songs.txt", "r");
  if (!f) return;
  char line[256];
  while (songCount < MAX_SONGS && fgets(line, sizeof(line), f))
  {
    line[strcspn(line, "\r\n")] = 0;
    SongInfo *s = &songs[songCount];
    char *fields[7] = {0};
    char *p = line;
    for (int i = 0; i < 7 && p; i++)
    {
      fields[i] = p;
      p = strchr(p, '|');
      if (p) *p++ = 0;
    }
    if (!fields[6]) continue;
    snprintf(s->id, sizeof(s->id), "%s", fields[0]);
    snprintf(s->name, sizeof(s->name), "%s", fields[1]);
    snprintf(s->diffs, sizeof(s->diffs), "%s", fields[2]);
    snprintf(s->player, sizeof(s->player), "%s", fields[3]);
    snprintf(s->opponent, sizeof(s->opponent), "%s", fields[4]);
    snprintf(s->gf, sizeof(s->gf), "%s", fields[5]);
    snprintf(s->stage, sizeof(s->stage), "%s", fields[6]);
    songCount++;
  }
  fclose(f);
}

static const char *diffName(int d)
{
  static const char *n[3] = {"easy", "normal", "hard"};
  return n[d];
}

// ------------------------------------------------------------------ characters

static void charPlay(Character *c, int anim, bool restart)
{
  if (anim < 0) return;
  if (c->anim == anim && !restart) return;
  c->anim = anim;
  c->animMs = 0;
}

static bool charLoad(Character *c, const char *id)
{
  char name[48];
  snprintf(name, sizeof(name), "char-%s", id);
  memset(c, 0, sizeof(*c));
  if (!atlasLoad(&c->atlas, DATA "/gfx", name)) return false;
  c->loaded = true;
  c->idle = atlasFind(&c->atlas, "idle");
  c->danceL = atlasFind(&c->atlas, "danceLeft");
  c->danceR = atlasFind(&c->atlas, "danceRight");
  c->hey = atlasFind(&c->atlas, "hey");
  for (int i = 0; i < 4; i++)
  {
    char miss[24];
    c->sing[i] = atlasFind(&c->atlas, SING[i]);
    snprintf(miss, sizeof(miss), "%smiss", SING[i]);
    c->miss[i] = atlasFind(&c->atlas, miss);
  }
  int first = c->idle >= 0 ? c->idle : c->danceL;
  c->anim = -1;
  charPlay(c, first, true);
  if (first >= 0) c->idleHeight = c->atlas.frames[c->atlas.anims[first].frames[0]].sub.height;
  return true;
}

static void charDance(Character *c)
{
  if (!c->loaded || c->singing) return;
  if (c->danceL >= 0 && c->danceR >= 0)
  {
    c->danceRight = !c->danceRight;
    charPlay(c, c->danceRight ? c->danceR : c->danceL, true);
  }
  else
    charPlay(c, c->idle, true);
}

static void charSing(Character *c, int dir, bool miss, float stepMs)
{
  if (!c->loaded) return;
  int a = miss ? c->miss[dir] : c->sing[dir];
  if (a < 0) a = c->sing[dir];
  charPlay(c, a, true);
  c->singing = true;
  c->singUntil = songPos + stepMs * (c->atlas.singQuarterSteps / 4.0f);
}

static void charUpdate(Character *c, float dt)
{
  if (!c->loaded || c->anim < 0) return;
  AtlasAnim *an = &c->atlas.anims[c->anim];
  c->animMs += dt;
  int f = (int)(c->animMs * an->fps / 1000.0f);
  c->frame = an->loop ? f % an->count : (f < an->count ? f : an->count - 1);
  if (c->singing && songPos > c->singUntil)
  {
    c->singing = false;
    charDance(c);
  }
}

static void charDraw(Character *c, float depth)
{
  if (!c->loaded || c->anim < 0) return;
  AtlasAnim *an = &c->atlas.anims[c->anim];
  float x = c->x - camX + TOP_W / 2 - c->atlas.originX - an->offX;
  float y = c->y - camY + TOP_H / 2 - c->atlas.originY - an->offY;
  atlasDrawFrame(&c->atlas, an->frames[c->frame], x, y, depth, 1.0f);
}

static void charFocus(int who)
{
  Character *c = &chars[who];
  if (!c->loaded) return;
  camTargetX = c->x + c->atlas.camX + c->camOffX;
  camTargetY = c->y - c->idleHeight / 2.0f + c->atlas.camY + c->camOffY;
}

// ------------------------------------------------------------------ song loading

static void unloadSong(void)
{
  audioClose(0);
  audioClose(1);
  chartFree(&chart);
  atlasFree(&stageAtlas);
  for (int i = 0; i < 3; i++)
    if (chars[i].loaded) atlasFree(&chars[i].atlas);
  memset(chars, 0, sizeof(chars));
  propCount = 0;
}

static int cmpProp(const void *a, const void *b)
{
  return ((const Prop *)a)->z - ((const Prop *)b)->z;
}

static bool loadSong(SongInfo *s, int diff)
{
  double t0 = nowMs();
  unloadSong();
  char path[160];
  snprintf(path, sizeof(path), DATA "/songs/%s/%s.chart", s->id, diffName(diff));
  if (!chartLoad(&chart, path))
  {
    snprintf(status, sizeof(status), "Missing chart: %s", path);
    return false;
  }
  char name[48];
  snprintf(name, sizeof(name), "stage-%s", s->stage);
  atlasLoad(&stageAtlas, DATA "/gfx", name);
  charLoad(&chars[0], s->player);
  charLoad(&chars[1], s->opponent);
  if (strcmp(s->gf, s->opponent) != 0) charLoad(&chars[2], s->gf);

  snprintf(path, sizeof(path), DATA "/gfx/stage-%s.txt", s->stage);
  FILE *f = fopen(path, "r");
  char line[128];
  while (f && fgets(line, sizeof(line), f))
  {
    char who[24];
    float a, b, c, d;
    int e, fid, px, py;
    if (sscanf(line, "prop|%d|%d|%d|%f|%f|%d", &fid, &px, &py, &c, &d, &e) == 6 && propCount < MAX_PROPS)
    {
      Prop *p = &props[propCount++];
      p->frame = fid;
      p->x = px;
      p->y = py;
      p->scrollX = c;
      p->scrollY = d;
      p->z = e;
    }
    else if (sscanf(line, "char|%23[^|]|%f|%f|%f|%f|%d", who, &a, &b, &c, &d, &e) == 6)
    {
      int idx = strcmp(who, "bf") == 0 ? 0 : strcmp(who, "dad") == 0 ? 1 : 2;
      // Tutorial: the opponent is Girlfriend, standing where she normally does.
      if (idx == 2 && !chars[2].loaded && chars[1].loaded) idx = 1;
      else if (idx == 1 && !chars[2].loaded) continue;
      chars[idx].x = a;
      chars[idx].y = b;
      chars[idx].camOffX = c;
      chars[idx].camOffY = d;
      chars[idx].z = e;
    }
  }
  if (f) fclose(f);
  qsort(props, propCount, sizeof(Prop), cmpProp);

  snprintf(path, sizeof(path), DATA "/songs/%s/music.ogg", s->id);
  if (!audioOpen(0, path))
  {
    snprintf(status, sizeof(status), "Missing audio: %s", path);
    return false;
  }
  snprintf(path, sizeof(path), DATA "/songs/%s/voices.ogg", s->id);
  hasVoices = audioOpen(1, path);

  score = combo = maxCombo = misses = notesHit = 0;
  memset(counts, 0, sizeof(counts));
  memset(strumConfirm, 0, sizeof(strumConfirm));
  memset(&popup, 0, sizeof(popup));
  health = HEALTH_MAX / 2;
  nextNote = nextEvent = 0;
  lastBeat = -1;
  audioStarted = paused = dead = finished = false;
  charFocus(1);
  camX = camTargetX;
  camY = camTargetY;
  float crochet = 60000.0f / chartBpmAt(&chart, 0);
  songPos = -crochet * 5;
  startTick = svcGetSystemTick();
  lastAudioPos = -1;
  loadMs = nowMs() - t0;
  return true;
}

// ------------------------------------------------------------------ scoring (PBOT1)

static int scoreNote(float ms)
{
  float a = fabsf(ms);
  if (a > 160.0f) return -100;
  if (a < 5.0f) return 500;
  float factor = 1.0f - 1.0f / (1.0f + expf(-0.080f * (a - 54.99f)));
  return (int)(500.0f * factor + 9.0f);
}

static int judgeNote(float ms)
{
  float a = fabsf(ms);
  return a <= 45.0f ? 0 : a <= 90.0f ? 1 : a <= 135.0f ? 2 : 3; // sick, good, bad, shit
}

static const char *RATINGS[4] = {"sick", "good", "bad", "shit"};
static const float HEALTH_BONUS[4] = {0.015f * HEALTH_MAX, 0.0075f * HEALTH_MAX, 0.0f, -0.01f * HEALTH_MAX};

static void addHealth(float h)
{
  health += h;
  if (health > HEALTH_MAX) health = HEALTH_MAX;
  if (health <= 0)
  {
    health = 0;
    dead = true;
    audioPause(true);
  }
}

static float stepMs(void)
{
  return 15000.0f / chartBpmAt(&chart, songPos);
}

static void missNote(int dir)
{
  misses++;
  combo = 0;
  score -= 100;
  addHealth(HEALTH_MISS);
  if (hasVoices) audioSetVolume(1, 0.0f);
  charSing(&chars[0], dir, true, stepMs());
}

static void pressLane(int lane)
{
  Note *best = NULL;
  for (u32 i = nextNote; i < chart.noteCount; i++)
  {
    Note *n = &chart.notes[i];
    if (n->time > songPos + HIT_WINDOW) break;
    if (n->lane != lane || n->hit || n->missed) continue;
    if (fabsf(n->time - songPos) <= HIT_WINDOW)
    {
      best = n;
      break;
    }
  }
  strumPressed[lane] = true;
  if (!best) return; // ghost tapping: no penalty, like the game's default
  float diff = best->time - songPos;
  int j = judgeNote(diff);
  best->hit = 1;
  score += scoreNote(diff);
  counts[j]++;
  notesHit++;
  combo++;
  if (combo > maxCombo) maxCombo = combo;
  addHealth(HEALTH_BONUS[j]);
  popup.rating = RATINGS[j];
  popup.combo = combo;
  popup.age = 0;
  strumConfirm[lane] = best->length > 0 ? best->length + 120 : 150;
  if (hasVoices) audioSetVolume(1, 1.0f);
  charSing(&chars[0], lane, false, stepMs());
}

// ------------------------------------------------------------------ update

static void updateSong(float dt, u32 down, u32 held)
{
  if (dead || finished)
  {
    if (down & KEY_A) loadSong(&songs[songSel], diffSel);
    return;
  }
  if (down & KEY_START)
  {
    paused = !paused;
    audioPause(paused);
  }
  if (paused) return;

  // Song clock: system timer during the countdown, then the audio position (smoothed between NDSP updates).
  if (!audioStarted)
  {
    float crochet = 60000.0f / chartBpmAt(&chart, 0);
    songPos = -crochet * 5 + (svcGetSystemTick() - startTick) / (double)CPU_TICKS_PER_MSEC;
    if (songPos >= 0)
    {
      audioPlay();
      audioStarted = true;
      songPos = 0;
    }
  }
  else
  {
    double ap = audioPositionMs();
    u64 now = svcGetSystemTick();
    if (ap != lastAudioPos)
    {
      lastAudioPos = ap;
      lastAudioTick = now;
      songPos = ap;
    }
    else
    {
      double extra = (now - lastAudioTick) / (double)CPU_TICKS_PER_MSEC;
      songPos = ap + (extra < 60 ? extra : 60);
    }
    if (audioFinished()) finished = true;
  }

  // Beats: characters dance on the beat.
  int beat = (int)floorf(chartBeatAt(&chart, (float)songPos));
  if (beat != lastBeat && songPos >= 0)
  {
    lastBeat = beat;
    for (int i = 0; i < 3; i++)
    {
      int every = chars[i].atlas.danceQuarterBeats / 4;
      if (every < 1) every = 1;
      if (beat % every == 0) charDance(&chars[i]);
    }
  }
  while (nextEvent < chart.eventCount && chart.events[nextEvent].time <= songPos)
  {
    int t = chart.events[nextEvent++].target;
    charFocus(t == 0 ? 0 : t == 1 ? 1 : 2);
  }

  for (int l = 0; l < 4; l++)
  {
    strumPressed[l] = (held & LANE_KEYS[l]) != 0;
    if (down & LANE_KEYS[l]) pressLane(l);
  }

  // Notes: opponent auto-hits, player misses, holds.
  for (u32 i = nextNote; i < chart.noteCount; i++)
  {
    Note *n = &chart.notes[i];
    if (n->time > songPos + 2000) break;
    int lane = n->lane & 3;
    bool opp = n->lane >= 4;
    if (opp)
    {
      if (!n->hit && n->time <= songPos)
      {
        n->hit = 1;
        strumConfirm[4 + lane] = n->length > 0 ? n->length + 120 : 150;
        charSing(&chars[1], lane, false, stepMs());
      }
      if (n->hit && n->length > 0 && songPos < n->time + n->length) chars[1].singUntil = songPos + stepMs() * 2;
    }
    else if (botplay && !n->hit && !n->missed && songPos >= n->time)
      pressLane(lane);
    else if (!n->hit && !n->missed && songPos > n->time + HIT_WINDOW)
    {
      n->missed = 1;
      missNote(lane);
    }
    else if (n->hit && n->length > 0 && n->held >= 0)
    {
      float end = n->time + n->length;
      if (songPos < end)
      {
        if ((held & LANE_KEYS[lane]) || botplay)
        {
          float d = dt < end - songPos ? dt : end - songPos;
          n->held += d;
          score += (int)(SCORE_HOLD_PER_SEC * d / 1000.0f + 0.5f);
          addHealth(HEALTH_HOLD_PER_SEC * d / 1000.0f);
          chars[0].singUntil = songPos + stepMs() * 2;
          strumConfirm[lane] = end - songPos + 60;
        }
        else if (songPos > n->time + HIT_WINDOW)
          n->held = -1; // dropped
      }
    }
  }
  while (nextNote < chart.noteCount)
  {
    Note *n = &chart.notes[nextNote];
    bool done = (n->hit || n->missed) && songPos > n->time + n->length + HIT_WINDOW;
    if (!done) break;
    nextNote++;
  }
  if (nextNote >= chart.noteCount && songPos > chart.notes[chart.noteCount - 1].time + 3000) finished = true;

  for (int i = 0; i < 8; i++)
    strumConfirm[i] = strumConfirm[i] > dt ? strumConfirm[i] - dt : 0;
  popup.age += dt;
  for (int i = 0; i < 3; i++)
    charUpdate(&chars[i], dt);
  float k = 1.0f - powf(0.04f, dt / 1000.0f);
  camX += (camTargetX - camX) * k;
  camY += (camTargetY - camY) * k;
  if (down & KEY_SELECT) finished = true; // skip to the results (testing)
}

// ------------------------------------------------------------------ drawing

static int hudAnim(const char *name, int frameIdx)
{
  int a = atlasFind(&hud, name);
  if (a < 0) return -1;
  AtlasAnim *an = &hud.anims[a];
  return an->frames[frameIdx < an->count ? frameIdx : an->count - 1];
}

static float strumX(int lane8)
{
  // Opponent strumline at x 48, the player's at width/2 + 48 (1280 px wide), lanes 112 px apart.
  float base = lane8 >= 4 ? 48.0f : 640.0f + 48.0f;
  int l = lane8 & 3;
  return (base + l * 112.0f + 52.0f) * (TOP_W / 1280.0f);
}

#define STRUM_Y 25.0f

static void drawStrums(void)
{
  for (int lane8 = 0; lane8 < 8; lane8++)
  {
    int l = lane8 & 3;
    bool player = lane8 < 4;
    char name[16];
    int f;
    if (strumConfirm[lane8] > 0)
    {
      snprintf(name, sizeof(name), "confirm%s", DIR_NAMES[l]);
      f = hudAnim(name, (int)((150 - fminf(strumConfirm[lane8], 150)) / 40));
    }
    else if (player && strumPressed[l])
    {
      snprintf(name, sizeof(name), "press%s", DIR_NAMES[l]);
      f = hudAnim(name, 0);
    }
    else
    {
      snprintf(name, sizeof(name), "static%s", DIR_NAMES[l]);
      f = hudAnim(name, 0);
    }
    atlasDrawFrame(&hud, f, strumX(lane8), STRUM_Y, 0.5f, 1.0f);
  }
}

static void drawNotes(void)
{
  float speed = chart.scrollSpeed * PIXELS_PER_MS;
  for (u32 i = nextNote; i < chart.noteCount; i++)
  {
    Note *n = &chart.notes[i];
    float y = STRUM_Y + (n->time - songPos) * speed;
    if (y > TOP_H + 40) break;
    int l = n->lane & 3;
    int lane8 = n->lane < 4 ? l : l + 4;
    float x = strumX(lane8);
    if (n->length > 0 && n->held >= 0)
    {
      // Hold trail from the strum (once hit) or the note down to its end, then the end cap.
      float top = n->hit ? STRUM_Y : y;
      float bottomY = STRUM_Y + (n->time + n->length - songPos) * speed;
      char name[16];
      snprintf(name, sizeof(name), "end%s", DIR_NAMES[l]);
      int endF = hudAnim(name, 0);
      snprintf(name, sizeof(name), "hold%s", DIR_NAMES[l]);
      int holdF = hudAnim(name, 0);
      float endH = endF >= 0 ? hud.frames[endF].sub.height : 0;
      float w = holdF >= 0 ? hud.frames[holdF].sub.width : 0;
      float bodyEnd = bottomY - endH;
      if (bodyEnd > top) atlasDrawStretched(&hud, holdF, x - w / 2, top, w, bodyEnd - top, 0.45f, 0.6f);
      if (bottomY > top) atlasDrawStretched(&hud, endF, x - w / 2, fmaxf(top, bodyEnd), w, fminf(endH, bottomY - top), 0.45f, 0.6f);
    }
    if (n->hit || n->missed || y < -40) continue;
    char name[16];
    snprintf(name, sizeof(name), "note%s", DIR_NAMES[l]);
    atlasDrawFrame(&hud, hudAnim(name, 0), x, y, 0.55f, 1.0f);
  }
}

static void drawHealth(void)
{
  float cx = TOP_W / 2.0f, cy = 216.0f;
  int bar = hudAnim("healthBar", 0);
  atlasDrawFrame(&hud, bar, cx, cy, 0.6f, 1.0f);
  float w = bar >= 0 ? hud.frames[bar].sub.width - 4 : 196, h = bar >= 0 ? hud.frames[bar].sub.height - 3 : 4;
  float split = cx - w / 2 + w * (1.0f - health / HEALTH_MAX);
  C2D_DrawRectSolid(cx - w / 2, cy - h / 2, 0.61f, split - (cx - w / 2), h, C2D_Color32(0xFF, 0x00, 0x00, 0xFF));
  C2D_DrawRectSolid(split, cy - h / 2, 0.61f, cx + w / 2 - split, h, C2D_Color32(0x66, 0xFF, 0x33, 0xFF));
  char icon[32];
  bool losing = health < 0.4f, winning = health > 1.6f;
  snprintf(icon, sizeof(icon), "icon-%s", songs[songSel].player);
  int pi = hudAnim(icon, losing ? 1 : 0);
  if (pi < 0) pi = hudAnim("icon-bf", losing ? 1 : 0);
  snprintf(icon, sizeof(icon), "icon-%s", songs[songSel].opponent);
  int oi = hudAnim(icon, winning ? 1 : 0);
  atlasDrawFrame(&hud, oi, split - 13, cy, 0.62f, 1.0f);
  atlasDrawFrame(&hud, pi, split + 13, cy, 0.62f, 1.0f);
  char line[64];
  snprintf(line, sizeof(line), "Score: %d", score);
  text(line, cx, 226, 0.42f, C2D_Color32(255, 255, 255, 255), C2D_AlignCenter);
}

static void drawPopup(void)
{
  if (!popup.rating || popup.age > 600) return;
  float alpha = popup.age < 400 ? 1.0f : 1.0f - (popup.age - 400) / 200.0f;
  float rise = popup.age * 0.02f;
  atlasDrawFrame(&hud, hudAnim(popup.rating, 0), 200, 120 - rise, 0.7f, alpha);
  if (popup.combo >= 10)
  {
    char digits[12];
    int n = snprintf(digits, sizeof(digits), "%03d", popup.combo);
    for (int i = 0; i < n; i++)
    {
      char name[8] = "num0";
      name[3] = digits[i];
      atlasDrawFrame(&hud, hudAnim(name, 0), 186 + i * 13, 142 - rise, 0.7f, alpha);
    }
  }
}

static void drawTop(void)
{
  C2D_TargetClear(top, C2D_Color32(0, 0, 0, 255));
  C2D_SceneBegin(top);
  // Stage props and characters sorted by z.
  int ci = 0;
  int order[3] = {2, 1, 0};
  for (int a = 0; a < 3; a++)
    for (int b = a + 1; b < 3; b++)
      if (chars[order[b]].z < chars[order[a]].z)
      {
        int t = order[a];
        order[a] = order[b];
        order[b] = t;
      }
  float depth = 0.1f;
  for (int p = 0; p <= propCount; p++)
  {
    int z = p < propCount ? props[p].z : 1 << 30;
    while (ci < 3 && chars[order[ci]].z <= z)
    {
      charDraw(&chars[order[ci++]], depth);
      depth += 0.01f;
    }
    if (p == propCount) break;
    Prop *pr = &props[p];
    atlasDrawFrame(&stageAtlas, pr->frame, pr->x - camX * pr->scrollX + TOP_W / 2, pr->y - camY * pr->scrollY + TOP_H / 2, depth, 1.0f);
    depth += 0.01f;
  }
  drawStrums();
  drawNotes();
  drawPopup();
  drawHealth();
  u32 white = C2D_Color32(255, 255, 255, 255);
  if (!audioStarted && !dead)
  {
    float crochet = 60000.0f / chartBpmAt(&chart, 0);
    int beatsLeft = (int)ceilf(-songPos / crochet);
    static const char *count[] = {"GO!", "1", "2", "3"};
    if (beatsLeft >= 1 && beatsLeft <= 4) text(count[beatsLeft - 1], 200, 90, 1.4f, white, C2D_AlignCenter);
  }
  if (paused) text("PAUSED\nA/START: resume  B: menu", 200, 95, 0.7f, white, C2D_AlignCenter);
  if (dead) text("GAME OVER\nA: retry  B: menu", 200, 95, 0.8f, C2D_Color32(255, 80, 80, 255), C2D_AlignCenter);
  if (finished) text("SONG CLEARED!\nA: play again  B: menu", 200, 95, 0.8f, white, C2D_AlignCenter);
}

static void drawBottomStats(void)
{
  C2D_TargetClear(bottom, C2D_Color32(0x1A, 0x10, 0x2E, 255));
  C2D_SceneBegin(bottom);
  u32 white = C2D_Color32(255, 255, 255, 255), dim = C2D_Color32(180, 170, 210, 255);
  char line[128];
  SongInfo *s = &songs[songSel];
  snprintf(line, sizeof(line), "%s  (%s)", s->name, diffName(diffSel));
  text(line, 10, 8, 0.6f, white, 0);
  int total = notesHit + misses;
  float acc = total ? (counts[0] + counts[1] * 0.75f + counts[2] * 0.5f + counts[3] * 0.25f) * 100.0f / total : 0;
  snprintf(line, sizeof(line), "Score %d   Combo %d (max %d)\nMisses %d   Accuracy %.1f%%\nSick %d  Good %d  Bad %d  Shit %d", score, combo,
           maxCombo, misses, acc, counts[0], counts[1], counts[2], counts[3]);
  text(line, 10, 32, 0.5f, white, 0);
  snprintf(line, sizeof(line), "Performance\n%.1f fps   CPU %.1f ms   GPU %.1f ms\nAudio decode %.1f%% of a core\nTextures %lu KB   Linear free %lu KB\nLoad %.0f ms",
           fps, cpuMs, gpuMs, audioDecodeUsecPerSec() / 10000.0f,
           (unsigned long)((stageAtlas.textureBytes + chars[0].atlas.textureBytes + chars[1].atlas.textureBytes + chars[2].atlas.textureBytes + hud.textureBytes) / 1024),
           (unsigned long)(linearSpaceFree() / 1024), loadMs);
  text(line, 10, 100, 0.45f, dim, 0);
  text("D-pad / ABXY: notes   START: pause   SELECT: skip", 160, 222, 0.4f, dim, C2D_AlignCenter);
}

static void drawMenu(void)
{
  u32 white = C2D_Color32(255, 255, 255, 255), pink = C2D_Color32(0xFF, 0x4B, 0xB4, 255), dim = C2D_Color32(180, 170, 210, 255);
  C2D_TargetClear(top, C2D_Color32(0x2B, 0x12, 0x5A, 255));
  C2D_SceneBegin(top);
  text("FRIDAY NIGHT FUNKIN'", 200, 50, 1.0f, pink, C2D_AlignCenter);
  text("V-Slice for Nintendo 3DS - prototype", 200, 82, 0.55f, white, C2D_AlignCenter);
  int icon = hudAnim("icon-bf", 0), icon2 = hudAnim("icon-dad", 0), icon3 = hudAnim("icon-gf", 0);
  atlasDrawFrame(&hud, icon2, 130, 150, 0.5f, 1.0f);
  atlasDrawFrame(&hud, icon3, 200, 150, 0.5f, 1.0f);
  atlasDrawFrame(&hud, icon, 270, 150, 0.5f, 1.0f);
  text(status[0] ? status : "Unofficial fan port. Not affiliated with The Funkin' Crew.", 200, 205, 0.42f, dim, C2D_AlignCenter);

  C2D_TargetClear(bottom, C2D_Color32(0x1A, 0x10, 0x2E, 255));
  C2D_SceneBegin(bottom);
  text("Freeplay", 10, 6, 0.6f, white, 0);
  if (!songCount) text("No songs found in sdmc:/3ds/funkin3ds/\nRun tools/convert_assets.py on a PC.", 10, 40, 0.5f, white, 0);
  for (int i = 0; i < songCount; i++)
  {
    char line[80];
    snprintf(line, sizeof(line), "%s %s", i == songSel ? ">" : " ", songs[i].name);
    text(line, 14, 34 + i * 22, 0.6f, i == songSel ? pink : white, 0);
  }
  char line[64];
  snprintf(line, sizeof(line), "< %s >", diffName(diffSel));
  text(line, 300, 6, 0.55f, white, C2D_AlignRight);
  text("Up/Down: song  Left/Right: difficulty  A: play  START: exit", 160, 222, 0.4f, dim, C2D_AlignCenter);
}

int main(void)
{
  osSetSpeedupEnable(true); // New 3DS: 804 MHz and the L2 cache
  APT_SetAppCpuTimeLimit(30);
  gfxInitDefault();
  romfsInit();
  C3D_Init(C3D_DEFAULT_CMDBUF_SIZE);
  C2D_Init(C2D_DEFAULT_MAX_OBJECTS * 2);
  C2D_Prepare();
  top = C2D_CreateScreenTarget(GFX_TOP, GFX_LEFT);
  bottom = C2D_CreateScreenTarget(GFX_BOTTOM, GFX_LEFT);
  textBuf = C2D_TextBufNew(4096);
  if (!audioInit()) snprintf(status, sizeof(status), "Audio failed to start (dump the DSP firmware)");
  if (!atlasLoad(&hud, DATA "/gfx", "hud")) snprintf(status, sizeof(status), "Missing " DATA "/gfx/hud.atl");
  loadSongList();

  bool playing = false;
  FILE *at = fopen(DATA "/autotest.txt", "r");
  if (at)
  {
    char song[32] = "", diff[16] = "hard";
    if (fscanf(at, "%31s %15s %f", song, diff, &autotestSeconds) >= 1)
    {
      for (int i = 0; i < songCount; i++)
        if (strcmp(songs[i].id, song) == 0) songSel = i;
      for (int d = 0; d < 3; d++)
        if (strcmp(diffName(d), diff) == 0) diffSel = d;
      if (autotestSeconds <= 0) autotestSeconds = 30;
      autotest = botplay = true;
      logFile = fopen(DATA "/log.txt", "w");
      playing = loadSong(&songs[songSel], diffSel);
      if (logFile)
        fprintf(logFile, "song=%s diff=%s load=%.0fms textures=%luKB linearFree=%luKB playing=%d\n", songs[songSel].id, diffName(diffSel), loadMs,
                (unsigned long)((stageAtlas.textureBytes + chars[0].atlas.textureBytes + chars[1].atlas.textureBytes + chars[2].atlas.textureBytes + hud.textureBytes) / 1024),
                (unsigned long)(linearSpaceFree() / 1024), playing);
    }
    fclose(at);
  }
  double autotestStart = nowMs();
  float worstCpu = 0, sumFps = 0, minFps = 1000;
  int fpsSamples = 0;
  double last = nowMs();
  fpsTick = svcGetSystemTick();
  while (aptMainLoop())
  {
    hidScanInput();
    u32 down = hidKeysDown(), held = hidKeysHeld();
    double now = nowMs();
    float dt = (float)(now - last);
    last = now;
    if (dt > 100) dt = 100;

    if (!playing)
    {
      if (down & KEY_START) break;
      if (songCount)
      {
        if (down & KEY_DOWN) songSel = (songSel + 1) % songCount;
        if (down & KEY_UP) songSel = (songSel + songCount - 1) % songCount;
        if (down & KEY_RIGHT) diffSel = (diffSel + 1) % 3;
        if (down & KEY_LEFT) diffSel = (diffSel + 2) % 3;
        if (down & KEY_A) playing = loadSong(&songs[songSel], diffSel);
      }
    }
    else
    {
      if ((paused || dead || finished) && (down & KEY_B))
      {
        unloadSong();
        playing = false;
      }
      else
        updateSong(dt, (paused && (down & KEY_A)) ? (down | KEY_START) & ~KEY_A : down, held);
    }

    C2D_TextBufClear(textBuf);
    C3D_FrameBegin(C3D_FRAME_SYNCDRAW);
    if (playing)
    {
      drawTop();
      drawBottomStats();
    }
    else
      drawMenu();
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
      if (autotest && playing && audioStarted)
      {
        sumFps += fps;
        fpsSamples++;
        if (fps < minFps) minFps = fps;
        if (logFile)
        {
          fprintf(logFile, "t=%.1fs pos=%.0fms fps=%.1f cpu=%.2fms gpu=%.2fms decode=%.1f%% score=%d hit=%d miss=%d health=%.2f\n",
                  (nowMs() - autotestStart) / 1000.0, songPos, fps, cpuMs, gpuMs, audioDecodeUsecPerSec() / 10000.0f, score, notesHit, misses, health);
          char dbg[128];
          audioDebug(dbg, sizeof(dbg));
          fprintf(logFile, "  audio %s\n", dbg);
          fflush(logFile);
        }
      }
    }
    if (autotest && playing && audioStarted && cpuMs > worstCpu) worstCpu = cpuMs;
    if (autotest && (nowMs() - autotestStart > autotestSeconds * 1000.0 || finished || dead))
    {
      if (logFile)
      {
        fprintf(logFile, "SUMMARY avgFps=%.1f minFps=%.1f worstCpu=%.2fms decode=%.1f%% score=%d hit=%d miss=%d finished=%d dead=%d\n",
                fpsSamples ? sumFps / fpsSamples : 0, minFps, worstCpu, audioDecodeUsecPerSec() / 10000.0f, score, notesHit, misses, finished, dead);
        fclose(logFile);
        logFile = NULL;
      }
      autotest = false;
    }
  }

  unloadSong();
  atlasFree(&hud);
  audioExit();
  C2D_TextBufDelete(textBuf);
  C2D_Fini();
  C3D_Fini();
  romfsExit();
  gfxExit();
  return 0;
}
