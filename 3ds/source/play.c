// Gameplay: the game's charts, audio and scoring rules (funkin.play.PlayState, funkin.play.scoring.Scoring).
#include "play.h"

#include <math.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#include "chart.h"
#include "cutscene.h"
#include "dialogue.h"

#define MAX_PROPS 48

// Gameplay constants from the game (funkin.util.Constants, funkin.play.scoring.Scoring).
#define HIT_WINDOW 160.0f
#define PIXELS_PER_MS (0.45f * TOP_W / 1280.0f) // 0.45 px/ms at 1280x720
#define HEALTH_MAX 2.0f
#define SCORE_HOLD_PER_SEC 250.0f
#define HEALTH_HOLD_PER_SEC (0.06f * HEALTH_MAX)
#define HEALTH_MISS (-0.04f * HEALTH_MAX)
#define STRUM_Y_UP 25.0f
#define STRUM_Y_DOWN 207.0f
#define STRUM_Y (settings.downscroll ? STRUM_Y_DOWN : STRUM_Y_UP)
#define SCROLL_DIR (settings.downscroll ? -1.0f : 1.0f)

static const char *DIR_NAMES[4] = {"Left", "Down", "Up", "Right"};
static const char *SING[4] = {"singLEFT", "singDOWN", "singUP", "singRIGHT"};
static const u32 LANE_KEYS[4] = {KEY_DLEFT | KEY_Y, KEY_DDOWN | KEY_B, KEY_DUP | KEY_X, KEY_DRIGHT | KEY_A};
static const char *RATINGS[4] = {"sick", "good", "bad", "shit"};
static const float HEALTH_BONUS[4] = {0.015f * HEALTH_MAX, 0.0075f * HEALTH_MAX, 0.0f, -0.01f * HEALTH_MAX};

typedef struct Character
{
  Atlas atlas;
  bool loaded;
  float x, y, camOffX, camOffY;
  int z, anim, frame, idleHeight;
  // "~<anim>" and "~~<anim>": Girlfriend's speakers and what is behind them (her hair), baked apart and drawn
  // under the current animation; -1 when it has none.
  int under, back;
  float animMs, singUntil;
  bool danceRight, singing;
  int idle, danceL, danceR, sing[4], miss[4];
  float scrollX, scrollY; // parallax, like props (1: moves with the camera)
  float stageScale;       // the stage's scale for this character (Blazin's fighters: 1.75)
  bool hidden;            // stage scripts hide and show characters
  bool noDance;           // danceEvery 0: holds its animation (Yunjin before she kicks the door open)
  s8 sings;               // sings on the notes of 0 the player, 1 the opponent, -1 neither (Girlfriend)
  char variant[12];       // animation suffix tried first ("-beautiful": Girlfriend in Spaghetti)
  // Lip sync (char-<id>.mth): per atlas animation and frame, the matrix from lip sync space to the frame (NAN: none).
  float (**mouthG)[6];
  u16 *mouthCount;
  int mouthSlot; // which mouth atlas (-1: no lip sync)
  // Nene's A-Bot (nene.hxc): "ab-*" animations of her atlas, drawn under her. -1: none.
  int abBody, abEyes, abBg, abPupil, abViz[7];
  int abBodyR, abSpeaker, abBack, abPupilL, abPupilR; // nene-pixel.hxc's pixel A-Bot
  bool abRight;
  float abBodyMs, abPupilMs;
  int abPupilFrom, abPupilTo; // the pupils play this frame range (left: 0-16, right: 17-31) and hold the last
  // The "-dark" characters' lit copy (bf-dark.hxc's normalChar): drawn behind, posed like its owner, while the owner
  // is not fully opaque. isTwin: this is such a copy (drawn only by its owner, never on its own).
  struct Character *twin;
  bool isTwin;
} Character;

// ABotVis levels of the song (songs/<id>/viz.bin): 7 bytes per 1/24 s, 0 hidden, else the bar's frame + 1.
static u8 *vizTrack;
static u32 vizTicks;

// Spaghetti's lip sync mouths: an atlas of the distinct mouths and the mouth shown on each 1/24 s of the song.
static Atlas mouthAtlas[2];
static u16 *mouthTrack[2];
static u32 mouthTrackLen[2];
static char mouthName[2][40];

#define NCHARS 6 // player, opponent, girlfriend, then characters a stage script adds

typedef struct
{
  int frame, x, y, z, w, h; // frame < 0 and anim < 0: a solid rectangle of size w x h
  u32 color;
  float scrollX, scrollY, scaleX, scaleY;
  int anim, animRight;      // animated props: atlas animations (animRight: dances left/right on the beat)
  float danceEvery, animMs;
  bool right;
  bool phillyLights;        // phillyTrain.hxc: the windows change colour every 4 beats and fade
  bool train;               // phillyTrain.hxc: the train that passes now and then
  bool fastCar;             // limoRide.hxc: the car that speeds past
  char name[40];             // the stage's prop name (sserafim.hxc and phillyStreets.hxc look them up)
  float alpha;              // stage scripts fade props in and out (0: not drawn)
  float fadeFrom, fadeStart, fadeLen; // a fade to 0 (cubeInOut) from fadeFrom, over fadeLen ms of stageMs
  u32 tint;                 // non-zero: the prop is tinted this colour (RGB)
  bool additive;            // blend 12 (ADD): lights
  bool unshaded;            // not darkened by the scene's darkness (lights, the black cover)
  bool holdLast;            // plays its animation once and stays on the last frame (phillyStreets' traffic light)
} Prop;

// Screen-space pictures of a stage script (Spaghetti's "SEE YOU" ending), drawn over everything.
typedef struct
{
  int frame, x, y;
  char name[12];
  bool shown;
} Overlay;
static Overlay overlays[4];
static int overlayCount;

// FlxBackdrop layers repeated sideways (Spaghetti's dust): drawn over the characters, cleared after the door kick.
typedef struct
{
  int frame, x, y, width; // width: the repeat period in baked pixels
  float scroll, scale, vel, dy, clearSecs;
  u32 color;
} Backdrop;
static Backdrop backdrops[4];
static int backdropCount;
static float clearAt = -1; // stageMs when startClear() began (-1: not yet)

static Atlas hud, stageAtlas, icons;
static Chart chart;
static Prop props[MAX_PROPS];
static int propCount;
static Character chars[NCHARS]; // 0 player, 1 opponent, 2 girlfriend, 3-5 added by the stage
static float camX, camY, camTargetX, camTargetY;
// FocusCamera tweens (tweenCameraToPosition): from (camFromX, camFromY) to the target over camTweenLen ms of song time.
static float camFromX, camFromY, camTweenStart, camTweenLen;
static char camEase[12];
static float stageZoom = 1.0f; // characters are baked at zoom 1
// Camera bop (PlayState: every `zoomRate` beats the game camera zooms in by `bopIntensity`, the HUD by twice that,
// and both decay at 0.95 per 60 fps frame) and ZoomCamera events (a zoom on top of the stage's, tweened).
static float bopMul = 1.0f, hudZoom = 1.0f, bopIntensity = 1.015f;
static int zoomRate = 4;
static float camZoom = 1.0f, zoomFrom = 1.0f, zoomTo = 1.0f, zoomStart, zoomLength;
static float splashMs[4] = {-1, -1, -1, -1};
// HealthIcon.onStepHit: on every beat the icons grow by 20 % and shrink back over min(2 steps, 0.175 s).
static float iconBopMs = 1e9f;
static float charFadeInAt = -1; // stageMs when the characters started fading back in (Spooky Erect's lightning)
static bool rainy; // Weekend 1's stages: the rain shader is drawn as thin falling streaks over the scene

static void drawRain(void);
static int trafficLast, trafficEvery = 8; // phillyStreets.hxc changeLights()
// phillyTrain.hxc: lightColors, a new one every 4 beats; the windows fade during the 4 beats.
static const u32 PHILLY_COLORS[5] = {0x31A2FD, 0x31FD8C, 0xFB33F5, 0xFBA633, 0xFD4531};
static u32 phillyColor = 0x31A2FD;
static float phillyMs;
// spookyMansion.hxc: lightning at beat 4 of Spookeez, then a 10% chance per beat at least 8-24 beats apart.
static bool spooky;
static int lightningBeat, lightningOffset = 8;
static float flashMs = 1000;
static Sfx *thunder[2];
// phillyTrain.hxc's train, in the game's pixels (the prop is baked at x 2000): it starts on beat % 8 == 4 with a
// 30% chance after a cooldown, moves once the sound reaches 4.7 s, 400 px per 1/24 s, for 8 cars.
static bool trainStage, trainMoving, trainStarted, trainFinishing;
static int trainCooldown, trainCars;
static float trainX, trainMs, trainStepMs;
static Sfx *trainSfx;
// limoRide.hxc's fast car (baked at x -12600, y 160): a 10% chance per beat; it drives at (170-220) * 3 px per
// 60 fps frame at a random height of 350-380, and is ready again 2 s later.
static bool carStage, carDriving, carCanDrive;
static float carX, carY, carSpeed, carMs;
static Sfx *carSfx[2];
// sserafim.hxc (Spaghetti): six singers shown and set to sing by events, Yunjin kicks the truck door open, lights
// pulse on the beat, the scene darkens, and "SEE YOU" pictures end the song. stageMs runs while the song plays.
static bool sserafim, hudHidden, oppIconHidden, pulseOn;
static float stageMs, darkFrom, darkTo, darkStart, darkLen, whiteMs = -1, whiteLen, doorAt = -1, endAt = -1;
static int pulseCount, endStep;
static u32 pulseColor[4];
static float pulseLen;
static char iconOverride[2][20];
static Sfx *sserafimSfx[4]; // doorKick1, doorKick2, end1, end2
// phillyBlazin.hxc: lightning every 7-15 s (the sky glow, a white flash, a bolt at a random x, a thunder sound).
static bool blazinStage;
static float lightningIn;
static Sfx *lightningSfx[3];
static const int SSERAFIM_CHAR[6] = {3, 1, 4, 5, 0, 2}; // event order: Yunjin, Kazuha, Chaewon, Eunchae, Sakura, GF
// Game over (GameOverSubState): the stage and the other characters are freed, the player's death atlas is loaded.
static enum { DEATH_NONE, DEATH_FALL, DEATH_LOOP, DEATH_CONFIRM } death;
static Atlas deathAtlas;
static int deathAnim;
static float deathMs;
static Sfx *lossSfx;
static void leaveDeath(void);
static PlayStats st;
static bool hasVoices;
static float strumConfirm[8];
static bool strumPressed[4];
static struct
{
  const char *rating;
  int combo;
  float age;
} popup;
static u32 nextNote, nextEvent;
static int pauseSel;
static int lastBeat, lastCountdown;
static double lastAudioPos;
static u64 lastAudioTick, startTick;
static SongInfo *song;
static enum { CUT_NONE, CUT_START, CUT_END, CUT_DIALOGUE, CUT_DOP } cutMode;
static bool endCutsceneDone;
static bool startCutscene(const char *when);
static void openSongAudio(void);
static int songIndex;
static char diff[16];

const PlayStats *playStats(void)
{
  return &st;
}

// ------------------------------------------------------------------ characters

static void charPlay(Character *c, int anim)
{
  if (anim < 0) return;
  if (c->variant[0])
  {
    char want[40];
    snprintf(want, sizeof(want), "%s%s", c->atlas.anims[anim].name, c->variant);
    int v = atlasFind(&c->atlas, want);
    if (v >= 0) anim = v;
  }
  c->anim = anim;
  c->animMs = 0;
  char name[32];
  snprintf(name, sizeof(name), "~~%s", c->atlas.anims[anim].name);
  c->back = atlasFind(&c->atlas, name);
  c->under = atlasFind(&c->atlas, name + 1);
}

static bool charLoad(Character *c, const char *id)
{
  char name[112];
  snprintf(name, sizeof(name), "char-%s", id);
  memset(c, 0, sizeof(*c));
  c->scrollX = c->scrollY = 1.0f;
  c->stageScale = 1.0f;
  c->sings = -1;
  // An Erect stage's shader is baked into the character's own copy for that stage (char-<id>@<stage>).
  char staged[112];
  snprintf(staged, sizeof(staged), "char-%s@%s", id, song ? song->stage : "");
  if (!(song && atlasLoad(&c->atlas, DATA "/gfx", staged)) && !atlasLoad(&c->atlas, DATA "/gfx", name)) return false;
  c->loaded = true;
  c->idle = atlasFind(&c->atlas, "idle");
  c->danceL = atlasFind(&c->atlas, "danceLeft");
  c->danceR = atlasFind(&c->atlas, "danceRight");
  for (int i = 0; i < 4; i++)
  {
    char miss[24];
    c->sing[i] = atlasFind(&c->atlas, SING[i]);
    snprintf(miss, sizeof(miss), "%smiss", SING[i]);
    c->miss[i] = atlasFind(&c->atlas, miss);
  }
  c->abBody = atlasFind(&c->atlas, "ab-body");
  c->abEyes = atlasFind(&c->atlas, "ab-eyes");
  c->abBg = atlasFind(&c->atlas, "ab-bg");
  c->abPupil = atlasFind(&c->atlas, "ab-pupil");
  c->abBodyR = atlasFind(&c->atlas, "ab-bodyR");
  c->abSpeaker = atlasFind(&c->atlas, "ab-speaker");
  c->abBack = atlasFind(&c->atlas, "ab-back");
  c->abPupilL = atlasFind(&c->atlas, "ab-pupilL");
  c->abPupilR = atlasFind(&c->atlas, "ab-pupilR");
  for (int i = 0; i < 7; i++)
  {
    char vn[16];
    snprintf(vn, sizeof(vn), "ab-viz%d", i + 1);
    c->abViz[i] = atlasFind(&c->atlas, vn);
  }
  c->abBodyMs = 1e9f;
  c->abPupilFrom = 17;
  c->abPupilTo = 31;
  c->abPupilMs = 1e9f;
  c->mouthSlot = -1;
  snprintf(name, sizeof(name), DATA "/gfx/char-%s.mth", id);
  FILE *mf = fopen(name, "r");
  if (mf)
  {
    char line[160], variant[40] = "";
    int cur = -1, left = 0;
    c->mouthG = calloc(c->atlas.animCount, sizeof(*c->mouthG));
    c->mouthCount = calloc(c->atlas.animCount, sizeof(u16));
    while (fgets(line, sizeof(line), mf))
    {
      char an[32];
      int n;
      float g[6];
      if (sscanf(line, "mouth|%39[^\n]", variant) == 1) continue;
      if (sscanf(line, "anim|%31[^|]|%d", an, &n) == 2)
      {
        cur = atlasFind(&c->atlas, an);
        left = 0;
        if (cur >= 0)
        {
          c->mouthG[cur] = calloc(n, sizeof(float[6]));
          c->mouthCount[cur] = n;
        }
        continue;
      }
      if (cur < 0 || left >= c->mouthCount[cur]) continue;
      if (sscanf(line, "%f|%f|%f|%f|%f|%f", &g[0], &g[1], &g[2], &g[3], &g[4], &g[5]) == 6) memcpy(c->mouthG[cur][left], g, sizeof(g));
      else c->mouthG[cur][left][0] = NAN;
      left++;
    }
    fclose(mf);
    // The mouth atlas is shared by the characters that use the same one.
    for (int i = 0; i < 2 && variant[0]; i++)
    {
      if (!mouthName[i][0])
      {
        char path[96];
        snprintf(path, sizeof(path), "mouth-%s", variant);
        if (!atlasLoad(&mouthAtlas[i], DATA "/gfx", path)) break;
        snprintf(path, sizeof(path), DATA "/gfx/mouth-%s.trk", variant);
        FILE *tf = fopen(path, "rb");
        if (tf)
        {
          fseek(tf, 0, SEEK_END);
          mouthTrackLen[i] = ftell(tf) / 2;
          fseek(tf, 0, SEEK_SET);
          mouthTrack[i] = malloc(mouthTrackLen[i] * 2);
          if (fread(mouthTrack[i], 2, mouthTrackLen[i], tf) != mouthTrackLen[i]) mouthTrackLen[i] = 0;
          fclose(tf);
        }
        snprintf(mouthName[i], sizeof(mouthName[i]), "%s", variant);
      }
      if (strcmp(mouthName[i], variant) == 0)
      {
        c->mouthSlot = i;
        break;
      }
    }
  }
  int first = c->idle >= 0 ? c->idle : c->danceL;
  c->anim = -1;
  charPlay(c, first);
  if (first >= 0)
  {
    // The height of the idle pose, speakers included when they are baked apart.
    const AtlasFrame *f = &c->atlas.frames[c->atlas.anims[first].frames[0]];
    int top = f->top, bottom = f->top + f->sub.height;
    if (c->under >= 0)
    {
      const AtlasFrame *u = &c->atlas.frames[c->atlas.anims[c->under].frames[0]];
      if (u->top < top) top = u->top;
      if (u->top + u->sub.height > bottom) bottom = u->top + u->sub.height;
    }
    c->idleHeight = bottom - top;
  }
  return true;
}

