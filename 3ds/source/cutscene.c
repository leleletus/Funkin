// Cutscenes: MPEG-1 video (pl_mpeg, decoded on the CPU) converted to a GPU texture by the console's YUV-to-RGB
// hardware (Y2R), with the soundtrack streamed as Vorbis and used as the clock. Decoding runs on its own thread
// (the New 3DS's third core when there is one); frames that arrive late are dropped, so the picture never drifts
// from the sound.
#include "cutscene.h"

#include <stdio.h>
#include <stdlib.h>
#include <string.h>

#define PL_MPEG_IMPLEMENTATION
#include "vendor/pl_mpeg.h"

#define TEX_W 512
#define TEX_H 512

static plm_t *plm;
static C3D_Tex tex;
static Tex3DS_SubTexture sub;
static C2D_Image image;
static u8 *yBuf, *uBuf, *vBuf;
static int vw, vh;
static bool active, haveFrame, y2rOk, convertPending;
static double frameDuration, readyTime;
static u32 decodedFrames, skippedFrames;
static float elapsed;
static Thread decoder;
static volatile bool decoderRun, frameReady, videoEnded;
static volatile double clockNow;
static double duration, loopFrom = -1;
static bool ownSound;
static volatile bool seekRequest;

// Decoder thread: keeps one decoded frame waiting in the YUV buffers (linear memory, for the Y2R DMA).
static void decoderMain(void *arg)
{
  (void)arg;
  while (decoderRun)
  {
    if (seekRequest)
    {
      plm_seek(plm, loopFrom, 0);
      seekRequest = false;
      videoEnded = false;
    }
    if (frameReady)
    {
      svcSleepThread(2000000LL);
      continue;
    }
    plm_frame_t *f = plm_decode_video(plm);
    if (!f)
    {
      videoEnded = true;
      svcSleepThread(10000000LL);
      continue;
    }
    if (f->time + frameDuration < clockNow)
    {
      skippedFrames++; // already late: do not spend time copying it
      continue;
    }
    for (int y = 0; y < vh; y++)
      memcpy(yBuf + y * vw, f->y.data + y * f->y.width, vw);
    for (int y = 0; y < vh / 2; y++)
    {
      memcpy(uBuf + y * (vw / 2), f->cb.data + y * f->cb.width, vw / 2);
      memcpy(vBuf + y * (vw / 2), f->cr.data + y * f->cr.width, vw / 2);
    }
    readyTime = f->time;
    __sync_synchronize(); // the planes are written before the main thread sees the flag
    frameReady = true;
  }
}

static bool convertFrame(void)
{
  GSPGPU_FlushDataCache(yBuf, vw * vh);
  GSPGPU_FlushDataCache(uBuf, vw * vh / 4);
  GSPGPU_FlushDataCache(vBuf, vw * vh / 4);
  Y2RU_SetSendingY(yBuf, vw * vh, vw, 0);
  Y2RU_SetSendingU(uBuf, vw * vh / 4, vw / 2, 0);
  Y2RU_SetSendingV(vBuf, vw * vh / 4, vw / 2, 0);
  Y2RU_SetReceiving(tex.data, vw * vh * 2, vw * 8 * 2, 0);
  Y2RU_StartConversion();
  Handle done;
  Y2RU_GetTransferEndEvent(&done);
  Result r = svcWaitSynchronization(done, 200000000LL);
  GSPGPU_InvalidateDataCache(tex.data, vw * vh * 2);
  return R_SUCCEEDED(r);
}

// Called while a frame is being built (after C3D_FrameBegin has waited for the GPU): converts the due frame.
static void convertDue(void)
{
  if (!convertPending) return;
  convertPending = false;
  __sync_synchronize();
  if (y2rOk && convertFrame())
  {
    decodedFrames++;
    haveFrame = true;
  }
  __sync_synchronize();
  frameReady = false;
}

bool cutsceneStart(const char *name)
{
  return cutsceneStartLoop(name, -1, true);
}

