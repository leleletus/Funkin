#pragma once
#include <3ds.h>

// A chart written by tools/convert_assets.py from the game's <song>-chart.json (one difficulty).

typedef struct
{
  float time, length; // ms
  u8 lane;            // 0-3 player (left, down, up, right), 4-7 opponent
  u8 kind;
  // runtime state
  u8 hit, missed;
  float held; // ms of the hold already played
} Note;

enum
{
  EV_FOCUS_CAMERA,   // target: 0 player, 1 opponent, 2 girlfriend
  EV_PLAY_ANIMATION, // target character plays `name`
  EV_ZOOM_CAMERA,    // a: zoom, b: duration in steps, target 1: relative to the stage zoom, name "INSTANT" or "tween"
  EV_CAMERA_BOP,     // a: intensity, b: rate in beats
  EV_SET_ICON,       // target 0 player, 1 opponent; name: health icon id
  // sserafim.hxc (Spaghetti)
  EV_SSERAFIM_SHOW,  // target: bits of who is shown (Yunjin, Kazuha, Chaewon, Eunchae, Sakura, GF; 0x80: GF unchanged)
  EV_SSERAFIM_SING,  // target: bits of who sings on the player's notes (the others on the opponent's)
  EV_SSERAFIM_DARK,  // a: darkness, b: seconds
  EV_SSERAFIM_LIGHTS, // truck lights: a: amount, b: seconds to fade
  EV_SSERAFIM_COVER, // target: black cover shown
  EV_SSERAFIM_FLASH, // a: seconds
  EV_SSERAFIM_PULSE, // target: colour count (0: off); a: seconds; name: colours (RGB, intensity in the top byte)
  EV_SSERAFIM_KICK,  // target: the final kick
  EV_SSERAFIM_END,
  EV_SSERAFIM_BEAUTIFUL, // target: on
};

// Note kinds (Note.kind): 0 none, 1 another kind, 2-4 Spaghetti's sakura-joint, sakura-bf1, sakura-bf2.

typedef struct
{
  float time;
  u8 type, target;
  float a, b;
  char name[16];
} CameraEvent;

typedef struct
{
  float scrollSpeed;
  u16 tempoCount;
  float (*tempo)[2]; // time ms, bpm
  u32 noteCount, eventCount;
  Note *notes;
  CameraEvent *events;
} Chart;

bool chartLoad(Chart *c, const char *path);
void chartFree(Chart *c);
float chartBpmAt(const Chart *c, float ms);
float chartBeatAt(const Chart *c, float ms); // beats since the start, across tempo changes