static void charFree(Character *c)
{
  for (int a = 0; c->mouthG && a < c->atlas.animCount; a++)
    free(c->mouthG[a]);
  free(c->mouthG);
  free(c->mouthCount);
  c->mouthG = NULL;
  c->mouthCount = NULL;
  c->mouthSlot = -1;
  if (c->loaded) atlasFree(&c->atlas);
  c->loaded = false;
}

static void charDance(Character *c)
{
  if (!c->loaded) return;
  c->abBodyMs = 0; // the A-Bot bumps on every dance, from its frame 1 (the pixel one: left and right in turn)
  c->abRight = !c->abRight;
  if (c->singing || c->noDance) return;
  if (c->danceL >= 0 && c->danceR >= 0)
  {
    c->danceRight = !c->danceRight;
    charPlay(c, c->danceRight ? c->danceR : c->danceL);
  }
  else
  {
    // BaseCharacter.dance calls Bopper.dance without forcing a restart: an idle longer than a beat plays to its end
    // and only starts over on the first beat after it finished (Monster's idle lasts several beats).
    if (c->anim == c->idle && c->idle >= 0)
    {
      const AtlasAnim *an = &c->atlas.anims[c->idle];
      if (!an->loop && c->animMs * an->fps / 1000.0f < an->count) return;
    }
    charPlay(c, c->idle);
  }
}

// FlxEase by name ("expoOut", "quadInOut", "sineIn", ...); unknown names are linear.
static float easeValue(const char *name, float t)
{
  float (*f)(float) = NULL;
  float p = 2;
  if (strncmp(name, "expo", 4) == 0) p = 0;
  else if (strncmp(name, "quad", 4) == 0) p = 2;
  else if (strncmp(name, "cube", 4) == 0) p = 3;
  else if (strncmp(name, "quart", 5) == 0) p = 4;
  else if (strncmp(name, "quint", 5) == 0) p = 5;
  else if (strncmp(name, "sine", 4) == 0) p = -1;
  else if (strncmp(name, "linear", 6) == 0) return t;
  (void)f;
  bool in = strstr(name, "InOut") != NULL ? false : strstr(name, "In") != NULL;
  bool inOut = strstr(name, "InOut") != NULL;
  #define EASE_IN(x) (p == 0 ? ((x) <= 0 ? 0 : powf(2, 10 * ((x) - 1))) : p < 0 ? 1 - cosf((x) * (float)M_PI / 2) : powf((x), p))
  float r;
  if (inOut) r = t < 0.5f ? EASE_IN(t * 2) / 2 : 1 - EASE_IN((1 - t) * 2) / 2;
  else if (in) r = EASE_IN(t);
  else r = 1 - EASE_IN(1 - t);
  #undef EASE_IN
  return t >= 1 ? 1 : r;
}

static float stepMs(void)
{
  return 15000.0f / chartBpmAt(&chart, st.songPos);
}

// Note kinds with their own poses (chart.h): Spaghetti's Sakura sings "-joint", "-bf1" or "-bf2" poses; her misses on
// -bf1 notes use the -bf2 ones (sserafim-sakura.hxc).
static const char *KIND_SUFFIX[5][2] = {{"", ""}, {"", ""}, {"-joint", "-joint"}, {"-bf1", "-bf2"}, {"-bf2", "-bf2"}};

static void charSing(Character *c, int dir, bool miss, int kind)
{
  if (!c->loaded) return;
  int a = -1;
  if (kind >= 2 && kind <= 4)
  {
    char name[32];
    snprintf(name, sizeof(name), "%s%s%s", SING[dir], miss ? "miss" : "", KIND_SUFFIX[kind][miss]);
    a = atlasFind(&c->atlas, name);
  }
  if (a < 0) a = miss ? c->miss[dir] : c->sing[dir];
  if (a < 0) a = c->sing[dir];
  charPlay(c, a);
  c->singing = true;
  c->singUntil = st.songPos + stepMs() * (c->atlas.singQuarterSteps / 4.0f);
}

// PlayAnimation events ("hey", "cheer"): played over the dance until the animation ends.
static void charPlayEvent(Character *c, const char *name)
{
  if (!c->loaded) return;
  int a = atlasFind(&c->atlas, name);
  if (a < 0) return;
  charPlay(c, a);
  c->singing = true;
  c->singUntil = st.songPos + c->atlas.anims[a].count * 1000.0f / c->atlas.anims[a].fps;
}

static void charUpdate(Character *c, float dt)
{
  if (!c->loaded || c->anim < 0) return;
  AtlasAnim *an = &c->atlas.anims[c->anim];
  c->animMs += dt;
  c->abBodyMs += dt;
  c->abPupilMs += dt;
  int f = (int)(c->animMs * an->fps / 1000.0f);
  c->frame = an->loop ? f % an->count : (f < an->count ? f : an->count - 1);
  if (c->singing && st.songPos > c->singUntil)
  {
    c->singing = false;
    charDance(c);
  }
}

// Blazin's fight (pico-blazin.hxc, darnell-blazin.hxc): each note kind (10 + index, see convert_assets.py
// BLAZIN_KINDS) makes Pico and Darnell react, differently when the player hits or misses it.
enum { B_NONE, B_PH, B_PL, B_BL, B_DO, B_ID, B_FK, B_UP, B_UC, B_UH, B_HH, B_HL, B_HS, B_TA, B_PI, B_CR };
static const char *BLAZIN_ANIM[] = {"", "punchHigh", "punchLow", "block", "dodge", "idle", "fakeout", "uppercutPrep",
                                    "uppercut", "uppercutHit", "hitHigh", "hitLow", "hitSpin", "taunt", "pissed", "cringe"};
static const u8 BLAZIN_PICO_HIT[26] = {B_PL, B_PL, B_PL, B_PL, B_PH, B_PH, B_PH, B_PH, B_BL, B_BL, B_BL, B_DO, B_DO,
                                       B_DO, B_HH, B_HL, B_HS, B_UP, B_UC, B_ID, B_UH, B_ID, B_FK, B_TA, B_TA, B_NONE};
static const u8 BLAZIN_PICO_MISS[26] = {B_HL, B_HL, B_HL, B_HS, B_HH, B_HH, B_HH, B_HS, B_HH, B_HL, B_HS, B_HH, B_HL,
                                        B_HS, B_HH, B_HL, B_HS, B_PH, B_UC, B_ID, B_UH, B_ID, B_HH, B_TA, B_TA, B_ID};
static const u8 BLAZIN_DARNELL_HIT[26] = {B_HL, B_BL, B_DO, B_HS, B_HH, B_BL, B_DO, B_HS, B_PH, B_PL, B_PH, B_PH, B_PL,
                                          B_PH, B_PH, B_PL, B_PH, B_NONE, B_UH, B_UP, B_UC, B_ID, B_CR, B_PI, B_PI, B_FK};
static const u8 BLAZIN_DARNELL_MISS[26] = {B_PL, B_PL, B_PL, B_PL, B_PH, B_PH, B_PH, B_PH, B_PH, B_PL, B_PH, B_PH, B_PL,
                                           B_PH, B_PH, B_PL, B_PH, B_HH, B_DO, B_UP, B_UC, B_ID, B_NONE, B_PI, B_PI, B_NONE};
static bool blazinAlt[2];

static void blazinPlay(int who, int code)
{
  Character *c = &chars[who];
  if (!c->loaded || code == B_NONE) return;
  char name[24];
  if (code == B_PH || code == B_PL) // the punches alternate between their 1 and 2 versions
  {
    blazinAlt[who] = !blazinAlt[who];
    snprintf(name, sizeof(name), "%s%c", BLAZIN_ANIM[code], blazinAlt[who] ? '1' : '2');
  }
  else
    snprintf(name, sizeof(name), "%s", BLAZIN_ANIM[code]);
  // moveToFront for the attacks, moveToBack otherwise (zIndex 3000 / 2000)
  c->z = (code == B_PH || code == B_PL || code == B_UP || code == B_UC) ? 3000 : 2000;
  if (code == B_ID)
  {
    c->singing = false;
    charPlay(c, c->idle);
  }
  else
    charPlayEvent(c, name);
}

static bool blazinReact(int kind, bool miss)
{
  if (kind < 10 || kind >= 36) return false;
  int k = kind - 10;
  blazinPlay(0, (miss ? BLAZIN_PICO_MISS : BLAZIN_PICO_HIT)[k]);
  blazinPlay(1, (miss ? BLAZIN_DARNELL_MISS : BLAZIN_DARNELL_HIT)[k]);
  return true;
}

// 2hot.hxc's cans (SpraycanAtlasSprite.hxc, convert_assets.py bake_spraycan): Darnell's kickCan note sends one up
// from the pile ("Can Start"); if Pico's shot hits it, "Can Shot" with an explosion from its 3rd frame and the stage
// (not the characters nor the cans) goes 0x111111, then 0x222222 back to white over 1.4 s; otherwise it hits Pico
// ("Hit Pico") and explodes on him.
enum { CAN_UP, CAN_HIT, CAN_SHOT, CAN_BOOM_PICO };
typedef struct
{
  bool on;
  u8 state;
  float ms;
} Can;
#define MAX_CANS 4
static Can cans[MAX_CANS];
static Atlas canAtlas;
static int canAnim[5] = {-1, -1, -1, -1, -1}; // start, hit, shot, boom, boomEZ
static float canDarkMs = -1;
static int pileProp = -1;

static float canAnimMs(int which)
{
  if (which < 0 || canAnim[which] < 0) return 0;
  const AtlasAnim *an = &canAtlas.anims[canAnim[which]];
  return an->count * 1000.0f / (an->fps ? an->fps : 24);
}

// pico-playable.hxc in 2hot: Gun_Prep when he cocks the gun, shot1-4 when he fires, Pico_Bonk when the can hits him;
// a bullet casing pops out on the 3rd frame of "cock" and rolls to a stop on the floor (CasingSprite.hxc), where it
// stays for the rest of the song.
static Sfx *gunSfx[6]; // Gun_Prep, shot1-4, Pico_Bonk
static Atlas casingAtlas;
typedef struct
{
  float born, a, b; // song ms; the roll's random factors (drag 3-10, speed 1-2)
} Casing;
#define MAX_CASINGS 24
static Casing casings[MAX_CASINGS];
static int casingCount;

static void casingSpawn(void)
{
  if (!casingAtlas.frameCount) return;
  Casing *c = &casings[casingCount < MAX_CASINGS ? casingCount++ : (casingCount++ % MAX_CASINGS)];
  c->born = (float)st.songPos + 3 * 1000.0f / 24;
  c->a = 3 + 7 * (rand() / (float)RAND_MAX);
  c->b = 1 + rand() / (float)RAND_MAX;
}

static void casingDraw(float depth)
{
  if (!casingAtlas.frameCount || !chars[0].loaded) return;
  int pop = atlasFind(&casingAtlas, "pop"), bullet = atlasFind(&casingAtlas, "bullet");
  if (pop < 0 || bullet < 0) return;
  float bx = chars[0].x - (camX - TOP_W / 2), by = chars[0].y - (camY - TOP_H / 2);
  int n = casingCount < MAX_CASINGS ? casingCount : MAX_CASINGS;
  for (int i = 0; i < n; i++)
  {
    const Casing *c = &casings[i];
    float since = (float)st.songPos - c->born;
    if (since < 0) continue;
    const AtlasAnim *pa = &casingAtlas.anims[pop];
    int f = (int)(since * 24 / 1000.0f);
    if (f < pa->count)
    {
      atlasDrawFrameScaled(&casingAtlas, pa->frames[f], bx, by, depth, 1.0f, stageZoom);
      continue;
    }
    // startRoll: velocity 20 * b px/s slowed by a * b px/s2, turning from 125.1 degrees at 100 deg/s slowed by
    // (drag / velocity) * 100 deg/s2; both stop after 20 / a seconds.
    float t = (since - pa->count * 1000.0f / 24) / 1000.0f, stop = 20.0f / c->a;
    if (t > stop) t = stop;
    float dx = 20 * c->b * t - 0.5f * c->a * c->b * t * t;
    float ang = 125.1f + 100 * t - 0.5f * 5 * c->a * t * t;
    const AtlasFrame *fr = &casingAtlas.frames[casingAtlas.anims[bullet].frames[0]];
    float k = TOP_W / 1280.0f * stageZoom;
    C2D_DrawImageAtRotated(fr->image, bx + casingAtlas.originX * stageZoom + dx * k, by + casingAtlas.originY * stageZoom, depth,
                           ang * (float)M_PI / 180, NULL, stageZoom, stageZoom);
  }
}

static void canSpawn(void)
{
  if (!canAtlas.frameCount) return;
  for (int i = 0; i < MAX_CANS; i++)
    if (!cans[i].on)
    {
      cans[i] = (Can){true, CAN_UP, 0};
      return;
    }
}

static void canShoot(void)
{
  for (int i = 0; i < MAX_CANS; i++)
    if (cans[i].on && cans[i].state == CAN_UP)
    {
      cans[i].state = CAN_SHOT;
      cans[i].ms = 0;
      canDarkMs = 0;
      return;
    }
}

static void canUpdate(float dt)
{
  if (canDarkMs >= 0 && (canDarkMs += dt) > 1450) canDarkMs = -1;
  for (int i = 0; i < MAX_CANS; i++)
  {
    Can *c = &cans[i];
    if (!c->on) continue;
    c->ms += dt;
    if (c->state == CAN_UP && c->ms >= canAnimMs(0)) c->state = CAN_HIT, c->ms = 0;
    else if (c->state == CAN_HIT && c->ms >= canAnimMs(1)) c->state = CAN_BOOM_PICO, c->ms = 0;
    else if (c->state == CAN_SHOT && c->ms >= fmaxf(canAnimMs(2), 125 + canAnimMs(3))) c->on = false;
    else if (c->state == CAN_BOOM_PICO && c->ms >= canAnimMs(4)) c->on = false;
  }
}

static void canDrawAnim(int which, float ms, float x, float y, float depth)
{
  if (which < 0 || canAnim[which] < 0 || ms < 0) return;
  const AtlasAnim *an = &canAtlas.anims[canAnim[which]];
  int f = (int)(ms * an->fps / 1000.0f);
  if (f >= an->count) return;
  atlasDrawFrameScaled(&canAtlas, an->frames[f], x, y, depth, 1.0f, stageZoom);
}

// The cans (explosions = false) or their explosions, from the can's corner: the pile - (10, 550).
static void canDraw(bool explosions, float depth)
{
  if (pileProp < 0) return;
  const Prop *pr = &props[pileProp];
  float k = TOP_W / 1280.0f * stageZoom;
  float x = pr->x - 10 * k - (camX - TOP_W / 2), y = pr->y - 550 * k - (camY - TOP_H / 2);
  for (int i = 0; i < MAX_CANS; i++)
  {
    const Can *c = &cans[i];
    if (!c->on) continue;
    if (!explosions)
      canDrawAnim(c->state == CAN_UP ? 0 : c->state == CAN_HIT ? 1 : c->state == CAN_SHOT ? 2 : -1, c->ms, x, y, depth);
    else if (c->state == CAN_SHOT)
      canDrawAnim(3, c->ms - 125, x, y, depth);
    else if (c->state == CAN_BOOM_PICO)
      canDrawAnim(4, c->ms, x, y, depth);
  }
}

// Stress's running tankmen (TankmanSpriteGroup.hxc, TankmanSprite.hxc): 1 in 16 of the picospeaker notes
// (songs/<id>/tankmen.txt) sends one running 3 s ahead, at most 4 at once, at zIndex 30. Notes 2-3 come from
// the left (flipped), 0-1 from the right; x = 1280 * 0.02 - end + (song - time) * speed, or 1280 * 0.74 + end - ...,
// y 250-300. At its time it is shot ("John Shot 1/2", moved by -(300, 200)), flickers from its 10th frame for
// 0.3 s (every 0.1 s) and 0.3 s (every 0.05 s), then is gone.
typedef struct
{
  bool on, right;
  u8 shotAnim;
  float time, end, speed, y, runStart;
} Tankman;
static Tankman tankmen[4];
static float *tmTimes;
static u8 *tmDirs;
static int tmCount, tmNext;
static Atlas tmAtlas;
static int tmAnim[6] = {-1, -1, -1, -1, -1, -1}; // run, shot1, shot2, then the flipped ones

static float frand(float a, float b)
{
  return a + (b - a) * (rand() / (float)RAND_MAX);
}

