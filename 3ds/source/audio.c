#include "audio.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <tremor/ivorbisfile.h>

#define SLOTS 2
#define BUFS 4
#define BUF_SAMPLES 4096

typedef struct
{
  bool open, eof, started, loop;
  OggVorbis_File vf;
  FILE *file;
  int channels, rate;
  s16 *data[BUFS];
  ndspWaveBuf wb[BUFS];
  u64 start[BUFS]; // sample index of the first sample in each buffer
  u64 queued;      // samples handed to NDSP so far
} Stream;

static Stream streams[SLOTS];
static Thread decoder;
static volatile bool running;
static LightLock lock;
static LightEvent wake;
static volatile bool paused;
static bool ready; // NDSP started (needs sdmc:/3ds/dspfirm.cdc on a real console)
static u64 decodeTicks, decodedSamples;
static volatile u32 decoderLoops;

static void onNdspFrame(void *unused)
{
  (void)unused;
  LightEvent_Signal(&wake);
}

// Decodes into one buffer; returns false at the end of the file.
static bool fill(Stream *s, int b)
{
  int want = BUF_SAMPLES * s->channels * 2, got = 0;
  u64 t0 = svcGetSystemTick();
  while (got < want)
  {
    int section;
    long n = ov_read(&s->vf, (char *)s->data[b] + got, want - got, &section);
    if (n == 0 && s->loop && ov_raw_seek(&s->vf, 0) == 0) continue;
    if (n <= 0) break;
    got += n;
  }
  decodeTicks += svcGetSystemTick() - t0;
  if (got == 0) return false;
  int samples = got / (s->channels * 2);
  decodedSamples += samples;
  ndspWaveBuf *wb = &s->wb[b];
  memset(wb, 0, sizeof(*wb));
  wb->data_vaddr = s->data[b];
  wb->nsamples = samples;
  DSP_FlushDataCache(s->data[b], got);
  s->start[b] = s->queued;
  s->queued += samples;
  ndspChnWaveBufAdd(s - streams, wb);
  return got == want;
}

static void decoderMain(void *arg)
{
  (void)arg;
  while (running)
  {
    decoderLoops++;
    LightLock_Lock(&lock);
    for (int i = 0; i < SLOTS; i++)
    {
      Stream *s = &streams[i];
      if (!s->open || s->eof || !s->started) continue;
      for (int b = 0; b < BUFS && !s->eof; b++)
        if (s->wb[b].status == NDSP_WBUF_DONE || s->wb[b].status == NDSP_WBUF_FREE)
          s->eof = !fill(s, b);
    }
    LightLock_Unlock(&lock);
    LightEvent_WaitTimeout(&wake, 4000000LL); // also wakes on its own, in case an NDSP frame signal is missed
  }
}

bool audioReady(void)
{
  return ready;
}

bool audioInit(void)
{
  if (R_FAILED(ndspInit())) return false;
  ready = true;
  ndspSetOutputMode(NDSP_OUTPUT_STEREO);
  LightLock_Init(&lock);
  LightEvent_Init(&wake, RESET_ONESHOT);
  ndspSetCallback(onNdspFrame, NULL);
  running = true;
  s32 prio = 0x30;
  svcGetThreadPriority(&prio, CUR_THREAD_HANDLE);
  // Core 1 on an Old 3DS (with the system's CPU-time limit), any free core on a New 3DS.
  decoder = threadCreate(decoderMain, NULL, 32 * 1024, prio - 1, -2, false);
  return decoder != NULL;
}

void audioExit(void)
{
  running = false;
  LightEvent_Signal(&wake);
  if (decoder)
  {
    threadJoin(decoder, U64_MAX);
    threadFree(decoder);
  }
  for (int i = 0; i < SLOTS; i++)
    audioClose(i);
  if (ready) ndspExit();
  ready = false;
}

bool audioOpen(int slot, const char *path)
{
  if (!ready) return false;
  audioClose(slot);
  Stream *s = &streams[slot];
  s->file = fopen(path, "rb");
  if (!s->file) return false;
  if (ov_open(s->file, &s->vf, NULL, 0) < 0)
  {
    fclose(s->file);
    s->file = NULL;
    return false;
  }
  vorbis_info *vi = ov_info(&s->vf, -1);
  s->channels = vi->channels;
  s->rate = vi->rate;
  for (int b = 0; b < BUFS; b++)
  {
    s->data[b] = linearAlloc(BUF_SAMPLES * s->channels * 2);
    s->wb[b].status = NDSP_WBUF_FREE;
  }
  ndspChnReset(slot);
  ndspChnSetInterp(slot, NDSP_INTERP_LINEAR);
  ndspChnSetRate(slot, s->rate);
  ndspChnSetFormat(slot, s->channels == 2 ? NDSP_FORMAT_STEREO_PCM16 : NDSP_FORMAT_MONO_PCM16);
  float mix[12] = {1.0f, 1.0f};
  ndspChnSetMix(slot, mix);
  ndspChnSetPaused(slot, true);
  s->queued = 0;
  s->eof = s->started = false;
  s->open = true;
  return true;
}

void audioClose(int slot)
{
  Stream *s = &streams[slot];
  if (!s->open) return;
  LightLock_Lock(&lock);
  ndspChnReset(slot);
  ov_clear(&s->vf); // also closes the FILE
  for (int b = 0; b < BUFS; b++)
    linearFree(s->data[b]);
  memset(s, 0, sizeof(*s));
  LightLock_Unlock(&lock);
}

