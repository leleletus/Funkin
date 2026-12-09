#include "chart.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

bool chartLoad(Chart *c, const char *path)
{
  memset(c, 0, sizeof(*c));
  FILE *f = fopen(path, "rb");
  if (!f) return false;
  char magic[4];
  struct __attribute__((packed))
  {
    float speed;
    u16 tempo;
    u32 notes, events;
  } h;
  bool ok = fread(magic, 1, 4, f) == 4 && memcmp(magic, "FCH2", 4) == 0 && fread(&h, sizeof(h), 1, f) == 1;
  if (ok)
  {
    c->scrollSpeed = h.speed;
    c->tempoCount = h.tempo;
    c->noteCount = h.notes;
    c->eventCount = h.events;
    c->tempo = malloc(sizeof(float[2]) * (h.tempo ? h.tempo : 1));
    c->notes = calloc(h.notes ? h.notes : 1, sizeof(Note));
    c->events = calloc(h.events ? h.events : 1, sizeof(CameraEvent));
    ok = fread(c->tempo, sizeof(float[2]), h.tempo, f) == h.tempo;
    for (u32 i = 0; ok && i < h.notes; i++)
    {
      struct __attribute__((packed))
      {
        float t, l;
        u8 d, k, pad[2];
      } n;
      ok = fread(&n, sizeof(n), 1, f) == 1;
      c->notes[i].time = n.t;
      c->notes[i].length = n.l;
      c->notes[i].lane = n.d;
      c->notes[i].kind = n.k;
    }
    for (u32 i = 0; ok && i < h.events; i++)
    {
      struct __attribute__((packed))
      {
        float t;
        u8 type, target, pad[2];
        float a, b;
        char name[16];
      } e;
      ok = fread(&e, sizeof(e), 1, f) == 1;
      CameraEvent *ev = &c->events[i];
      ev->time = e.t;
      ev->type = e.type;
      ev->target = e.target;
      ev->a = e.a;
      ev->b = e.b;
      memcpy(ev->name, e.name, 16);
      if (ev->type != EV_SSERAFIM_PULSE) ev->name[15] = 0; // the pulse's name holds 4 colours, not text
    }
  }
  fclose(f);
  if (!ok) chartFree(c);
  if (ok && c->tempoCount == 0)
  {
    c->tempo[0][0] = 0;
    c->tempo[0][1] = 100;
    c->tempoCount = 1;
  }
  return ok;
}

void chartFree(Chart *c)
{
  free(c->tempo);
  free(c->notes);
  free(c->events);
  memset(c, 0, sizeof(*c));
}

float chartBpmAt(const Chart *c, float ms)
{
  float bpm = c->tempo[0][1];
  for (int i = 1; i < c->tempoCount && c->tempo[i][0] <= ms; i++)
    bpm = c->tempo[i][1];
  return bpm;
}

float chartBeatAt(const Chart *c, float ms)
{
  float beats = 0, t = c->tempo[0][0], bpm = c->tempo[0][1];
  for (int i = 1; i < c->tempoCount && c->tempo[i][0] <= ms; i++)
  {
    beats += (c->tempo[i][0] - t) * bpm / 60000.0f;
    t = c->tempo[i][0];
    bpm = c->tempo[i][1];
  }
  return beats + (ms - t) * bpm / 60000.0f;
}