static void tankmenLoad(void)
{
  tmCount = tmNext = 0;
  memset(tankmen, 0, sizeof(tankmen));
  char path[96];
  snprintf(path, sizeof(path), DATA "/songs/%s/tankmen.txt", song->id);
  FILE *f = fopen(path, "r");
  if (!f) return;
  if (!atlasLoad(&tmAtlas, DATA "/gfx", "tankmen"))
  {
    fclose(f);
    return;
  }
  static const char *names[6] = {"run", "shot1", "shot2", "runF", "shot1F", "shot2F"};
  for (int i = 0; i < 6; i++)
    tmAnim[i] = atlasFind(&tmAtlas, names[i]);
  int cap = 0;
  float t;
  int d;
  while (fscanf(f, "%f %d", &t, &d) == 2)
  {
    if (rand() % 16) continue; // FlxG.random.bool(1 / 16 * 100)
    if (tmCount == cap)
    {
      cap = cap ? cap * 2 : 64;
      tmTimes = realloc(tmTimes, cap * sizeof(float));
      tmDirs = realloc(tmDirs, cap);
    }
    tmTimes[tmCount] = t;
    tmDirs[tmCount++] = d;
  }
  fclose(f);
  logLine("tankmen: %d of the picospeaker notes", tmCount);
}

static void tankmenFree(void)
{
  atlasFree(&tmAtlas);
  free(tmTimes);
  free(tmDirs);
  tmTimes = NULL;
  tmDirs = NULL;
  tmCount = tmNext = 0;
}

static void tankmenUpdate(void)
{
  if (!tmAtlas.frameCount) return;
  float pos = (float)st.songPos;
  while (tmNext < tmCount && tmTimes[tmNext] <= pos + 3000)
  {
    // FlxTypedGroup.recycle with 4 at most: a free one, else the oldest is reused.
    int slot = 0;
    for (int i = 0; i < 4; i++)
      if (!tankmen[i].on)
      {
        slot = i;
        break;
      }
      else if (tankmen[i].time < tankmen[slot].time) slot = i;
    Tankman *m = &tankmen[slot];
    m->on = true;
    m->time = tmTimes[tmNext];
    m->right = !(tmDirs[tmNext] == 2 || tmDirs[tmNext] == 3);
    m->end = frand(50, 200);
    m->speed = frand(0.6f, 1.0f);
    m->y = 200 + 50 + rand() % 51;
    m->shotAnim = 1 + rand() % 2;
    m->runStart = frand(0, 1000);
    tmNext++;
  }
}

static void tankmenDraw(float depth)
{
  if (!tmAtlas.frameCount) return;
  float pos = (float)st.songPos, k = TOP_W / 1280.0f * stageZoom;
  for (int i = 0; i < 4; i++)
  {
    Tankman *m = &tankmen[i];
    if (!m->on) continue;
    float since = pos - m->time;
    bool shot = since >= 0;
    float x = m->right ? 1280 * 0.74f + m->end - (shot ? 0 : since) * m->speed : 1280 * 0.02f - m->end + (shot ? 0 : since) * m->speed;
    float y = m->y;
    int which = (shot ? m->shotAnim : 0) + (m->right ? 0 : 3); // flipX = !goingRight
    if (tmAnim[which] < 0) continue;
    const AtlasAnim *an = &tmAtlas.anims[tmAnim[which]];
    int f;
    if (!shot) f = (int)((m->runStart + pos) * an->fps / 1000.0f) % an->count;
    else
    {
      x -= 300;
      y -= 200;
      float flick = since - 10 * 1000.0f / 24; // FlxFlicker from the shot's 10th frame
      if (flick >= 600)
      {
        m->on = false;
        continue;
      }
      if (flick >= 0 && (int)(flick < 300 ? flick / 100 : (flick - 300) / 50) % 2 == 0) continue;
      f = (int)(since * an->fps / 1000.0f);
      if (f >= an->count) f = an->count - 1;
    }
    atlasDrawFrameScaled(&tmAtlas, an->frames[f], x * k - (camX - TOP_W / 2), y * k - (camY - TOP_H / 2), depth, 1.0f, stageZoom);
  }
}

// Every character that sings on `side`'s notes (sserafimSing switches them between the player and the opponent).
static void singAll(int side, int dir, bool miss, int kind)
{
  if (side == 0 && blazinReact(kind, miss)) return;
  // darnell.hxc / pico-playable.hxc: 2hot's can (40-42 Darnell's lightCan, kickCan, kneeCan; 43-44 Pico's cock and
  // shot, shootMISS when the shot is missed).
  if (kind >= 40 && kind <= 44)
  {
    if (kind == 41) canSpawn();
    if (kind == 44 && !miss) canShoot();
    if (kind == 43 && !miss)
    {
      sfxPlay(gunSfx[0], 1.0f);
      casingSpawn();
    }
    if (kind == 44) sfxPlay(miss ? gunSfx[5] : gunSfx[1 + rand() % 4], 1.0f);
    static const char *CAN_ANIM[5] = {"lightCan", "kickCan", "kneeCan", "cock", "shoot"};
    Character *c = &chars[kind <= 42 ? 1 : 0];
    charPlayEvent(c, miss && kind >= 43 ? "shootMISS" : CAN_ANIM[kind - 40]);
    return;
  }
  for (int i = 0; i < NCHARS; i++)
  {
    // sserafim-sakura.hxc: her note kinds (Boyfriend's poses and the joint ones) play whoever is set to sing.
    bool own = side == 0 && i == 0 && kind >= 2 && kind <= 4;
    if (chars[i].loaded && (chars[i].sings == side || own)) charSing(&chars[i], dir, miss, kind);
  }
}

static void holdAll(int side)
{
  for (int i = 0; i < NCHARS; i++)
    if (chars[i].loaded && (chars[i].sings == side || (side == 0 && i == 0 && chars[i].singing)))
      chars[i].singUntil = st.songPos + stepMs() * 2;
}

// Flixel's parallax with the camera zoomed around the screen's centre: screen = (pos - scroll * camScroll - centre) *
// zoom + centre. Positions here are already multiplied by the stage's zoom, so a layer with scroll s < 1 also moves
// by centre * (1 - s) * (1 - zoom) (Blazin's sky: 50 x 28 px at zoom 0.75).
static float parallaxX(float x, float scroll)
{
  return x - (camX - TOP_W / 2) * scroll + TOP_W / 2 * (1 - scroll) * (1 - stageZoom);
}

static float parallaxY(float y, float scroll)
{
  return y - (camY - TOP_H / 2) * scroll + TOP_H / 2 * (1 - scroll) * (1 - stageZoom);
}

// spookyMansionErect.hxc's lightning: the characters vanish (alpha 0), come back at 0.06 s, vanish again at 0.12 s and
// fade back in over 1.5 s. The stage's own three characters only.
static float charAlpha(const Character *c)
{
  if (charFadeInAt < 0 || c->isTwin || c > &chars[2]) return 1.0f;
  float t = stageMs - charFadeInAt;
  if (t < 60) return 0.0f;
  if (t < 120) return 1.0f;
  float a = (t - 120) / 1500.0f;
  return a >= 1 ? 1.0f : a;
}

// Poses the lit copy like its owner (bf-dark.hxc: normalChar.playAnimation(name) on every animation).
static void twinSync(Character *t, const Character *c)
{
  const char *name = c->atlas.anims[c->anim].name;
  if (t->anim < 0 || strcmp(t->atlas.anims[t->anim].name, name) != 0)
  {
    int a = atlasFind(&t->atlas, name);
    if (a < 0) a = t->idle >= 0 ? t->idle : t->danceL;
    t->anim = a;
  }
  if (t->anim >= 0)
  {
    int n = t->atlas.anims[t->anim].count;
    t->frame = c->frame < n ? c->frame : n - 1;
  }
  t->abBodyMs = c->abBodyMs;
  t->abPupilMs = c->abPupilMs;
  t->abPupilFrom = c->abPupilFrom;
  t->abPupilTo = c->abPupilTo;
  t->abRight = c->abRight;
  t->hidden = c->hidden;
}

static bool drawingTwin;

static void charDraw(Character *c, float depth)
{
  if (!c->loaded || c->anim < 0 || c->hidden || (c->isTwin && !drawingTwin)) return;
  float alpha = charAlpha(c);
  if (c->twin && c->twin->loaded && alpha < 1.0f)
  {
    twinSync(c->twin, c);
    drawingTwin = true;
    charDraw(c->twin, depth - 0.002f);
    drawingTwin = false;
  }
  AtlasAnim *an = &c->atlas.anims[c->anim];
  float k = stageZoom * c->atlas.drawScale * c->stageScale;
  // Flixel's parallax, like the props'.
  // Stage.addCharacter: the frame (scaled by the stage's scale too) has its centre bottom on the stage position, then
  // the global offsets are added unscaled by the stage.
  float k0 = k / c->stageScale;
  float x = parallaxX(c->x, c->scrollX) - (c->atlas.originX + an->offX) * k + c->atlas.goffX * k0;
  float y = parallaxY(c->y, c->scrollY) - (c->atlas.originY + an->offY) * k + c->atlas.goffY * k0;
  if (c->abBody >= 0)
  {
    // The A-Bot is placed from Nene's position, not moved by her animations' offsets.
    float ax = x + an->offX * k, ay = y + an->offY * k;
    // eyes' white box, stereo background, pupils, visualiser bars, then the speaker (nene.hxc's zIndex order)
    const Atlas *a = &c->atlas;
    if (c->abEyes >= 0) atlasDrawFrameScaled(a, a->anims[c->abEyes].frames[0], ax, ay, depth, alpha, k);
    if (c->abBg >= 0) atlasDrawFrameScaled(a, a->anims[c->abBg].frames[0], ax, ay, depth, alpha, k);
    if (c->abPupilL >= 0) // the pixel A-Bot's head turns left or right and stays
    {
      bool right = c->abPupilFrom >= 17;
      const AtlasAnim *pa = &a->anims[right && c->abPupilR >= 0 ? c->abPupilR : c->abPupilL];
      int f = (int)(c->abPupilMs * 24 / 1000.0f);
      atlasDrawFrameScaled(a, pa->frames[f < pa->count ? f : pa->count - 1], ax, ay, depth, alpha, k);
    }
    if (c->abSpeaker >= 0)
    {
      const AtlasAnim *sa = &a->anims[c->abSpeaker];
      int f = (int)(c->abBodyMs * 24 / 1000.0f);
      atlasDrawFrameScaled(a, sa->frames[f < sa->count ? f : sa->count - 1], ax, ay, depth, alpha, k);
    }
    if (c->abBack >= 0) atlasDrawFrameScaled(a, a->anims[c->abBack].frames[0], ax, ay, depth, alpha, k);
    if (c->abPupil >= 0)
    {
      const AtlasAnim *pa = &a->anims[c->abPupil];
      int f = c->abPupilFrom + (int)(c->abPupilMs * 24 / 1000.0f);
      if (f > c->abPupilTo) f = c->abPupilTo;
      if (f >= pa->count) f = pa->count - 1;
      atlasDrawFrameScaled(a, pa->frames[f], ax, ay, depth, alpha, k);
    }
    if (vizTrack && st.started)
    {
      u32 t = (u32)(st.songPos * 24 / 1000.0f);
      if (t < vizTicks)
        for (int b = 0; b < 7; b++)
        {
          int v = vizTrack[t * 7 + b];
          if (v == 0 || c->abViz[b] < 0) continue;
          const AtlasAnim *va = &a->anims[c->abViz[b]];
          atlasDrawFrameScaled(a, va->frames[(v - 1) < va->count ? v - 1 : va->count - 1], ax, ay, depth, alpha, k);
        }
    }
    bool pixelBot = c->abBodyR >= 0;
    const AtlasAnim *ba = &a->anims[pixelBot && c->abRight ? c->abBodyR : c->abBody];
    int f = (pixelBot ? 0 : 1) + (int)(c->abBodyMs * 24 / 1000.0f);
    if (f >= ba->count) f = ba->count - 1;
    atlasDrawFrameScaled(a, ba->frames[f], ax, ay, depth, alpha, k);
  }
  for (int i = 0; i < 2; i++)
  {
    int layer = i == 0 ? c->back : c->under;
    if (layer < 0) continue;
    const AtlasAnim *u = &c->atlas.anims[layer];
    atlasDrawFrameScaled(&c->atlas, u->frames[c->frame < u->count ? c->frame : u->count - 1], x, y, depth, alpha, k);
  }
  if (alpha > 0.0f) atlasDrawFrameScaled(&c->atlas, an->frames[c->frame], x, y, depth, alpha, k);
  if (c->mouthSlot >= 0 && c->mouthG && c->mouthG[c->anim] && c->frame < c->mouthCount[c->anim])
  {
    // SserafimLipSyncSprite: frame (song position * 24) - 1 while the character sings, else its first frame.
    const float *g = c->mouthG[c->anim][c->frame];
    int slot = c->mouthSlot;
    int t = c->sings == 0 ? (int)floorf(st.songPos / 1000.0f * 24) - 1 : 0;
    if (t < 0) t = 0;
    if (!isnan(g[0]) && mouthTrackLen[slot])
    {
      if ((u32)t >= mouthTrackLen[slot]) t = mouthTrackLen[slot] - 1;
      int f = mouthTrack[slot][t];
      const Atlas *ma = &mouthAtlas[slot];
      if (f < ma->frameCount)
      {
        const AtlasFrame *fr = &ma->frames[f];
        float ms = 1.0f / ma->drawScale; // baked pixels per lip sync unit
        float cx = (fr->left + fr->sub.width / 2.0f) / ms, cy = (fr->top + fr->sub.height / 2.0f) / ms;
        float px = g[0] * cx + g[2] * cy + g[4], py = g[1] * cx + g[3] * cy + g[5];
        float sx = sqrtf(g[0] * g[0] + g[1] * g[1]) / ms, sy = sqrtf(g[2] * g[2] + g[3] * g[3]) / ms;
        float det = g[0] * g[3] - g[1] * g[2];
        float ang = atan2f(g[1], g[0]);
        if (det < 0) // mirrored: flip x, the rotation comes from the y axis
        {
          ang = atan2f(-g[2], g[3]);
          sx = -sx;
        }
        C2D_ImageTint tint;
        C2D_PlainImageTint(&tint, C2D_Color32(0, 0, 0, 255), atlasShade);
        // citro2d flips the texture for a negative width but builds the quad from |width| and the given centre, so the
        // centre is passed as half the absolute size: the mouth stays centred on (px, py) and turns around it.
        float qw = fr->sub.width * sx * k, qh = fr->sub.height * sy * k;
        C2D_DrawParams dp = {{x + px * k, y + py * k, qw, qh}, {fabsf(qw) / 2, fabsf(qh) / 2}, depth + 0.001f, ang};
        C2D_DrawImage(fr->image, &dp, atlasShade > 0 ? &tint : NULL);
      }
    }
  }
}

static void charFocus(int who)
{
  Character *c = &chars[who];
  if (!c->loaded) c = &chars[1];
  if (!c->loaded) return;
  float k = stageZoom * c->atlas.drawScale * c->stageScale;
  // resetCameraFocusPoint: feet + global offsets + camera offsets - half the frame's height (only the frame is scaled
  // by the stage's character scale).
  float k0 = k / c->stageScale;
  camTargetX = c->x + c->atlas.camX * k0 + c->camOffX;
  camTargetY = c->y + c->atlas.camY * k0 - c->atlas.frameH * k / 2 + c->camOffY;
}

// FlxCamera's follow: each frame the camera moves 1 - (1 - followLerp)^(elapsed * 60) of the way to its target;
// PlayState's followLerp is Constants.DEFAULT_CAMERA_FOLLOW_RATE (0.04).
static float camFollow(float lerp, float dt)
{
  return 1.0f - powf(1.0f - lerp, dt * 60.0f / 1000.0f);
}

// phillyTrainErect.hxc's cutscene before Pico (Pico Mix): two Picos (char-dop-*, see convert_assets.py
// bake_doppelganger) stand in for Pico and his double, one shoots (50/50) and the other spits his cigarette, over 13 s
// of music; the camera goes to their middle, the spitter at 4 s, the shooter at 6.3 s and the spitter again at 8.75 s.
// Then the countdown starts. A skips it.
static Character *dopChar[2];
static float dopMs, dopFocus[3][2];

// cameraFocusPoint: the frame's centre plus the character's camera offsets (not the stage's).
static void focusPoint(const Character *c, float *x, float *y)
{
  float k = stageZoom * c->atlas.drawScale * c->stageScale, k0 = k / c->stageScale;
  *x = c->x + c->atlas.camX * k0;
  *y = c->y + c->atlas.camY * k0 - c->atlas.frameH * k / 2;
}

static void dopEnd(void)
{
  for (int i = 0; i < 2; i++)
  {
    if (dopChar[i]) charFree(dopChar[i]);
    dopChar[i] = NULL;
    chars[i].hidden = false;
  }
  hudHidden = false;
}