void audioPlay(void)
{
  if (!ready) return;
  LightLock_Lock(&lock);
  for (int i = 0; i < SLOTS; i++)
  {
    Stream *s = &streams[i];
    if (!s->open) continue;
    for (int b = 0; b < BUFS && !s->eof; b++)
      s->eof = !fill(s, b);
    s->started = true;
  }
  for (int i = 0; i < SLOTS; i++)
    if (streams[i].open) ndspChnSetPaused(i, false);
  LightLock_Unlock(&lock);
  paused = false;
}

void audioPause(bool p)
{
  if (!ready) return;
  paused = p;
  for (int i = 0; i < SLOTS; i++)
    if (streams[i].open) ndspChnSetPaused(i, p);
}

void audioSetVolume(int slot, float volume)
{
  float mix[12] = {volume, volume};
  if (streams[slot].open) ndspChnSetMix(slot, mix);
}

double audioPositionMs(void)
{
  Stream *s = &streams[0];
  if (!s->open || !s->started) return 0.0;
  u16 seq = ndspChnGetWaveBufSeq(0);
  u32 pos = ndspChnGetSamplePos(0);
  u64 base = s->queued;
  for (int b = 0; b < BUFS; b++)
    if (s->wb[b].sequence_id == seq && s->wb[b].status == NDSP_WBUF_PLAYING) base = s->start[b];
  if (base == s->queued) pos = 0; // between buffers or finished
  return (double)(base + pos) * 1000.0 / s->rate;
}

bool audioFinished(void)
{
  Stream *s = &streams[0];
  if (!s->open || !s->eof) return false;
  for (int b = 0; b < BUFS; b++)
    if (s->wb[b].status == NDSP_WBUF_QUEUED || s->wb[b].status == NDSP_WBUF_PLAYING) return false;
  return true;
}

u32 audioDecodeUsecPerSec(void)
{
  Stream *s = &streams[0];
  if (!decodedSamples || !s->rate) return 0;
  double decodeUs = (double)decodeTicks * 1000000.0 / SYSCLOCK_ARM11;
  double audioSec = (double)decodedSamples / s->rate;
  return (u32)(decodeUs / audioSec);
}

void audioDebug(char *out, int size)
{
  Stream *s = &streams[0];
  snprintf(out, size, "thread=%d loops=%lu st=%d%d%d%d eof=%d started=%d queued=%llu", decoder != NULL, (unsigned long)decoderLoops,
           s->wb[0].status, s->wb[1].status, s->wb[2].status, s->wb[3].status, s->eof, s->started, (unsigned long long)s->queued);
}

// ------------------------------------------------------------------ sound effects
// Short sounds stay decoded in linear memory (raw PCM written by the converter) and play on channels 8-11.

#define SFX_FIRST_CHANNEL 8
#define SFX_CHANNELS 4

struct Sfx
{
  s16 *pcm;
  u32 samples, rate;
};

static ndspWaveBuf sfxBufs[SFX_CHANNELS];
static int sfxNext;

Sfx *sfxLoad(const char *path)
{
  if (!ready) return NULL;
  FILE *f = fopen(path, "rb");
  if (!f) return NULL;
  char magic[4];
  u32 hdr[2];
  Sfx *s = NULL;
  if (fread(magic, 1, 4, f) == 4 && memcmp(magic, "SFX1", 4) == 0 && fread(hdr, 4, 2, f) == 2)
  {
    s = calloc(1, sizeof(Sfx));
    s->rate = hdr[0];
    s->samples = hdr[1];
    s->pcm = linearAlloc(s->samples * 2);
    if (!s->pcm || fread(s->pcm, 2, s->samples, f) != s->samples)
    {
      sfxFree(s);
      s = NULL;
    }
    else
      DSP_FlushDataCache(s->pcm, s->samples * 2);
  }
  fclose(f);
  return s;
}

void sfxFree(Sfx *s)
{
  if (!s) return;
  for (int i = 0; i < SFX_CHANNELS; i++)
    if (sfxBufs[i].data_vaddr == s->pcm) ndspChnWaveBufClear(SFX_FIRST_CHANNEL + i);
  if (s->pcm) linearFree(s->pcm);
  free(s);
}

void sfxPlay(Sfx *s, float volume)
{
  if (!s || !ready) return;
  int ch = SFX_FIRST_CHANNEL + sfxNext;
  ndspWaveBuf *wb = &sfxBufs[sfxNext];
  sfxNext = (sfxNext + 1) % SFX_CHANNELS;
  ndspChnWaveBufClear(ch);
  ndspChnReset(ch);
  ndspChnSetInterp(ch, NDSP_INTERP_LINEAR);
  ndspChnSetRate(ch, s->rate);
  ndspChnSetFormat(ch, NDSP_FORMAT_MONO_PCM16);
  float mix[12] = {volume, volume};
  ndspChnSetMix(ch, mix);
  memset(wb, 0, sizeof(*wb));
  wb->data_vaddr = s->pcm;
  wb->nsamples = s->samples;
  ndspChnWaveBufAdd(ch, wb);
}

void audioSetLoop(int slot, bool loop)
{
  streams[slot].loop = loop;
}