bool cutsceneStartLoop(const char *name, double loopStart, bool withSound)
{
  cutsceneStop();
  char path[128];
  snprintf(path, sizeof(path), DATA "/videos/%s.mpg", name);
  plm = plm_create_with_filename(path);
  if (!plm) return false;
  plm_set_audio_enabled(plm, 0);
  vw = plm_get_width(plm);
  vh = plm_get_height(plm);
  if (vw > TEX_W || vh > TEX_H || (vw % 8) || (vh % 8))
  {
    logLine("cutscene %s: %dx%d is not supported", name, vw, vh);
    plm_destroy(plm);
    plm = NULL;
    return false;
  }
  frameDuration = 1.0 / plm_get_framerate(plm);
  duration = plm_get_duration(plm); // reads the file: only before the decoder thread starts
  if (!C3D_TexInit(&tex, TEX_W, TEX_H, GPU_RGB565))
  {
    plm_destroy(plm);
    plm = NULL;
    return false;
  }
  C3D_TexSetFilter(&tex, GPU_LINEAR, GPU_LINEAR);
  memset(tex.data, 0, tex.size);
  yBuf = linearAlloc(vw * vh);
  uBuf = linearAlloc(vw * vh / 4);
  vBuf = linearAlloc(vw * vh / 4);

  y2rOk = R_SUCCEEDED(y2rInit());
  Y2RU_ConversionParams p = {0};
  p.input_format = INPUT_YUV420_INDIV_8;
  p.output_format = OUTPUT_RGB_16_565;
  p.rotation = ROTATION_NONE;
  p.block_alignment = BLOCK_8_BY_8;
  p.input_line_width = vw;
  p.input_lines = vh;
  p.standard_coefficient = COEFFICIENT_ITU_R_BT_601_SCALING;
  p.alpha = 0xFF;
  if (y2rOk) Y2RU_SetConversionParams(&p);
  Y2RU_SetTransferEndInterrupt(true);

  // Y2R writes the picture's first line first; the GPU reads textures bottom-up, so v runs downwards here.
  sub.width = vw;
  sub.height = vh;
  sub.left = 0;
  sub.right = (float)vw / TEX_W;
  sub.top = 1.0f;
  sub.bottom = 1.0f - (float)vh / TEX_H;
  image.tex = &tex;
  image.subtex = &sub;

  bool sound = false;
  ownSound = withSound;
  loopFrom = loopStart;
  seekRequest = false;
  if (withSound)
  {
    snprintf(path, sizeof(path), DATA "/videos/%s.ogg", name);
    sound = audioOpen(0, path);
    if (sound) audioPlay();
  }
  decodedFrames = skippedFrames = 0;
  elapsed = 0;
  haveFrame = false;
  frameReady = videoEnded = convertPending = false;
  clockNow = 0;
  decoderRun = true;
  bool n3ds = false;
  APT_CheckNew3DS(&n3ds);
  s32 prio = 0x30;
  svcGetThreadPriority(&prio, CUR_THREAD_HANDLE);
  decoder = threadCreate(decoderMain, NULL, 64 * 1024, prio + 1, n3ds ? 2 : -2, false);
  if (!decoder) decoder = threadCreate(decoderMain, NULL, 64 * 1024, prio + 1, -2, false);
  active = true;
  logLine("cutscene %s: %dx%d %.2f fps sound=%d y2r=%d linearFree=%luKB", name, vw, vh, plm_get_framerate(plm), sound, y2rOk,
          (unsigned long)linearFreeKB());
  return true;
}

void cutsceneStop(void)
{
  if (!active) return;
  logLine("cutscene end: %lu frames shown, %lu skipped", (unsigned long)decodedFrames, (unsigned long)skippedFrames);
  decoderRun = false;
  if (decoder)
  {
    threadJoin(decoder, U64_MAX);
    threadFree(decoder);
    decoder = NULL;
  }
  if (ownSound) audioClose(0);
  if (plm) plm_destroy(plm);
  plm = NULL;
  C3D_TexDelete(&tex);
  linearFree(yBuf);
  linearFree(uBuf);
  linearFree(vBuf);
  yBuf = uBuf = vBuf = NULL;
  if (y2rOk) y2rExit();
  active = false;
}

bool cutsceneUpdate(float dt, u32 down)
{
  if (!active) return false;
  elapsed += dt;
  if (loopFrom < 0 && (down & (KEY_A | KEY_START)))
  {
    cutsceneStop();
    return false;
  }
  double clock = ownSound ? audioPositionMs() / 1000.0 : 0;
  if (clock <= 0) clock = elapsed / 1000.0; // no sound of its own: the system timer drives the video
  if (!ownSound && loopFrom >= 0 && clock >= duration && !seekRequest)
  {
    // Loop: back to loopFrom (a keyframe) on the decoder thread.
    elapsed -= (float)((duration - loopFrom) * 1000.0);
    clock = elapsed / 1000.0;
    frameReady = false;
    seekRequest = true;
  }
  clockNow = clock;
  // A decoded frame that is due is converted when the next frame is drawn (convertDue), once the GPU has
  // finished the previous one: Y2R must not write the texture while the GPU may still be reading it.
  if (frameReady && readyTime <= clock + 0.005) convertPending = true;
  if (loopFrom < 0 && videoEnded && !frameReady && ((ownSound && audioFinished()) || clock > duration + 0.5))
  {
    cutsceneStop();
    return false;
  }
  return true;
}

void cutsceneDraw(void)
{
  convertDue();
  C2D_TargetClear(top, C2D_Color32(0, 0, 0, 255));
  C2D_SceneBegin(top);
  if (haveFrame)
  {
    float s = (float)TOP_W / vw;
    C2D_DrawImageAt(image, 0, (TOP_H - vh * s) / 2, 0.5f, NULL, s, s);
  }
  C2D_TargetClear(bottom, C2D_Color32(0, 0, 0, 255));
  C2D_SceneBegin(bottom);
  text("A / START: skip", BOT_W / 2, 220, 0.45f, C2D_Color32(150, 150, 150, 255), C2D_AlignCenter);
}

bool cutsceneActive(void)
{
  return active;
}

void cutsceneDrawVideo(float x, float y, float width)
{
  convertDue();
  if (!haveFrame) return;
  float sc = width / vw;
  C2D_DrawImageAt(image, x, y, 0.3f, NULL, sc, sc);
}