static bool dopStart(void)
{
  if (strcmp(song->id, "pico-pico") != 0 || !chars[0].loaded || !chars[1].loaded) return false;
  bool playerShoots = rand() % 2;
  const char *ids[2] = {playerShoots ? "dop-shootPlayer" : "dop-cigarettePlayer", playerShoots ? "dop-cigaretteOpponent" : "dop-shootOpponent"};
  int slot = 3;
  for (int i = 0; i < 2; i++)
  {
    while (slot < NCHARS && chars[slot].loaded) slot++;
    if (slot >= NCHARS || !charLoad(&chars[slot], ids[i]))
    {
      dopEnd();
      return false;
    }
    Character *d = dopChar[i] = &chars[slot];
    const Character *o = &chars[i]; // 0: Pico (the player), 1: his double (the opponent)
    d->x = o->x;
    d->y = o->y;
    d->scrollX = o->scrollX;
    d->scrollY = o->scrollY;
    d->sings = -1;
    d->noDance = true;
    d->anim = 0;
    d->animMs = 0;
    d->frame = 0;
  }
  chars[0].hidden = chars[1].hidden = true;
  dopChar[0]->z = chars[0].z + 1;
  dopChar[1]->z = playerShoots ? dopChar[0]->z - 1 : dopChar[0]->z + 1;
  float sx, sy, cx, cy;
  focusPoint(&chars[playerShoots ? 0 : 1], &sx, &sy);
  focusPoint(&chars[playerShoots ? 1 : 0], &cx, &cy);
  dopFocus[0][0] = (sx + cx) / 2;
  dopFocus[0][1] = (sy + cy) / 2;
  dopFocus[1][0] = cx;
  dopFocus[1][1] = cy;
  dopFocus[2][0] = sx;
  dopFocus[2][1] = sy;
  camTargetX = dopFocus[0][0];
  camTargetY = dopFocus[0][1];
  dopMs = 0;
  hudHidden = true;
  audioClose(0);
  audioClose(1);
  if (audioOpen(0, DATA "/music/doppelganger.ogg"))
  {
    audioSetLoop(0, false);
    audioPlay();
  }
  cutMode = CUT_DOP;
  logLine("doppelganger cutscene: %s shoots", playerShoots ? "the player" : "the opponent");
  return true;
}

// ------------------------------------------------------------------ loading

void playExit(void)
{
  for (int i = 0; i < 2; i++)
  {
    sfxFree(thunder[i]);
    thunder[i] = NULL;
  }
  sfxFree(trainSfx);
  trainSfx = NULL;
  for (int i = 0; i < 2; i++)
  {
    sfxFree(carSfx[i]);
    carSfx[i] = NULL;
  }
  cutsceneStop();
  dialogueStop();
  if (death != DEATH_NONE) leaveDeath();
  cutMode = CUT_NONE;
  audioClose(0);
  audioClose(1);
  chartFree(&chart);
  atlasFree(&stageAtlas);
  atlasFree(&canAtlas);
  atlasFree(&casingAtlas);
  for (int i = 0; i < 6; i++)
  {
    sfxFree(gunSfx[i]);
    gunSfx[i] = NULL;
  }
  pileProp = -1;
  tankmenFree();
  atlasFree(&hud);
  atlasFree(&icons);
  for (int i = 0; i < NCHARS; i++)
    charFree(&chars[i]);
  memset(chars, 0, sizeof(chars));
  free(vizTrack);
  vizTrack = NULL;
  vizTicks = 0;
  for (int i = 0; i < 2; i++)
  {
    if (mouthName[i][0]) atlasFree(&mouthAtlas[i]);
    free(mouthTrack[i]);
    mouthTrack[i] = NULL;
    mouthTrackLen[i] = 0;
    mouthName[i][0] = 0;
  }
  propCount = overlayCount = backdropCount = 0;
  for (int i = 0; i < 4; i++)
  {
    sfxFree(sserafimSfx[i]);
    sserafimSfx[i] = NULL;
  }
  sserafim = false;
  for (int i = 0; i < 3; i++)
  {
    sfxFree(lightningSfx[i]);
    lightningSfx[i] = NULL;
  }
  blazinStage = false;
}

static int cmpProp(const void *a, const void *b)
{
  return ((const Prop *)a)->z - ((const Prop *)b)->z;
}

static void setPropAlpha(const char *name, float alpha)
{
  for (int i = 0; i < propCount; i++)
    if (strcmp(props[i].name, name) == 0)
    {
      props[i].alpha = alpha;
      props[i].fadeLen = 0;
    }
}

// The prop shows at `amount` and fades out over `seconds` (cubeInOut).
static void flashProp(const char *name, float amount, float seconds, u32 tint)
{
  for (int i = 0; i < propCount; i++)
    if (strcmp(props[i].name, name) == 0)
    {
      props[i].alpha = props[i].fadeFrom = amount;
      props[i].fadeStart = stageMs;
      props[i].fadeLen = seconds * 1000.0f;
      if (tint) props[i].tint = tint;
    }
}

static float cubeInOut(float t)
{
  return t < 0.5f ? 4 * t * t * t : 1 - powf(-2 * t + 2, 3) / 2;
}

// sineOut progress (0-1) of the dust clearing over `secs`.
static float clearProgress(float secs)
{
  if (clearAt < 0) return 0;
  float t = (stageMs - clearAt) / (secs * 1000.0f);
  return t >= 1 ? 1 : sinf(t * (float)M_PI / 2);
}

static float eventDarkness(void)
{
  if (darkLen <= 0) return darkTo;
  float t = (stageMs - darkStart) / darkLen;
  if (t >= 1) return darkTo;
  float e = -(cosf((float)M_PI * t) - 1) / 2; // sineInOut
  return darkFrom + (darkTo - darkFrom) * e;
}

// The events' darkness and the dusty start (the shaders' brightness -74, back to 0 over 24 s once the door is open).
static float sceneDarkness(void)
{
  float dust = 0.29f * (1 - clearProgress(24));
  return 1 - (1 - eventDarkness()) * (1 - dust);
}

static Overlay *findOverlay(const char *name)
{
  for (int i = 0; i < overlayCount; i++)
    if (strcmp(overlays[i].name, name) == 0) return &overlays[i];
  return NULL;
}

// sserafim.hxc after a (re)start: only Yunjin, behind the closed door; nobody sings on the player's notes yet; the
// opponent's icon shows once the door is kicked open.
static void sserafimReset(void)
{
  for (int k = 0; k < 6; k++)
  {
    Character *c = &chars[SSERAFIM_CHAR[k]];
    c->hidden = k != 0;
    c->sings = 1;
    c->variant[0] = 0;
  }
  chars[3].noDance = true;
  chars[3].singing = false;
  charPlay(&chars[3], atlasFind(&chars[3].atlas, "doorclosed"));
  static const char *dark[] = {"solidCover", "truckLight1", "truckLight2", "backLightColor", "backLightWhite", "truckDoor"};
  for (int i = 0; i < 6; i++)
    setPropAlpha(dark[i], 0.0f);
  darkFrom = darkTo = darkLen = 0;
  clearAt = -1;
  whiteMs = doorAt = endAt = -1;
  endStep = 0;
  hudHidden = pulseOn = false;
  oppIconHidden = true;
  iconOverride[0][0] = iconOverride[1][0] = 0;
  for (int i = 0; i < overlayCount; i++)
    overlays[i].shown = false;
}

static void sserafimUpdate(float dt)
{
  stageMs += dt;
  for (int i = 0; i < propCount; i++)
  {
    Prop *p = &props[i];
    if (p->fadeLen <= 0) continue;
    float t = (stageMs - p->fadeStart) / p->fadeLen;
    if (t >= 1)
    {
      p->alpha = 0;
      p->fadeLen = 0;
    }
    else
      p->alpha = p->fadeFrom * (1 - cubeInOut(t));
  }
  if (whiteMs >= 0 && (whiteMs += dt) > whiteLen) whiteMs = -1;
  if (doorAt >= 0 && stageMs >= doorAt)
  {
    setPropAlpha("truckDoor", 1.0f); // from frame 23 of the kick the door is no longer part of her animation
    doorAt = -1;
  }
  if (endAt < 0) return;
  // The script ends the song itself (endSong at 9 s): neither the last note nor the end of the audio does.
  st.finished = false;
  // endStuff(): "SEE YOU" 1 after 0.05 s (black cover, no HUD), "SEE YOU" 2 at 4 s, nothing at 8 s, the end at 9 s.
  float t = stageMs - endAt;
  Overlay *o1 = findOverlay("end1"), *o2 = findOverlay("end2");
  if (endStep == 0 && t >= 50)
  {
    endStep = 1;
    if (o1) o1->shown = true;
    setPropAlpha("solidCover", 1.0f);
    hudHidden = true;
  }
  if (endStep == 1 && t >= 4000)
  {
    endStep = 2;
    if (o1) o1->shown = false;
    if (o2) o2->shown = true;
    sfxPlay(sserafimSfx[3], 1.0f);
  }
  if (endStep == 2 && t >= 8000)
  {
    endStep = 3;
    if (o2) o2->shown = false;
  }
  if (endStep == 3 && t >= 9000)
  {
    endStep = 4;
    endAt = -1;
    st.finished = true;
  }
}

static void sserafimEvent(const CameraEvent *ev)
{
  switch (ev->type)
  {
    case EV_SSERAFIM_SHOW:
      for (int k = 0; k < 5; k++) // Girlfriend's visibility is not part of this event
        chars[SSERAFIM_CHAR[k]].hidden = !(ev->target & (1 << k));
      break;
    case EV_SSERAFIM_SING:
      for (int k = 0; k < 6; k++)
        chars[SSERAFIM_CHAR[k]].sings = (ev->target & (1 << k)) ? 0 : 1;
      break;
    case EV_SSERAFIM_DARK:
      darkFrom = eventDarkness();
      darkTo = ev->a;
      darkStart = stageMs;
      darkLen = ev->b * 1000.0f;
      break;
    case EV_SSERAFIM_LIGHTS:
      flashProp("truckLight1", ev->a, ev->b, 0);
      flashProp("truckLight2", ev->a, ev->b, 0);
      break;
    case EV_SSERAFIM_COVER: setPropAlpha("solidCover", ev->target ? 1.0f : 0.0f); break;
    case EV_SSERAFIM_FLASH:
      whiteMs = 0;
      whiteLen = ev->a * 1000.0f;
      break;
    case EV_SSERAFIM_PULSE:
      pulseOn = ev->target > 0;
      pulseCount = ev->target > 4 ? 4 : ev->target;
      memcpy(pulseColor, ev->name, sizeof(u32) * pulseCount);
      pulseLen = ev->a;
      break;
    case EV_SSERAFIM_KICK:
      if (ev->target)
      {
        charPlayEvent(&chars[3], "kick2");
        chars[3].noDance = false;
        sfxPlay(sserafimSfx[1], 1.0f);
        oppIconHidden = false;
        chars[2].hidden = false; // the real Girlfriend shows up
        doorAt = stageMs + 23 * 1000.0f / 24;
        clearAt = stageMs; // startClear()
      }
      else
      {
        charPlayEvent(&chars[3], "kick1");
        sfxPlay(sserafimSfx[0], 1.0f);
      }
      break;
    case EV_SSERAFIM_END:
      endAt = stageMs;
      endStep = 0;
      sfxPlay(sserafimSfx[2], 1.0f);
      break;
    case EV_SSERAFIM_BEAUTIFUL: snprintf(chars[2].variant, sizeof(chars[2].variant), "%s", ev->target ? "-beautiful" : ""); break;
  }
}

// The lights behind the truck flash on every beat in the event's colours (flashBackLight).
static void sserafimBeat(int beat)
{
  if (!pulseOn || pulseCount <= 0) return;
  u32 c = pulseColor[beat % pulseCount];
  float amount = (c >> 24) / 255.0f;
  flashProp("backLightColor", amount * 0.8f, pulseLen, c & 0xFFFFFF);
  flashProp("backLightWhite", amount * 0.7f, pulseLen, 0);
}

static void resetSong(void)
{
  casingCount = 0;
  tmNext = 0; // the tankmen and cans start over with the song
  memset(tankmen, 0, sizeof(tankmen));
  memset(cans, 0, sizeof(cans));
  canDarkMs = -1;
  for (u32 i = 0; i < chart.noteCount; i++)
  {
    chart.notes[i].hit = chart.notes[i].missed = 0;
    chart.notes[i].held = 0;
  }
  int keepLoad = st.loadMs;
  u32 keepTex = st.textureKB;
  memset(&st, 0, sizeof(st));
  st.loadMs = keepLoad;
  st.textureKB = keepTex;
  memset(strumConfirm, 0, sizeof(strumConfirm));
  memset(&popup, 0, sizeof(popup));
  st.health = HEALTH_MAX / 2;
  bopMul = hudZoom = camZoom = zoomFrom = zoomTo = 1.0f;
  bopIntensity = 1.015f;
  zoomRate = 4;
  lightningBeat = 0;
  lightningOffset = 8;
  trainMoving = trainStarted = trainFinishing = false;
  trainCooldown = 0;
  trainCars = 8;
  trainX = 2000;
  carDriving = false;
  carCanDrive = true;
  carX = -12600;
  carY = 160;
  flashMs = 1000;
  zoomLength = 0;
  for (int i = 0; i < 4; i++)
    splashMs[i] = -1;
  trafficLast = 0;
  trafficEvery = 8;
  for (int i = 0; i < propCount; i++)
    if (props[i].holdLast)
    {
      props[i].right = false;
      props[i].animMs = 1e9f;
    }
  nextNote = nextEvent = 0;
  lastBeat = -1;
  lastCountdown = 99;
  charFocus(1);
  camTweenLen = 0;
  if (blazinStage)
  {
    // phillyBlazin.hxc initializeCamera(): Girlfriend's focus point + (50, -90), and no camera events after.
    charFocus(2);
    camTargetX += 50 * TOP_W / 1280.0f * stageZoom;
    camTargetY -= 90 * TOP_W / 1280.0f * stageZoom;
  }
  if (sserafim)
  {
    // playCutsceneFromRestart(): the camera at (1070, 470), zoom 0.55.
    camTargetX = 1070 * TOP_W / 1280.0f * stageZoom;
    camTargetY = 470 * TOP_W / 1280.0f * stageZoom;
    camZoom = zoomFrom = zoomTo = 0.55f / stageZoom;
  }
  camX = camTargetX;
  camY = camTargetY;
  st.songPos = -60000.0f / chartBpmAt(&chart, 0) * 5;
  startTick = svcGetSystemTick();
  lastAudioPos = -1;
  stageMs = 0;
  charFadeInAt = -1;
  if (sserafim) sserafimReset();
  for (int i = 0; i < NCHARS; i++)
    if (chars[i].loaded) charDance(&chars[i]);
}

// The last two fields of a stage line, "...|name|alpha", when the line has at least `pipes` separators.
static void lineTail(const char *line, int pipes, char *name, int size, float *alpha)
{
  int n = 0;
  const char *last = NULL, *prev = NULL;
  for (const char *q = line; *q; q++)
    if (*q == '|')
    {
      n++;
      prev = last;
      last = q;
    }
  if (n < pipes || !last || !prev) return;
  *alpha = (float)atof(last + 1);
  int len = (int)(last - prev - 1);
  if (len >= size) len = size - 1;
  memcpy(name, prev + 1, len);
  name[len] = 0;
}

