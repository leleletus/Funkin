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
};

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