bool playEnter(int index, const char *d)
{
  u64 t0 = svcGetSystemTick();
  playExit();
  songIndex = index;
  snprintf(diff, sizeof(diff), "%s", d);
  song = &songs[index];
  char path[160];
  snprintf(path, sizeof(path), DATA "/songs/%s/%s.chart", song->id, diff);
  if (!chartLoad(&chart, path)) return false;
  snprintf(path, sizeof(path), "hud-%s", song->noteStyle);
  if (!atlasLoad(&hud, DATA "/gfx", path)) atlasLoad(&hud, DATA "/gfx", "hud-funkin");
  atlasLoad(&icons, DATA "/gfx", "icons");
  char name[48];
  snprintf(name, sizeof(name), "stage-%s", song->stage);
  atlasLoad(&stageAtlas, DATA "/gfx", name);
  charLoad(&chars[0], song->player);
  charLoad(&chars[1], song->opponent);
  if (strcmp(song->gf, song->opponent) != 0) charLoad(&chars[2], song->gf);
  chars[0].sings = 0;
  chars[1].sings = 1;
  if (chars[2].abBody >= 0 || chars[1].abBody >= 0)
  {
    snprintf(path, sizeof(path), DATA "/songs/%s/viz.bin", song->id);
    FILE *vf = fopen(path, "rb");
    if (vf)
    {
      fseek(vf, 0, SEEK_END);
      long n = ftell(vf);
      fseek(vf, 0, SEEK_SET);
      vizTrack = malloc(n);
      vizTicks = vizTrack && fread(vizTrack, 1, n, vf) == (size_t)n ? n / 7 : 0;
      fclose(vf);
    }
  }

  carStage = strcmp(song->stage, "limoRide") == 0;
  if (carStage)
  {
    carSfx[0] = sfxLoad(DATA "/sfx/carPass0.pcm");
    carSfx[1] = sfxLoad(DATA "/sfx/carPass1.pcm");
  }
  trainStage = strcmp(song->stage, "phillyTrain") == 0;
  if (trainStage) trainSfx = sfxLoad(DATA "/sfx/train_passes.pcm");
  spooky = strncmp(song->stage, "spookyMansion", 13) == 0; // and spookyMansionErect
  if (spooky)
  {
    thunder[0] = sfxLoad(DATA "/sfx/thunder_1.pcm");
    thunder[1] = sfxLoad(DATA "/sfx/thunder_2.pcm");
  }
  sserafim = strcmp(song->stage, "sserafim") == 0;
  if (sserafim)
  {
    static const char *sfx[4] = {"doorKick1", "doorKick2", "sserafimEnd1", "sserafimEnd2"};
    for (int i = 0; i < 4; i++)
    {
      snprintf(path, sizeof(path), DATA "/sfx/%s.pcm", sfx[i]);
      sserafimSfx[i] = sfxLoad(path);
    }
  }
  blazinStage = strcmp(song->stage, "phillyBlazin") == 0;
  rainy = blazinStage || strncmp(song->stage, "phillyStreets", 13) == 0;
  memset(cans, 0, sizeof(cans));
  canDarkMs = -1;
  tankmenLoad();
  casingCount = 0;
  if (strcmp(song->id, "2hot") == 0)
  {
    static const char *gun[6] = {"Gun_Prep", "shot1", "shot2", "shot3", "shot4", "Pico_Bonk"};
    for (int i = 0; i < 6; i++)
    {
      snprintf(path, sizeof(path), DATA "/sfx/%s.pcm", gun[i]);
      gunSfx[i] = sfxLoad(path);
    }
    atlasLoad(&casingAtlas, DATA "/gfx", "casing");
  }
  if (strcmp(song->id, "2hot") == 0 && atlasLoad(&canAtlas, DATA "/gfx", "spraycan"))
  {
    static const char *names[5] = {"start", "hit", "shot", "boom", "boomEZ"};
    for (int i = 0; i < 5; i++)
      canAnim[i] = atlasFind(&canAtlas, names[i]);
  }
  for (int i = 0; blazinStage && i < 3; i++)
  {
    snprintf(path, sizeof(path), DATA "/sfx/Lightning%d.pcm", i + 1);
    lightningSfx[i] = sfxLoad(path);
  }
  lightningIn = 1000;
  int extras = 0;
  snprintf(path, sizeof(path), DATA "/gfx/stage-%s.txt", song->stage);
  stageZoom = 1.0f;
  FILE *f = fopen(path, "r");
  char line[128];
  while (f && fgets(line, sizeof(line), f))
  {
    char who[24];
    float a, b, c, e2;
    int z, fid, px, py;
    unsigned rgb;
    int rw, rh;
    char names[64];
    float dance;
    if (sscanf(line, "zoom|%f", &a) == 1) stageZoom = a;
    else if (sscanf(line, "aprop|%63[^|]|%d|%d|%f|%f|%d|%f|%f|%f", names, &px, &py, &c, &e2, &z, &a, &b, &dance) == 9 && propCount < MAX_PROPS)
    {
      Prop *p = &props[propCount++];
      memset(p, 0, sizeof(*p));
      char *second = strchr(names, ';');
      if (second) *second++ = 0;
      p->frame = -1;
      p->anim = atlasFind(&stageAtlas, names);
      p->animRight = second ? atlasFind(&stageAtlas, second) : -1;
      p->x = px;
      p->y = py;
      p->scrollX = c;
      p->scrollY = e2;
      p->z = z;
      p->scaleX = a;
      p->scaleY = b;
      p->danceEvery = dance;
      p->alpha = 1.0f;
      lineTail(line, 11, p->name, sizeof(p->name), &p->alpha);
      // phillyStreets.hxc: the traffic light turns green at the start, then changes every 8, 20, 30... beats.
      if (strcmp(p->name, "phillyTraffic") == 0)
      {
        p->holdLast = true;
        p->animMs = 1e9f;
        p->danceEvery = 0;
      }
    }
    else if (sscanf(line, "rect|%x|%d|%d|%d|%d|%f|%f|%d", &rgb, &px, &py, &rw, &rh, &c, &e2, &z) == 8 && propCount < MAX_PROPS)
    {
      Prop *p = &props[propCount++];
      memset(p, 0, sizeof(*p));
      p->frame = -1;
      p->anim = p->animRight = -1;
      p->color = C2D_Color32((rgb >> 16) & 0xFF, (rgb >> 8) & 0xFF, rgb & 0xFF, 0xFF);
      p->x = px;
      p->y = py;
      p->w = rw;
      p->h = rh;
      p->scrollX = c;
      p->scrollY = e2;
      p->z = z;
      p->alpha = 1.0f;
      lineTail(line, 10, p->name, sizeof(p->name), &p->alpha);
      p->unshaded = true;
    }
    else if (sscanf(line, "prop|%d|%d|%d|%f|%f|%d|%f|%f", &fid, &px, &py, &c, &e2, &z, &a, &b) >= 6 && propCount < MAX_PROPS)
    {
      Prop *p = &props[propCount++];
      memset(p, 0, sizeof(*p));
      p->anim = p->animRight = -1;
      p->alpha = 1.0f;
      char propName[40] = ""; // long enough for "phillyHighwayLights_lightmap"
      lineTail(line, 11, propName, sizeof(propName), &p->alpha);
      snprintf(p->name, sizeof(p->name), "%s", propName);
      // sserafim.hxc: the lights are added (blend 12) and, like the black cover, not darkened.
      size_t pn = strlen(propName);
      // sserafim.hxc's lights and any "*_lightmap" layer (phillyStreets.hxc) are added (blend ADD).
      p->additive = (sserafim && (strcmp(propName, "truckLight1") == 0 || strcmp(propName, "backLightColor") == 0)) ||
                    (pn > 9 && strcmp(propName + pn - 9, "_lightmap") == 0);
      p->unshaded = sserafim && (strncmp(propName, "truckLight", 10) == 0 || strncmp(propName, "backLight", 9) == 0);
      // phillyStreets.hxc's addProp: every "_lightmap" layer is added at 60 % (blend ADD, alpha 0.6).
      if (pn > 9 && strcmp(propName + pn - 9, "_lightmap") == 0) p->alpha *= 0.6f;
      int n = sscanf(line, "prop|%*d|%*d|%*d|%*f|%*f|%*d|%f|%f", &a, &b);
      p->scaleX = n >= 2 ? a : 1.0f;
      p->scaleY = n >= 2 ? b : 1.0f;
      p->phillyLights = strncmp(song->stage, "phillyTrain", 11) == 0 && strcmp(propName, "lights") == 0;
      p->train = strcmp(song->stage, "phillyTrain") == 0 && strcmp(propName, "train") == 0;
      p->fastCar = strcmp(song->stage, "limoRide") == 0 && strcmp(propName, "fastCar") == 0;
      p->frame = fid;
      p->x = px;
      p->y = py;
      p->scrollX = c;
      p->scrollY = e2;
      p->z = z;
    }
    else if (sscanf(line, "extra|%23[^|]|%d|%d|%f|%f|%d", who, &px, &py, &c, &e2, &z) == 6 && extras < NCHARS - 3)
    {
      // A character the stage's script adds (Spaghetti: Yunjin, Chaewon, Eunchae): feet at (px, py).
      Character *x = &chars[3 + extras++];
      if (!charLoad(x, who)) continue;
      x->x = px;
      x->y = py;
      x->scrollX = c;
      x->scrollY = e2;
      x->z = z;
      x->sings = 1;
    }
    else if (sscanf(line, "backdrop|%d|%d|%d|%f|%f|%f|%x|%f|%f|%d", &fid, &px, &py, &a, &b, &c, &rgb, &e2, &dance, &rw) == 10 &&
             backdropCount < 4)
    {
      Backdrop *d = &backdrops[backdropCount++];
      d->frame = fid;
      d->x = px;
      d->y = py;
      d->scroll = a;
      d->scale = b;
      d->vel = c;
      d->color = rgb;
      d->dy = e2;
      d->clearSecs = dance;
      d->width = rw;
    }
    else if (sscanf(line, "overlay|%d|%d|%d|%11[^|\n]", &fid, &px, &py, who) == 4 && overlayCount < 4)
    {
      Overlay *o = &overlays[overlayCount++];
      o->frame = fid;
      o->x = px;
      o->y = py;
      snprintf(o->name, sizeof(o->name), "%s", who);
      o->shown = false;
    }
    else if (sscanf(line, "char|%23[^|]|%f|%f|%f|%f|%d", who, &a, &b, &c, &e2, &z) == 6)
    {
      float sx = 1, sy = 1, csc = 1;
      sscanf(line, "char|%*[^|]|%*f|%*f|%*f|%*f|%*d|%f|%f|%f", &sx, &sy, &csc);
      int idx = strcmp(who, "bf") == 0 ? 0 : strcmp(who, "dad") == 0 ? 1 : 2;
      // Girlfriend as the opponent (Tutorial) stands where she always does.
      if (idx == 2 && !chars[2].loaded) idx = 1;
      else if (idx == 1 && !chars[2].loaded) continue;
      chars[idx].x = a;
      chars[idx].y = b;
      chars[idx].camOffX = c;
      chars[idx].camOffY = e2;
      chars[idx].z = z;
      chars[idx].scrollX = sx;
      chars[idx].scrollY = sy;
      chars[idx].stageScale = csc > 0 ? csc : 1.0f;
    }
  }
  if (f) fclose(f);
  qsort(props, propCount, sizeof(Prop), cmpProp);
  pileProp = -1;
  for (int i = 0; canAtlas.frameCount && i < propCount; i++)
    if (strcmp(props[i].name, "spraycanPile") == 0) pileProp = i;
  // The "-dark" characters' lit copies (char-<id>.twin, from their scripts): in the free slots, behind their owner.
  for (int i = 0; i < 3; i++)
  {
    const char *ids[3] = {song->player, song->opponent, song->gf};
    if (!chars[i].loaded || extras >= NCHARS - 3) continue;
    snprintf(path, sizeof(path), DATA "/gfx/char-%s.twin", ids[i == 1 && !chars[2].loaded ? 2 : i]);
    FILE *tf = fopen(path, "r");
    if (!tf) continue;
    char tid[32];
    float dx, dy;
    if (fgets(line, sizeof(line), tf) && sscanf(line, "twin|%31[^|]|%f|%f", tid, &dx, &dy) == 3)
    {
      Character *t = &chars[3 + extras];
      if (charLoad(t, tid))
      {
        extras++;
        t->isTwin = true;
        t->sings = -1;
        t->noDance = true;
        t->x = chars[i].x + dx * stageZoom;
        t->y = chars[i].y + dy * stageZoom;
        t->scrollX = chars[i].scrollX;
        t->scrollY = chars[i].scrollY;
        t->stageScale = chars[i].stageScale;
        t->z = chars[i].z;
        chars[i].twin = t;
        logLine("twin %s for char %d at (%.1f, %.1f)", tid, i, t->x, t->y);
      }
    }
    fclose(tf);
  }

  snprintf(path, sizeof(path), DATA "/songs/%s/music.ogg", song->id);
  if (!audioOpen(0, path) && audioReady()) return false;
  snprintf(path, sizeof(path), DATA "/songs/%s/voices.ogg", song->id);
  hasVoices = audioOpen(1, path);

  resetSong();
  cutMode = CUT_NONE;
  endCutsceneDone = false;
  if (startCutscene("start")) logLine("story cutscene before %s", song->id);
  else if (dopStart()) {}
  else if (storyWeek >= 0)
  {
    // Week 6: the conversation before the song (the songs' scripts call startConversation).
    audioClose(0);
    audioClose(1);
    if (dialogueStart(song->id)) cutMode = CUT_DIALOGUE;
    else openSongAudio();
  }
  st.loadMs = (svcGetSystemTick() - t0) / (float)CPU_TICKS_PER_MSEC;
  u32 tex = stageAtlas.textureBytes + hud.textureBytes + icons.textureBytes;
  for (int i = 0; i < NCHARS; i++)
    tex += chars[i].atlas.textureBytes;
  st.textureKB = tex / 1024;
  for (int i = 0; i < NCHARS; i++)
    if (chars[i].loaded)
      logLine("char %d x=%.1f y=%.1f scale=%.2f z=%d origin=(%d,%d) goff=(%d,%d) frameH=%d drawScale=%.3f", i, chars[i].x, chars[i].y,
              chars[i].stageScale, chars[i].z, chars[i].atlas.originX, chars[i].atlas.originY, chars[i].atlas.goffX, chars[i].atlas.goffY,
              chars[i].atlas.frameH, chars[i].atlas.drawScale);
  logLine("enter play song=%s diff=%s load=%.0fms textures=%luKB linearFree=%luKB", song->id, diff, st.loadMs,
          (unsigned long)st.textureKB, (unsigned long)linearFreeKB());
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

static void addHealth(float h)
{
  st.health += h;
  if (st.health > HEALTH_MAX) st.health = HEALTH_MAX;
  if (st.health <= 0)
  {
    st.health = 0;
    st.dead = true;
  }
}

// BaseCharacter.playComboAnimation / playComboDropAnimation: Girlfriend cheers at combo N when she has a
// "comboN" animation, and when a combo of at least N breaks she plays the highest "dropN" that fits.
static void gfComboReact(int combo, bool dropped)
{
  Character *c = &chars[2];
  if (!c->loaded) return;
  char name[24];
  if (!dropped)
  {
    snprintf(name, sizeof(name), "combo%d", combo);
    if (atlasFind(&c->atlas, name) >= 0) charPlayEvent(c, name);
    return;
  }
  int best = 0;
  for (int i = 0; i < c->atlas.animCount; i++)
  {
    int n;
    if (sscanf(c->atlas.anims[i].name, "drop%d", &n) == 1 && combo >= n && n > best) best = n;
  }
  if (best)
  {
    snprintf(name, sizeof(name), "drop%d", best);
    charPlayEvent(c, name);
  }
}

static void missNote(int dir, int kind)
{
  st.misses++;
  gfComboReact(st.combo, true);
  st.combo = 0;
  st.score -= 100;
  addHealth(HEALTH_MISS);
  if (hasVoices) audioSetVolume(1, 0.0f);
  sfxPlay(sfxMiss[rand() % 3], 0.5f);
  singAll(0, dir, true, kind);
}

static void pressLane(int lane)
{
  Note *best = NULL;
  for (u32 i = nextNote; i < chart.noteCount; i++)
  {
    Note *n = &chart.notes[i];
    if (n->time > st.songPos + HIT_WINDOW) break;
    if (n->lane != lane || n->hit || n->missed) continue;
    if (fabsf(n->time - st.songPos) <= HIT_WINDOW)
    {
      best = n;
      break;
    }
  }
  if (!best)
  {
    // Without ghost tapping, a press with no note is a miss (HEALTH_GHOST_MISS_PENALTY in the game).
    if (!settings.ghostTapping && !botplay)
    {
      addHealth(HEALTH_MISS);
      st.score -= 10;
      sfxPlay(sfxMiss[rand() % 3], 0.4f);
      singAll(0, lane, true, 0);
    }
    return;
  }
  float d = best->time - st.songPos;
  int j = judgeNote(d);
  best->hit = 1;
  st.score += scoreNote(d);
  st.counts[j]++;
  st.notesHit++;
  st.combo++;
  if (st.combo > st.maxCombo) st.maxCombo = st.combo;
  gfComboReact(st.combo, false);
  addHealth(HEALTH_BONUS[j]);
  if (j == 0) splashMs[lane] = 0; // note splash on a sick
  popup.rating = RATINGS[j];
  popup.combo = st.combo;
  popup.age = 0;
  strumConfirm[lane] = best->length > 0 ? best->length + 120 : 150;
  if (hasVoices) audioSetVolume(1, 1.0f);
  singAll(0, lane, false, best->kind);
}


// Story cutscenes listed by the converter (cutscenes.txt: song|video|start or end).
static bool cutsceneAlways; // the last cutscene found plays outside Story Mode too (a stage script's)

static bool findCutscene(const char *when, char *video, int size)
{
  FILE *f = fopen(DATA "/cutscenes.txt", "r");
  char line[128];
  bool found = false;
  while (!found && f && fgets(line, sizeof(line), f))
  {
    char s1[32], v[64], w[8], always[8] = "";
    if (sscanf(line, "%31[^|]|%63[^|]|%7[^|\n]|%7s", s1, v, w, always) >= 3 && strcmp(s1, song->id) == 0 && strcmp(w, when) == 0)
    {
      snprintf(video, size, "%s", v);
      cutsceneAlways = strcmp(always, "always") == 0;
      found = true;
    }
  }
  if (f) fclose(f);
  return found;
}

static void openSongAudio(void)
{
  char path[160];
  snprintf(path, sizeof(path), DATA "/songs/%s/music.ogg", song->id);
  audioOpen(0, path);
  snprintf(path, sizeof(path), DATA "/songs/%s/voices.ogg", song->id);
  hasVoices = audioOpen(1, path);
}

static bool startCutscene(const char *when)
{
  char video[64];
  if (!findCutscene(when, video, sizeof(video)) || (storyWeek < 0 && !cutsceneAlways)) return false;
  audioClose(0);
  audioClose(1);
  if (!cutsceneStart(video)) return false;
  cutMode = strcmp(when, "start") == 0 ? CUT_START : CUT_END;
  return true;
}

static const char *deathSuffix(void)
{
  bool pico = strncmp(song->player, "pico", 4) == 0;
  bool pixel = chars[0].atlas.pixel;
  return pixel ? (pico ? "-pixel-pico" : "-pixel") : (pico ? "-pico" : "");
}

static void deathPlay(const char *name)
{
  deathAnim = atlasFind(&deathAtlas, name);
  deathMs = 0;
}

static void enterDeath(void)
{
  char path[96], name[48];
  const char *suffix = deathSuffix();
  audioClose(0);
  audioClose(1);
  // Free everything the game over screen does not show, then load the death animations.
  atlasFree(&stageAtlas);
  for (int i = 1; i < NCHARS; i++)
    charFree(&chars[i]);
  propCount = 0;
  snprintf(name, sizeof(name), "death-%s", song->player);
  atlasLoad(&deathAtlas, DATA "/gfx", name);
  snprintf(path, sizeof(path), DATA "/sfx/loss%s.pcm", suffix);
  sfxFree(lossSfx);
  lossSfx = sfxLoad(path);
  sfxPlay(lossSfx, 0.8f);
  deathPlay("firstDeath");
  // GameOverSubState: the camera goes to the character's centre plus its death camera offsets (death-<id>'s camX / camY
  // hold them with the global offsets; the normal camera offsets, the character's and the stage's, do not count).
  {
    Character *c = &chars[0];
    const Atlas *m = deathAtlas.frameCount ? &deathAtlas : &c->atlas;
    float k = stageZoom * c->atlas.drawScale * c->stageScale, k0 = k / c->stageScale;
    camTargetX = c->x + m->camX * k0;
    camTargetY = c->y + m->camY * k0 - c->atlas.frameH * k / 2;
    camTweenLen = 0;
  }
  death = DEATH_FALL;
  logLine("game over: death atlas %luKB linearFree=%luKB", (unsigned long)(deathAtlas.textureBytes / 1024), (unsigned long)linearFreeKB());
}

static void deathMusic(const char *name, bool loop)
{
  char path[96];
  snprintf(path, sizeof(path), DATA "/music/%s%s.ogg", name, deathSuffix());
  audioClose(0);
  if (audioOpen(0, path))
  {
    audioSetLoop(0, loop);
    audioPlay();
  }
}

static void leaveDeath(void)
{
  audioClose(0);
  atlasFree(&deathAtlas);
  sfxFree(lossSfx);
  lossSfx = NULL;
  death = DEATH_NONE;
}

static Scene deathUpdate(float dt, u32 down)
{
  deathMs += dt;
  if (camTweenLen > 0)
  {
    float t = (st.songPos - camTweenStart) / camTweenLen;
    if (t >= 1) t = 1, camTweenLen = 0;
    float e = easeValue(camEase, t);
    camX = camFromX + (camTargetX - camFromX) * e;
    camY = camFromY + (camTargetY - camFromY) * e;
  }
  else
  {
    float k = camFollow(0.02f, dt); // GameOverSubState follows at half the rate
    camX += (camTargetX - camX) * k;
    camY += (camTargetY - camY) * k;
  }
  AtlasAnim *an = deathAnim >= 0 ? &deathAtlas.anims[deathAnim] : NULL;
  bool done = !an || deathMs * an->fps / 1000.0f >= an->count;
  if (death == DEATH_FALL && done)
  {
    deathPlay("deathLoop");
    deathMusic("gameOver", true);
    death = DEATH_LOOP;
  }
  if (death != DEATH_CONFIRM && (down & KEY_A))
  {
    deathPlay("deathConfirm");
    deathMusic("gameOverEnd", false);
    death = DEATH_CONFIRM;
  }
  if (death == DEATH_CONFIRM && deathMs > 2700)
  {
    int idx = songIndex;
    char d[16];
    snprintf(d, sizeof(d), "%s", diff);
    leaveDeath();
    if (playEnter(idx, d)) return SCENE_PLAY; // the song is loaded again, like the game's retry
    return storyWeek >= 0 ? SCENE_STORY : SCENE_FREEPLAY;
  }
  if (death != DEATH_CONFIRM && (down & KEY_B))
  {
    leaveDeath();
    return storyWeek >= 0 ? SCENE_STORY : SCENE_FREEPLAY;
  }
  return SCENE_PLAY;
}

// ------------------------------------------------------------------ update

static void fillResult(ResultData *r)
{
  memset(r, 0, sizeof(*r));
  r->score = st.score;
  r->misses = st.misses;
  r->sick = st.counts[0];
  r->good = st.counts[1];
  r->bad = st.counts[2];
  r->shit = st.counts[3];
  r->maxCombo = st.maxCombo;
  r->totalNotes = st.notesHit + st.misses;
  r->cleared = st.finished && !st.dead;
  r->pico = songIsPico(song);
  // PlayState's results title: "<song> by <artist>" (Story Mode: the week, below).
  if (song->artist[0]) snprintf(r->title, sizeof(r->title), "%s by %s", song->name, song->artist);
  else snprintf(r->title, sizeof(r->title), "%s", song->name);
  snprintf(r->diff, sizeof(r->diff), "%s", diff);
}

static void addResult(ResultData *total, const ResultData *r)
{
  total->score += r->score;
  total->misses += r->misses;
  total->sick += r->sick;
  total->good += r->good;
  total->bad += r->bad;
  total->shit += r->shit;
  total->totalNotes += r->totalNotes;
  if (r->maxCombo > total->maxCombo) total->maxCombo = r->maxCombo;
  total->cleared = r->cleared;
  total->pico = r->pico;
}

static Scene finishSong(void)
{
  if (!endCutsceneDone && !st.dead)
  {
    endCutsceneDone = true;
    if (startCutscene("end")) return SCENE_PLAY;
  }
  ResultData r;
  fillResult(&r);
  // ResultState's clear percentage: (sick + good) / total notes.
  int clear = r.totalNotes ? (int)(100.0f * (r.sick + r.good) / r.totalNotes + 0.5f) : 0;
  if (!botplay) scoreSubmit(song->id, diff, r.score, clear > 100 ? 100 : clear);
  if (storyWeek >= 0)
  {
    addResult(&storyTotal, &r);
    WeekInfo *w = &weeks[storyWeek];
    if (++storySong < w->songCount)
    {
      int next = findSong(w->songs[storySong]);
      if (next >= 0 && playEnter(next, diff)) return SCENE_PLAY;
    }
    char key[40];
    snprintf(key, sizeof(key), "week:%s", w->id);
    if (!botplay) scoreSubmit(key, diff, storyTotal.score, 0);
    snprintf(storyTotal.title, sizeof(storyTotal.title), "%s", w->name);
    snprintf(storyTotal.diff, sizeof(storyTotal.diff), "%s", diff);
    storyTotal.pico = songIsPico(song);
    lastResult = storyTotal;
  }
  else
    lastResult = r;
  return SCENE_RESULTS;
}

Scene playUpdate(float dt, u32 down, u32 held)
{
  if (cutMode == CUT_DIALOGUE)
  {
    for (int i = 0; i < NCHARS; i++)
      charUpdate(&chars[i], dt);
    if (dialogueUpdate(dt, down)) return SCENE_PLAY;
    cutMode = CUT_NONE;
    openSongAudio();
    resetSong(); // the countdown starts after the conversation
    return SCENE_PLAY;
  }
  if (cutMode == CUT_DOP)
  {
    dopMs += dt;
    for (int i = 0; i < NCHARS; i++)
      charUpdate(&chars[i], dt);
    int at = dopMs < 4000 ? 0 : dopMs < 6300 ? 1 : dopMs < 8750 ? 2 : 1;
    camTargetX = dopFocus[at][0];
    camTargetY = dopFocus[at][1];
    float k = camFollow(0.04f, dt);
    camX += (camTargetX - camX) * k;
    camY += (camTargetY - camY) * k;
    if (dopMs < 13000 && !(down & KEY_A)) return SCENE_PLAY;
    dopEnd();
    audioClose(0);
    cutMode = CUT_NONE;
    openSongAudio();
    resetSong(); // the countdown starts after the cutscene
    return SCENE_PLAY;
  }
  if (cutMode != CUT_NONE)
  {
    if (cutsceneUpdate(dt, down)) return SCENE_PLAY;
    bool wasStart = cutMode == CUT_START;
    cutMode = CUT_NONE;
    if (!wasStart) return finishSong();
    openSongAudio();
    resetSong(); // the countdown starts after the video
    return SCENE_PLAY;
  }
  if (st.dead)
  {
    if (death == DEATH_NONE) enterDeath();
    return deathUpdate(dt, down);
  }
  if (st.finished) return finishSong();
  if ((down & KEY_START) && !st.paused)
  {
    st.paused = true;
    pauseSel = 0;
    if (st.started) audioPause(true);
    return SCENE_PLAY;
  }
  if (st.paused)
  {
    // Pause menu: Resume, Restart Song, Exit to menu (B or START resume).
    if (down & (KEY_UP | KEY_DOWN))
    {
      pauseSel = (pauseSel + ((down & KEY_DOWN) ? 1 : 2)) % 3;
      sfxPlay(sfxScroll, 0.6f);
    }
    bool resume = (down & (KEY_B | KEY_START)) || ((down & KEY_A) && pauseSel == 0);
    if (resume)
    {
      st.paused = false;
      if (st.started) audioPause(false);
    }
    else if ((down & KEY_A) && pauseSel == 1)
    {
      audioClose(0);
      audioClose(1);
      openSongAudio();
      resetSong();
    }
    else if ((down & KEY_A) && pauseSel == 2)
      return storyWeek >= 0 ? SCENE_STORY : SCENE_FREEPLAY;
    return SCENE_PLAY;
  }

  // Song clock: system timer during the countdown, then the audio position (smoothed between NDSP updates).
  float crochet = 60000.0f / chartBpmAt(&chart, 0);
  if (!st.started)
  {
    st.songPos = -crochet * 5 + (svcGetSystemTick() - startTick) / (double)CPU_TICKS_PER_MSEC;
    int beatsLeft = (int)ceilf(-st.songPos / crochet);
    if (beatsLeft != lastCountdown && beatsLeft >= 1 && beatsLeft <= 4)
    {
      lastCountdown = beatsLeft;
      bool pixel = strcmp(song->noteStyle, "pixel") == 0;
      sfxPlay((pixel && sfxIntroPixel[4 - beatsLeft]) ? sfxIntroPixel[4 - beatsLeft] : sfxIntro[4 - beatsLeft], 0.6f);
    }
    if (st.songPos >= 0)
    {
      audioPlay();
      st.started = true;
      st.songPos = 0;
    }
  }
  else if (!audioReady())
  {
    // No DSP firmware: the song runs silent on the system timer so it can still be played.
    st.songPos = -crochet * 5 + (svcGetSystemTick() - startTick) / (double)CPU_TICKS_PER_MSEC - settings.noteOffset;
    if (chart.noteCount && st.songPos > chart.notes[chart.noteCount - 1].time + 3000) st.finished = true;
  }
  else
  {
    double ap = audioPositionMs();
    u64 now = svcGetSystemTick();
    if (ap != lastAudioPos)
    {
      lastAudioPos = ap;
      lastAudioTick = now;
      st.songPos = ap;
    }
    else
    {
      double extra = (now - lastAudioTick) / (double)CPU_TICKS_PER_MSEC;
      st.songPos = ap + (extra < 60 ? extra : 60);
    }
    st.songPos -= settings.noteOffset;
    if (audioFinished()) st.finished = true;
  }

  int beat = (int)floorf(chartBeatAt(&chart, (float)st.songPos));
  if (beat != lastBeat && st.songPos >= -crochet * 4)
  {
    lastBeat = beat;
    for (int i = 0; i < NCHARS; i++)
    {
      int every = chars[i].atlas.danceQuarterBeats / 4;
      if (every < 1) every = 1;
      if (beat % every == 0) charDance(&chars[i]);
    }
    if (sserafim) sserafimBeat(beat);
    if (beat == trafficLast + trafficEvery && st.songPos >= 0)
      for (int i = 0; i < propCount; i++)
        if (props[i].holdLast)
        {
          trafficLast = beat;
          props[i].right = !props[i].right; // animRight: "tored"
          props[i].animMs = 0;
          trafficEvery = props[i].right ? 20 : 30;
        }
    if (st.songPos >= 0) iconBopMs = 0;
    if (beat % 4 == 0)
    {
      phillyColor = PHILLY_COLORS[rand() % 5];
      phillyMs = 0;
    }
    if (carStage && carCanDrive && rand() % 10 == 0)
    {
      sfxPlay(carSfx[rand() % 2], 0.7f);
      carX = -12600;
      carY = 350 + rand() % 31;
      carSpeed = (170 + rand() % 51) * 3 * 60.0f; // px per second
      carDriving = true;
      carCanDrive = false;
      carMs = 0;
      logLine("fast car at %.0f ms", st.songPos);
    }
    if (trainStage && !trainMoving) trainCooldown++;
    if (trainStage && beat % 8 == 4 && rand() % 10 < 3 && !trainMoving && trainCooldown > 8)
    {
      trainCooldown = -(rand() % 5);
      trainMoving = true;
      trainMs = trainStepMs = 0;
      sfxPlay(trainSfx, 1.0f);
      logLine("train passes at %.0f ms", st.songPos);
    }
    if (spooky && st.songPos >= 0 && ((beat == 4 && strcmp(song->base, "spookeez") == 0) || (rand() % 10 == 0 && beat > lightningBeat + lightningOffset)))
    {
      sfxPlay(thunder[rand() % 2], 1.0f);
      lightningBeat = beat;
      // spookyMansionErect.hxc: the lit background and stairs show and fade over 1.5 s, the characters vanish and
      // come back the same way; the base stage flashes white instead.
      bool lit = false;
      for (int i = 0; i < propCount; i++)
        if (strcmp(props[i].name, "bgLight") == 0 || strcmp(props[i].name, "stairsLight") == 0) lit = true;
      if (lit)
      {
        flashProp("bgLight", 1.0f, 1.5f, 0);
        flashProp("stairsLight", 1.0f, 1.5f, 0);
        charFadeInAt = stageMs;
      }
      else
        flashMs = 0;
      lightningOffset = 8 + rand() % 17;
      charPlayEvent(&chars[0], "scared");
      charPlayEvent(&chars[2], "scared");
    }
    if (zoomRate > 0 && beat % zoomRate == 0 && hudZoom < 1.35f && st.songPos >= 0)
    {
      bopMul = bopIntensity;
      hudZoom += (bopIntensity - 1.0f) * 2.0f;
    }
    for (int i = 0; i < propCount; i++)
    {
      Prop *p = &props[i];
      int every = (int)p->danceEvery;
      if (p->anim < 0 || every < 1 || beat % every) continue;
      p->right = !p->right;
      p->animMs = 0;
    }
  }
  while (nextEvent < chart.eventCount && chart.events[nextEvent].time <= st.songPos)
  {
    CameraEvent *ev = &chart.events[nextEvent++];
    switch (ev->type)
    {
      case EV_FOCUS_CAMERA:
      {
        // nene.hxc: the A-Bot looks right at the player (frames 17-31), left at the opponent (0-16).
        for (int i = 0; i < NCHARS; i++)
          if ((chars[i].abPupil >= 0 || chars[i].abPupilL >= 0) && (ev->target == 0 || ev->target == 1))
          {
            // nene.hxc: from frame 0 it moves to the left until frame 17, from 17 to the right until 30.
            chars[i].abPupilFrom = ev->target == 0 ? 17 : 0;
            chars[i].abPupilTo = ev->target == 0 ? 30 : 17;
            chars[i].abPupilMs = 0;
          }
        float k = TOP_W / 1280.0f * stageZoom, tx = ev->a * k, ty = ev->b * k;
        if (ev->target != 255)
        {
          charFocus(ev->target <= 2 ? ev->target : 1);
          tx += camTargetX;
          ty += camTargetY;
        }
        camTargetX = tx;
        camTargetY = ty;
        camTweenLen = 0;
        if (strcmp(ev->name, "INSTANT") == 0)
        {
          camX = tx;
          camY = ty;
        }
        else if (ev->name[0] && strcmp(ev->name, "CLASSIC") != 0)
        {
          char *bar = strchr(ev->name, '|');
          float steps = bar ? (float)atof(bar + 1) : 4;
          int n = bar ? (int)(bar - ev->name) : (int)strlen(ev->name);
          snprintf(camEase, sizeof(camEase), "%.*s", n < 11 ? n : 11, ev->name);
          camFromX = camX;
          camFromY = camY;
          camTweenStart = st.songPos;
          camTweenLen = steps * stepMs();
        }
        break;
      }
      case EV_PLAY_ANIMATION: charPlayEvent(&chars[ev->target <= 2 ? ev->target : 0], ev->name); break;
      case EV_ZOOM_CAMERA:
      {
        float target = ev->target ? ev->a : ev->a / stageZoom; // relative to the stage zoom the art is baked at
        zoomFrom = camZoom;
        zoomTo = target;
        zoomStart = st.songPos;
        zoomLength = strcmp(ev->name, "INSTANT") == 0 ? 0 : ev->b * stepMs();
        if (zoomLength <= 0) camZoom = zoomTo;
        break;
      }
      case EV_CAMERA_BOP:
        bopIntensity = (1.015f - 1.0f) * ev->a + 1.0f;
        zoomRate = (int)ev->b;
        break;
      case EV_SET_ICON: snprintf(iconOverride[ev->target ? 1 : 0], sizeof(iconOverride[0]), "%s", ev->name); break;
      default:
        if (sserafim) sserafimEvent(ev);
        break;
    }
  }
  if (zoomLength > 0)
  {
    float t = (st.songPos - zoomStart) / zoomLength;
    if (t >= 1) t = 1, zoomLength = 0;
    float e = t < 0.5f ? 2 * t * t : 1 - powf(-2 * t + 2, 2) / 2; // quad in-out
    camZoom = zoomFrom + (zoomTo - zoomFrom) * e;
  }

  for (int l = 0; l < 4; l++)
  {
    strumPressed[l] = (held & LANE_KEYS[l]) != 0;
    if (down & LANE_KEYS[l]) pressLane(l);
  }

  // Notes: the opponent hits its own, the player's pass the window and miss, holds add score and health.
  for (u32 i = nextNote; i < chart.noteCount; i++)
  {
    Note *n = &chart.notes[i];
    if (n->time > st.songPos + 2000) break;
    int lane = n->lane & 3;
    if (n->lane >= 4)
    {
      if (!n->hit && n->time <= st.songPos)
      {
        n->hit = 1;
        strumConfirm[4 + lane] = n->length > 0 ? n->length + 120 : 150;
        singAll(1, lane, false, n->kind);
      }
      if (n->hit && n->length > 0 && st.songPos < n->time + n->length) holdAll(1);
    }
    else if (botplay && !n->hit && !n->missed && st.songPos >= n->time)
      pressLane(lane);
    else if (!n->hit && !n->missed && st.songPos > n->time + HIT_WINDOW)
    {
      n->missed = 1;
      missNote(lane, n->kind);
    }
    else if (n->hit && n->length > 0 && n->held >= 0)
    {
      float end = n->time + n->length;
      if (st.songPos < end)
      {
        if ((held & LANE_KEYS[lane]) || botplay)
        {
          float d = dt < end - st.songPos ? dt : end - st.songPos;
          n->held += d;
          st.score += (int)(SCORE_HOLD_PER_SEC * d / 1000.0f + 0.5f);
          addHealth(HEALTH_HOLD_PER_SEC * d / 1000.0f);
          holdAll(0);
          strumConfirm[lane] = end - st.songPos + 60;
        }
        else if (st.songPos > n->time + HIT_WINDOW)
          n->held = -1; // dropped
      }
    }
  }
  while (nextNote < chart.noteCount)
  {
    Note *n = &chart.notes[nextNote];
    // Missed notes keep scrolling until they are off screen, like the game's.
    if (!((n->hit || n->missed) && st.songPos > n->time + n->length + 1000)) break;
    nextNote++;
  }
  if (chart.noteCount && nextNote >= chart.noteCount && st.songPos > chart.notes[chart.noteCount - 1].time + 3000) st.finished = true;

  for (int i = 0; i < 8; i++)
    strumConfirm[i] = strumConfirm[i] > dt ? strumConfirm[i] - dt : 0;
  popup.age += dt;
  iconBopMs += dt;
  canUpdate(dt);
  tankmenUpdate();
  for (int i = 0; i < NCHARS; i++)
    charUpdate(&chars[i], dt);
  if (sserafim || blazinStage || spooky || rainy) sserafimUpdate(dt); // stage script clock and prop fades
  if (blazinStage && st.started && (lightningIn -= dt) <= 0)
  {
    lightningIn = 7000 + rand() % 8000;
    flashProp("skyAdditive", 0.7f, 1.5f, 0);
    flashProp("additionalLighten", 0.3f, 0.3f, 0);
    float k = TOP_W / 1280.0f * stageZoom;
    int bx = rand() % 100 < 65 ? -250 + rand() % 531 : 780 + rand() % 121;
    for (int i = 0; i < propCount; i++)
      if (strcmp(props[i].name, "lightning") == 0 && props[i].anim >= 0)
      {
        // the strike plays once; it fades over its own length
        const AtlasAnim *la = &stageAtlas.anims[props[i].anim];
        props[i].x = (int)(bx * k);
        props[i].animMs = 0;
        props[i].alpha = props[i].fadeFrom = 1.0f;
        props[i].fadeStart = stageMs;
        props[i].fadeLen = la->count * 1000.0f / (la->fps ? la->fps : 24);
      }
    sfxPlay(lightningSfx[rand() % 3], 1.0f);
  }
  for (int i = 0; i < propCount; i++)
    props[i].animMs += dt;
  phillyMs += dt;
  if (carDriving)
  {
    carX += carSpeed * dt / 1000.0f;
    carMs += dt;
    if (carMs > 2000)
    {
      carDriving = false;
      carCanDrive = true;
    }
  }
  if (trainMoving)
  {
    trainMs += dt;
    if (!trainStarted && trainMs >= 4700)
    {
      trainStarted = true;
      trainX = 1280 + 200; // FlxG.width + 200
      charPlayEvent(&chars[2], "hairBlow");
    }
    if (trainStarted) trainStepMs += dt; // steps only once it moves (else the wait would add up to 100 steps at once)
    for (; trainStarted && trainStepMs >= 1000.0f / 24; trainStepMs -= 1000.0f / 24)
    {
      // phillyTrain.hxc's updateTrainPos plays 'hairBlow' on every step (1/24 s), so her dance never gets a turn
      // and the animation starts over whenever it ends, until the train has passed.
      Character *g = &chars[2];
      int hb = g->loaded ? atlasFind(&g->atlas, "hairBlow") : -1;
      if (hb >= 0 && (g->anim != hb || !g->singing)) charPlayEvent(g, "hairBlow");
      trainX -= 400;
      if (trainX < -2000 && !trainFinishing)
      {
        trainX = -1150;
        if (--trainCars <= 0) trainFinishing = true;
      }
      if (trainX < -4000 && trainFinishing)
      {
        charPlayEvent(&chars[2], "hairFall");
        trainMoving = trainStarted = trainFinishing = false;
        trainCars = 8;
        trainX = 2000;
        break;
      }
    }
  }
  flashMs += dt;
  float decay = powf(0.95f, dt * 60.0f / 1000.0f);
  bopMul = 1.0f + (bopMul - 1.0f) * decay;
  hudZoom = 1.0f + (hudZoom - 1.0f) * decay;
  for (int i = 0; i < 4; i++)
    if (splashMs[i] >= 0 && (splashMs[i] += dt) > 300) splashMs[i] = -1;
  float k = camFollow(0.04f, dt);
  camX += (camTargetX - camX) * k;
  camY += (camTargetY - camY) * k;
  if (down & KEY_SELECT) st.finished = true; // skip to the results (testing)
  return SCENE_PLAY;
}

// ------------------------------------------------------------------ drawing

static int hudFrame(const char *name, int frameIdx)
{
  int a = atlasFind(&hud, name);
  if (a < 0) return -1;
  AtlasAnim *an = &hud.anims[a];
  return an->frames[frameIdx < an->count ? frameIdx : an->count - 1];
}

static float strumX(int lane8)
{
  // Opponent strumline at x 48, the player's at width / 2 + 48 (1280 px wide), lanes 112 px apart.
  float base = lane8 >= 4 ? 48.0f : 640.0f + 48.0f;
  if (blazinStage && lane8 < 4) base = 640.0f - 2 * 112.0f; // blazin.hxc: centerPlayerStrumline()
  return (base + (lane8 & 3) * 112.0f + 52.0f) * (TOP_W / 1280.0f);
}

static void drawStrums(void)
{
  for (int lane8 = 0; lane8 < 8; lane8++)
  {
    if (lane8 >= 4 && (sserafim || blazinStage)) break; // hideOpponentStrumline()
    int l = lane8 & 3;
    char name[16];
    int f;
    if (strumConfirm[lane8] > 0)
    {
      snprintf(name, sizeof(name), "confirm%s", DIR_NAMES[l]);
      f = hudFrame(name, (int)((150 - fminf(strumConfirm[lane8], 150)) / 40));
    }
    else
    {
      snprintf(name, sizeof(name), "%s%s", lane8 < 4 && strumPressed[l] ? "press" : "static", DIR_NAMES[l]);
      f = hudFrame(name, 0);
    }
    atlasDrawFrame(&hud, f, strumX(lane8), STRUM_Y, 0.5f, 1.0f);
  }
}

static void drawSplashes(void)
{
  for (int l = 0; l < 4; l++)
  {
    if (splashMs[l] < 0) continue;
    char name[16];
    snprintf(name, sizeof(name), "splash%s", DIR_NAMES[l]);
    int a = atlasFind(&hud, name);
    if (a < 0) continue;
    AtlasAnim *an = &hud.anims[a];
    int f = (int)(splashMs[l] * an->fps / 1000.0f);
    if (f >= an->count) continue;
    atlasDrawFrame(&hud, an->frames[f], strumX(l), STRUM_Y, 0.56f, 0.8f);
  }
}

static void drawNotes(void)
{
  float speed = chart.scrollSpeed * PIXELS_PER_MS;
  // Two passes like Strumline's groups: every hold trail first, then the notes over them.
  for (int pass = 0; pass < 2; pass++)
  for (u32 i = nextNote; i < chart.noteCount; i++)
  {
    Note *n = &chart.notes[i];
    float y = STRUM_Y + SCROLL_DIR * (n->time - st.songPos) * speed;
    if (y > TOP_H + 40 || y < -40 - (settings.downscroll ? 0 : 1e9f)) break;
    // hideOpponentStrumline() (Blazin, Spaghetti) hides the whole opponent strumline, its notes included.
    if (n->lane >= 4 && (sserafim || blazinStage)) continue;
    int l = n->lane & 3;
    float x = strumX(n->lane < 4 ? l : l + 4);
    // Strumline.hx: a missed note keeps scrolling as it is; its hold trail, or a dropped one, is hidden.
    if (pass == 0 && n->length > 0 && !n->missed && n->held >= 0)
    {
      // Hold trail from the strum (once hit) or the note down to its end, then the end cap.
      float trailAlpha = 0.6f;
      float startY = n->hit ? STRUM_Y : y;
      float endY = STRUM_Y + SCROLL_DIR * (n->time + n->length - st.songPos) * speed;
      float topY = settings.downscroll ? endY : startY;
      float bottomY = settings.downscroll ? startY : endY;
      char name[16];
      snprintf(name, sizeof(name), "end%s", DIR_NAMES[l]);
      int endF = hudFrame(name, 0);
      snprintf(name, sizeof(name), "hold%s", DIR_NAMES[l]);
      int holdF = hudFrame(name, 0);
      float endH = endF >= 0 ? hud.frames[endF].sub.height : 0;
      float w = holdF >= 0 ? hud.frames[holdF].sub.width : 0;
      if (!settings.downscroll)
      {
        float bodyEnd = bottomY - endH;
        if (bodyEnd > topY) atlasDrawStretched(&hud, holdF, x - w / 2, topY, w, bodyEnd - topY, 0.52f, trailAlpha);
        if (bottomY > topY) atlasDrawStretched(&hud, endF, x - w / 2, fmaxf(topY, bodyEnd), w, fminf(endH, bottomY - topY), 0.52f, trailAlpha);
      }
      else
      {
        // Upwards: the end cap is on top, drawn flipped.
        float bodyStart = topY + endH;
        if (bottomY > bodyStart) atlasDrawStretched(&hud, holdF, x - w / 2, bodyStart, w, bottomY - bodyStart, 0.52f, trailAlpha);
        if (bottomY > topY) atlasDrawStretched(&hud, endF, x - w / 2, fminf(bodyStart, bottomY), w, -fminf(endH, bottomY - topY), 0.52f, trailAlpha);
      }
    }
    if (pass == 0 || n->hit || y < -40 || y > TOP_H + 40) continue;
    char name[16];
    snprintf(name, sizeof(name), "note%s", DIR_NAMES[l]);
    atlasDrawFrame(&hud, hudFrame(name, 0), x, y, 0.55f, 1.0f);
  }
}

// The health icon of side 0 (player) or 1 (opponent): the character's, or the one a SetHealthIcon event chose.
static int iconAnim(int side)
{
  if (side == 1 && oppIconHidden && sserafim) return -1;
  char name[40];
  if (iconOverride[side][0]) snprintf(name, sizeof(name), "i:%s", iconOverride[side]);
  else snprintf(name, sizeof(name), "icon-%s", side ? song->opponent : song->player);
  return atlasFind(&icons, name);
}

static void drawHealth(void)
{
  float cx = TOP_W / 2.0f, cy = settings.downscroll ? 22.0f : 216.0f;
  int bar = hudFrame("healthBar", 0);
  atlasDrawFrame(&hud, bar, cx, cy, 0.46f, 1.0f);
  float w = bar >= 0 ? hud.frames[bar].sub.width - 4 : 196, h = bar >= 0 ? hud.frames[bar].sub.height - 3 : 4;
  float split = cx - w / 2 + w * (1.0f - st.health / HEALTH_MAX);
  C2D_DrawRectSolid(cx - w / 2, cy - h / 2, 0.465f, split - (cx - w / 2), h, C2D_Color32(0xFF, 0x00, 0x00, 0xFF));
  C2D_DrawRectSolid(split, cy - h / 2, 0.465f, cx + w / 2 - split, h, C2D_Color32(0x66, 0xFF, 0x33, 0xFF));
  bool losing = st.health < 0.4f, winning = st.health > 1.6f;
  int pa = iconAnim(0), oa = iconAnim(1);
  // The player's icon is drawn mirrored on the right, like the game's.
  float bopLen = fminf(stepMs() * 2, 175.0f);
  float bop = iconBopMs < bopLen ? 1.0f + 0.2f * (1.0f - iconBopMs / bopLen) : 1.0f;
  if (oa >= 0)
  {
    AtlasAnim *an = &icons.anims[oa];
    atlasDrawFrameScaled(&icons, an->frames[winning && an->count > 1 ? 1 : 0], split - 16, cy, 0.47f, 1.0f, bop);
  }
  if (pa >= 0)
  {
    // Mirrored: a negative scale draws the frame to the right of x, so x moves back by its width to stay centred.
    AtlasAnim *an = &icons.anims[pa];
    int f = an->frames[losing && an->count > 1 ? 1 : 0];
    atlasDrawFrameXY(&icons, f, split + 16 - icons.frames[f].sub.width * bop, cy, 0.47f, -bop, bop);
  }
  char line[64];
  snprintf(line, sizeof(line), "Score: %d", st.score);
  text(line, cx, cy + 10, 0.42f, C2D_Color32(255, 255, 255, 255), C2D_AlignCenter);
}

// PopUpStuff on the HUD camera: the rating centred on (1280 * 0.474, 720 * 0.45 - 60), the combo digits placed at
// (1280 * 0.507 - 36 * n - 65, 720 * 0.44) and scaled around their centre (no updateHitbox), so their centres sit at
// (631 - 36 * n, 376) for n = 1 (the ones) to 3: below and to the left of the rating. Both jump and fall (the rating at
// 550 px/s2 after -140..-175 px/s, the digits at 250..300 after -130..-150) and fade out. Blazin offsets them
// (phillyBlazin.hxc: [480, -50]); Spaghetti has none (sserafim.hxc removes them).
static void drawPopup(void)
{
  if (!popup.rating || popup.age > 700 || sserafim) return;
  const float k = TOP_W / 1280.0f;
  float t = popup.age / 1000.0f;
  float offX = blazinStage ? 480 : 0, offY = blazinStage ? -50 : 0;
  float alpha = popup.age < 500 ? 1.0f : 1.0f - (popup.age - 500) / 200.0f;
  int rf = hudFrame(popup.rating, 0);
  if (rf >= 0)
  {
    float y = 720 * 0.45f - 60 + (-157 * t + 0.5f * 550 * t * t);
    atlasDrawFrame(&hud, rf, (1280 * 0.474f + offX) * k, (y + offY) * k, 0.49f, alpha);
  }
  if (popup.combo >= 10)
  {
    char digits[12];
    int n = snprintf(digits, sizeof(digits), "%03d", popup.combo);
    float y = 720 * 0.44f + 119 / 2.0f + (-140 * t + 0.5f * 275 * t * t);
    for (int i = 0; i < n; i++)
    {
      char name[8] = "num0";
      name[3] = digits[i];
      int loop = n - i; // the ones digit is n = 1, the rightmost
      float x = 1280 * 0.507f - 36 * loop - 65 + 94 / 2.0f;
      atlasDrawFrame(&hud, hudFrame(name, 0), (x + offX) * k, (y + offY) * k, 0.49f, alpha);
    }
  }
}

bool playInCutscene(void)
{
  return cutMode == CUT_START || cutMode == CUT_END; // video cutscenes draw both screens
}

static void drawDeath(void)
{
  C2D_TargetClear(top, C2D_Color32(0, 0, 0, 255));
  C2D_SceneBegin(top);
  if (deathAnim >= 0)
  {
    AtlasAnim *an = &deathAtlas.anims[deathAnim];
    int f = (int)(deathMs * an->fps / 1000.0f);
    f = an->loop ? f % an->count : (f < an->count ? f : an->count - 1);
    Character *c = &chars[0];
    float k = stageZoom * deathAtlas.drawScale * c->stageScale; // the death animation keeps the stage's scale
    float k0 = k / c->stageScale;
    float x = c->x - camX + TOP_W / 2 - (deathAtlas.originX + an->offX) * k + deathAtlas.goffX * k0;
    float y = c->y - camY + TOP_H / 2 - (deathAtlas.originY + an->offY) * k + deathAtlas.goffY * k0;
    float alpha = death == DEATH_CONFIRM && deathMs > 1500 ? fmaxf(0, 1 - (deathMs - 1500) / 1100) : 1.0f;
    atlasDrawFrameScaled(&deathAtlas, an->frames[f], x, y, 0.5f, alpha, k);
  }
}

// RuntimeRainShader, cheaply: 64 thin streaks slanted a little, falling across the screen and wrapping around; their
// positions come from a fixed pseudo-random table, so nothing is stored or allocated.
static void drawRain(void)
{
  float t = stageMs > 0 ? stageMs : (float)st.songPos;
  for (int i = 0; i < 64; i++)
  {
    u32 h = (u32)i * 2654435761u;
    float speed = 380 + (h >> 24) % 220;              // px per second
    float x = (float)((h >> 8) % 460) - 30;
    float y = fmodf((float)((h >> 16) % 240) + t * speed / 1000.0f, 260.0f) - 20;
    float len = 8 + (h % 9);
    float sx = x - y * 0.18f;
    C2D_DrawLine(sx, y, C2D_Color32(210, 220, 235, 0), sx - len * 0.18f, y + len, C2D_Color32(210, 220, 235, 110), 1.0f, 0.44f);
  }
}

void playDraw(void)
{
  if (cutMode != CUT_NONE && cutMode != CUT_DIALOGUE && cutMode != CUT_DOP)
  {
    cutsceneDraw();
    return;
  }
  if (death != DEATH_NONE)
  {
    drawDeath();
    return;
  }
  C2D_TargetClear(top, C2D_Color32(0, 0, 0, 255));
  C2D_SceneBegin(top);
  int order[NCHARS] = {2, 1, 0, 3, 4, 5};
  for (int a = 0; a < NCHARS; a++)
    for (int b = a + 1; b < NCHARS; b++)
      if (chars[order[b]].z < chars[order[a]].z)
      {
        int t = order[a];
        order[a] = order[b];
        order[b] = t;
      }
  // Game camera: stage zoom events and the beat bop, around the screen centre.
  float z = camZoom * bopMul;
  C2D_ViewReset();
  C2D_ViewTranslate(TOP_W / 2, TOP_H / 2);
  C2D_ViewScale(z, z);
  C2D_ViewTranslate(-TOP_W / 2, -TOP_H / 2);
  float depth = 0.1f;
  int ci = 0;
  // The scene's darkness (sserafim.hxc's shaders) is a black layer over the stage and the characters, drawn before
  // the dust: colour tints (C2D_PlainImageTint with a blend) do not show in Azahar, only their transparency.
  float dark = sserafim ? sceneDarkness() : 0.0f;
  int firstCharZ = 1 << 30; // the lowest character drawn (unused slots have z 0)
  for (int i = 0; i < NCHARS; i++)
    if (chars[i].loaded && !chars[i].isTwin && chars[i].z < firstCharZ) firstCharZ = chars[i].z;
  bool canLayerDone = !canAtlas.frameCount, tankmenDone = !tmAtlas.frameCount;
  for (int p = 0; p <= propCount; p++)
  {
    int z = p < propCount ? props[p].z : 1 << 30;
    if (!tankmenDone && z > 30) // the tankmen group's zIndex
    {
      tankmenDone = true;
      tankmenDraw(depth);
      depth += 0.005f;
    }
    if (!canLayerDone && firstCharZ <= z)
    {
      canLayerDone = true;
      // 2hot: the stage behind the characters darkens when a can is shot; the cans are not darkened.
      if (canDarkMs >= 0)
      {
        float g = canDarkMs < 1000.0f / 24 ? 0x11 : 0x22 + (0xFF - 0x22) * fminf(1, (canDarkMs - 1000.0f / 24) / 1400);
        C2D_DrawRectSolid(-TOP_W, -TOP_H, depth, TOP_W * 3, TOP_H * 3, C2D_Color32(0, 0, 0, (u8)(255 - g)));
        depth += 0.005f;
      }
    }
    while (ci < NCHARS && chars[order[ci]].z <= z)
    {
      charDraw(&chars[order[ci++]], depth);
      depth += 0.005f;
    }
    if (p == propCount) break;
    if (p == pileProp)
    {
      canDraw(false, depth); // the cans: zIndex the pile's - 1 (in front of the characters)
      depth += 0.005f;
    }
    Prop *pr = &props[p];
    if (pr->alpha <= 0.004f) continue;
    atlasShade = 0.0f;
    // Flixel's parallax: the camera's scroll (its top-left corner) times the prop's scroll factor.
    float px = parallaxX(pr->x, pr->scrollX), py = parallaxY(pr->y, pr->scrollY);
    if (pr->fastCar)
    {
      if (!carDriving) continue;
      px += (carX + 12600) * TOP_W / 1280.0f * stageZoom;
      py += (carY - 160) * TOP_W / 1280.0f * stageZoom;
    }
    if (pr->train)
    {
      if (!trainStarted) continue; // parked off screen until it passes
      px += (trainX - 2000) * TOP_W / 1280.0f * stageZoom;
    }
    if (pr->anim >= 0)
    {
      AtlasAnim *an = &stageAtlas.anims[pr->right && pr->animRight >= 0 ? pr->animRight : pr->anim];
      int f = (int)(pr->animMs * an->fps / 1000.0f);
      f = ((an->loop || pr->danceEvery <= 0) && !pr->holdLast) ? f % an->count : (f < an->count ? f : an->count - 1);
      if (pr->additive)
      {
        C2D_Flush();
        C3D_AlphaBlend(GPU_BLEND_ADD, GPU_BLEND_ADD, GPU_SRC_ALPHA, GPU_ONE, GPU_SRC_ALPHA, GPU_ONE);
      }
      atlasDrawFrameXY(&stageAtlas, an->frames[f], px, py, depth, pr->scaleX, pr->scaleY);
      if (pr->additive)
      {
        C2D_Flush();
        C3D_AlphaBlend(GPU_BLEND_ADD, GPU_BLEND_ADD, GPU_SRC_ALPHA, GPU_ONE_MINUS_SRC_ALPHA, GPU_SRC_ALPHA, GPU_ONE_MINUS_SRC_ALPHA);
      }
    }
    else if (pr->frame < 0)
    {
      u32 c = pr->color;
      float k2 = 1.0f - atlasShade;
      C2D_DrawRectSolid(px, py, depth, pr->w, pr->h,
                        C2D_Color32((u8)((c & 0xFF) * k2), (u8)(((c >> 8) & 0xFF) * k2), (u8)(((c >> 16) & 0xFF) * k2), (u8)(255 * pr->alpha)));
    }
    else if (pr->alpha < 1.0f || pr->tint || pr->additive)
    {
      // Faded, tinted or added lights (sserafim.hxc).
      const AtlasFrame *fr = &stageAtlas.frames[pr->frame];
      u32 t = pr->tint ? pr->tint : 0xFFFFFF;
      C2D_ImageTint tint;
      C2D_PlainImageTint(&tint, C2D_Color32((t >> 16) & 0xFF, (t >> 8) & 0xFF, t & 0xFF, (u8)(255 * pr->alpha)), pr->tint ? 1.0f : 0.0f);
      if (pr->additive)
      {
        C2D_Flush();
        C3D_AlphaBlend(GPU_BLEND_ADD, GPU_BLEND_ADD, GPU_SRC_ALPHA, GPU_ONE, GPU_SRC_ALPHA, GPU_ONE);
      }
      C2D_DrawImageAt(fr->image, px + fr->left * pr->scaleX, py + fr->top * pr->scaleY, depth, &tint, pr->scaleX, pr->scaleY);
      if (pr->additive)
      {
        C2D_Flush();
        C3D_AlphaBlend(GPU_BLEND_ADD, GPU_BLEND_ADD, GPU_SRC_ALPHA, GPU_ONE_MINUS_SRC_ALPHA, GPU_SRC_ALPHA, GPU_ONE_MINUS_SRC_ALPHA);
      }
    }
    else if (pr->phillyLights)
    {
      // The window lights take the current colour and fade over 4 beats (the game's lightShader).
      float fade = 1.0f - phillyMs / (4 * 60000.0f / chartBpmAt(&chart, st.songPos));
      if (fade < 0) fade = 0;
      const AtlasFrame *fr = &stageAtlas.frames[pr->frame];
      C2D_ImageTint tint;
      C2D_PlainImageTint(&tint, C2D_Color32((phillyColor >> 16) & 0xFF, (phillyColor >> 8) & 0xFF, phillyColor & 0xFF, (u8)(255 * fade)), 0.6f);
      C2D_DrawImageAt(fr->image, px + fr->left * pr->scaleX, py + fr->top * pr->scaleY, depth, &tint, pr->scaleX, pr->scaleY);
    }
    else
      atlasDrawFrameXY(&stageAtlas, pr->frame, px, py, depth, pr->scaleX, pr->scaleY);
    depth += 0.005f;
  }
  if (dark > 0.004f)
    C2D_DrawRectSolid(-TOP_W, -TOP_H, depth, TOP_W * 3, TOP_H * 3, C2D_Color32(0, 0, 0, (u8)(255 * dark)));
  depth += 0.005f;
  canDraw(true, depth); // the explosions, over the stage
  depth += 0.005f;
  casingDraw(depth); // zIndex 1000: over the characters
  depth += 0.005f;
  for (int i = 0; i < backdropCount; i++)
  {
    Backdrop *d = &backdrops[i];
    float k = clearProgress(d->clearSecs);
    float alpha = 1 - k;
    if (alpha <= 0.004f) continue;
    // Velocity tweened to 0 with the same sineOut: the distance moved is its integral (approximated by the mean).
    float secs = stageMs / 1000.0f;
    float moved = d->vel * secs;
    if (clearAt >= 0)
    {
      float before = clearAt / 1000.0f, during = secs - before;
      if (during > d->clearSecs) during = d->clearSecs;
      moved = d->vel * before + d->vel * during * (1 - k / 2);
    }
    float w = d->width * d->scale;
    float px = parallaxX(d->x + moved, d->scroll);
    float py = parallaxY(d->y + d->dy * k, d->scroll);
    px = fmodf(px, w);
    if (px > 0) px -= w;
    const AtlasFrame *fr = &stageAtlas.frames[d->frame];
    C2D_ImageTint tint;
    C2D_AlphaImageTint(&tint, alpha); // the colour is baked into the frame
    for (float tx = px - w; tx < TOP_W * 2; tx += w)
      C2D_DrawImageAt(fr->image, tx + fr->left * d->scale, py + fr->top * d->scale, depth, &tint, d->scale, d->scale);
    depth += 0.005f;
  }
  atlasShade = 0.0f;
  if (rainy) drawRain(); // phillyStreets / phillyBlazin's rain shader, as falling streaks
  if (whiteMs >= 0 && whiteLen > 0) // camGame.flash: white, fading over its duration
    C2D_DrawRectSolid(-TOP_W, -TOP_H, 0.45f, TOP_W * 3, TOP_H * 3, C2D_Color32(255, 255, 255, (u8)(255 * (1 - whiteMs / whiteLen))));
  if (flashMs < 400)
    C2D_DrawRectSolid(-TOP_W, -TOP_H, 0.45f, TOP_W * 3, TOP_H * 3, C2D_Color32(255, 255, 255, (u8)(160 * (1 - flashMs / 400))));
  // HUD camera: its own bop.
  C2D_ViewReset();
  C2D_ViewTranslate(TOP_W / 2, TOP_H / 2);
  C2D_ViewScale(hudZoom, hudZoom);
  C2D_ViewTranslate(-TOP_W / 2, -TOP_H / 2);
  if (!hudHidden)
  {
    // PlayState's zIndex order: health bar (800), popups (900), strumlines (1001: strums, holds, notes, splashes).
    drawHealth();
    drawPopup(); // on the HUD camera, like the game's comboPopUps
    drawStrums();
    drawNotes();
    drawSplashes();
  }
  C2D_ViewReset();
  for (int i = 0; i < overlayCount; i++)
    if (overlays[i].shown) atlasDrawFrame(&stageAtlas, overlays[i].frame, overlays[i].x, overlays[i].y, 0.9f, 1.0f);
  if (cutMode == CUT_DIALOGUE) dialogueDraw();
  u32 white = C2D_Color32(255, 255, 255, 255);
  if (!st.started && !st.dead && cutMode != CUT_DOP)
  {
    // Countdown images: ready, set, go on the last three beats, fading like the game's.
    float crochet = 60000.0f / chartBpmAt(&chart, 0);
    int beatsLeft = (int)ceilf(-st.songPos / crochet);
    static const char *img[3] = {"go", "set", "ready"};
    if (beatsLeft >= 1 && beatsLeft <= 3)
    {
      float into = fmodf((float)st.songPos + crochet * 10, crochet) / crochet;
      atlasDrawFrame(&hud, hudFrame(img[beatsLeft - 1], 0), 200, 110, 0.8f, 1.0f - into);
    }
  }
  if (st.paused)
  {
    C2D_DrawRectSolid(0, 0, 0.85f, TOP_W, TOP_H, C2D_Color32(0, 0, 0, 160));
    static const char *items[3] = {"Resume", "Restart Song", "Exit to menu"};
    for (int i = 0; i < 3; i++)
      text(items[i], 40 + (i == pauseSel ? 12 : 0), 70 + i * 34, i == pauseSel ? 1.0f : 0.8f, i == pauseSel ? white : C2D_Color32(170, 170, 170, 255), 0);
    char info[80];
    snprintf(info, sizeof(info), "%s - %s", song->name, diff);
    text(info, TOP_W - 10, 8, 0.5f, white, C2D_AlignRight);
  }

}

bool playInDeath(void)
{
  return death != DEATH_NONE;
}

float playFirstPlayerNote(void)
{
  for (u32 i = 0; i < chart.noteCount; i++)
    if (chart.notes[i].lane < 4) return chart.notes[i].time;
  return 0;
}

// The doppelganger cutscene's clock (ms), or -1 when it is not playing (autotest screenshots).
float playDopMs(void)
{
  return cutMode == CUT_DOP ? dopMs : -1;
}

bool playInDialogue(void)
{
  return cutMode == CUT_DIALOGUE;
}

// Bottom screen player view: the opponent's and the player's icons (the player's mirrored, losing/winning frames).
void drawPlayIcons(float ox, float oy, float px, float py)
{
  bool losing = st.health < 0.4f, winning = st.health > 1.6f;
  int pa = iconAnim(0), oa = iconAnim(1);
  if (oa >= 0)
  {
    AtlasAnim *an = &icons.anims[oa];
    atlasDrawFrameScaled(&icons, an->frames[winning && an->count > 1 ? 1 : 0], ox, oy, 0.5f, 1.0f, 1.4f);
  }
  if (pa >= 0)
  {
    // Mirrored: a negative scale draws the frame to the right of x, so x is moved back to keep it centred on px.
    AtlasAnim *an = &icons.anims[pa];
    int f = an->frames[losing && an->count > 1 ? 1 : 0];
    float w = icons.frames[f].sub.width;
    atlasDrawFrameXY(&icons, f, px - w * 1.4f, py, 0.5f, -1.4f, 1.4f);
  }
}

bool playTrainPassing(void)
{
  return trainStarted && trainX < 900 && trainX > -1000; // on screen (autotest screenshot)
}
