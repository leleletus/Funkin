package nx;

#if (switch && cpp && NX_SD_ASSETS)
import openfl.display.Bitmap;
import openfl.display.BitmapData;

/**
 * The performance panel the leleletus ports share (installer/kit/lnx_hud.h): fps, frame times, resolution,
 * clocks, load of the cores and RAM. In every build, the public one too. Hidden until + and - are held together for
 * 1.5 s; the same hides it. While it is up, the game's own debug display is hidden, as both use the same corner.
 *
 * + and - alone wait 0.15 s for the other one before they reach the game (a shorter press reaches it when it is released),
 * and neither does while both are held, so that opening the panel does not pause the song: an SDL event filter takes the presses of the controllers and pushes back what lnx_hud_buttons lets through.
 */
@:buildXml("<files id='haxe'><compilerflag value='-I${DEVKITPRO}/portlibs/switch/include'/><compilerflag value='-I${NX_INSTALLER_DIR}'/></files>")
@:cppFileCode('
#include <switch.h>
#include <SDL2/SDL.h>
#include "kit/lnx_hud.h"

#define NXHUD_PADS 4
#define NXHUD_OURS 0x4E /* in the padding of the events pushed back, so that the filter lets them through */

static lnx_hud nxhud;
static lnx_hud_keys nxhud_keys[NXHUD_PADS];
static SDL_JoystickID nxhud_ids[NXHUD_PADS];
static int nxhud_pads = 0;
static volatile int nxhud_down[NXHUD_PADS][2]; /* +, - as the controller has them */
static int nxhud_sent[NXHUD_PADS][2];          /* ... and as the game has them */
static int nxhud_slot[NXHUD_PADS][2];          /* where each of the two buttons went when it was pressed */
static volatile int nxhud_swap = 0;             /* one Joy-Con: SDL has its + or - as - and its stick as + */
static SDL_EventFilter nxhud_next = NULL;
static void *nxhud_next_data = NULL;

static int nxhud_filter(void *data, SDL_Event *e)
{
  if ((e->type == SDL_CONTROLLERBUTTONDOWN || e->type == SDL_CONTROLLERBUTTONUP) && e->cbutton.padding1 != NXHUD_OURS
      && (e->cbutton.button == SDL_CONTROLLER_BUTTON_START || e->cbutton.button == SDL_CONTROLLER_BUTTON_BACK))
  {
    int i = 0;
    while (i < nxhud_pads && nxhud_ids[i] != e->cbutton.which) i++;
    if (i < NXHUD_PADS)
    {
      if (i == nxhud_pads) nxhud_ids[nxhud_pads++] = e->cbutton.which;
      int minus = e->cbutton.button == SDL_CONTROLLER_BUTTON_BACK, down = e->type == SDL_CONTROLLERBUTTONDOWN;
      if (down) nxhud_slot[i][minus] = minus ^ nxhud_swap;
      nxhud_down[i][nxhud_slot[i][minus]] = down;
      return 0;
    }
  }
  return nxhud_next ? nxhud_next(nxhud_next_data, e) : 1;
}

static void nxhud_init(void)
{
  if (!SDL_GetEventFilter(&nxhud_next, &nxhud_next_data)) nxhud_next = NULL;
  /* SDL_SetEventFilter also empties the queue of waiting events. */
  SDL_SetEventFilter(nxhud_filter, NULL);
}

static void nxhud_send(int pad, int minus, int down)
{
  SDL_Event e;
  SDL_zero(e);
  e.type = down ? SDL_CONTROLLERBUTTONDOWN : SDL_CONTROLLERBUTTONUP;
  e.cbutton.timestamp = SDL_GetTicks();
  e.cbutton.which = nxhud_ids[pad];
  e.cbutton.button = minus ? SDL_CONTROLLER_BUTTON_BACK : SDL_CONTROLLER_BUTTON_START;
  e.cbutton.state = down ? SDL_PRESSED : SDL_RELEASED;
  e.cbutton.padding1 = NXHUD_OURS;
  SDL_PushEvent(&e);
}

/* 1 = shown or hidden just now. */
static int nxhud_buttons(uint64_t now)
{
  int changed = 0;
  for (int i = 0; i < nxhud_pads; i++)
  {
    int out[2] = {nxhud_down[i][0], nxhud_down[i][1]};
    changed |= lnx_hud_buttons(&nxhud, &nxhud_keys[i], &out[0], &out[1], now);
    for (int k = 0; k < 2; k++)
      if (out[k] != nxhud_sent[i][k]) nxhud_send(i, k, nxhud_sent[i][k] = out[k]);
  }
  return changed;
}

/* Horizon only gives the idle time of the core the calling thread runs on: one small thread per core (3 belongs to the
   system) reads it every 100 ms, only while the panel is up. */
static volatile uint64_t nxhud_idle[3];
static Thread nxhud_samplers[3];
static int nxhud_sampling[3];
static volatile int nxhud_stop = 0;

static void nxhud_sampler(void *arg)
{
  int core = (int)(intptr_t)arg;
  while (!nxhud_stop)
  {
    u64 v = 0;
    if (R_SUCCEEDED(svcGetInfo(&v, InfoType_IdleTickCount, INVALID_HANDLE, (u64)-1))) nxhud_idle[core] = v;
    svcSleepThread(100000000ULL);
  }
}

static void nxhud_samplers_start(void)
{
  nxhud_stop = 0;
  for (int c = 0; c < 3; c++)
  {
    nxhud_idle[c] = 0;
    if (nxhud_sampling[c] || R_FAILED(threadCreate(&nxhud_samplers[c], nxhud_sampler, (void *)(intptr_t)c, NULL, 0x4000, 0x20, c))) continue;
    nxhud_sampling[c] = R_SUCCEEDED(threadStart(&nxhud_samplers[c]));
    if (!nxhud_sampling[c]) threadClose(&nxhud_samplers[c]);
  }
}

/* Waits for them: 0.1 s at most. */
static void nxhud_samplers_end(void)
{
  nxhud_stop = 1;
  for (int c = 0; c < 3; c++)
    if (nxhud_sampling[c])
    {
      threadWaitForExit(&nxhud_samplers[c]);
      threadClose(&nxhud_samplers[c]);
      nxhud_sampling[c] = 0;
    }
}

/* Load of a core since the last call for it, 0..1; -1 = not known yet. */
static float nxhud_load(int core)
{
  static uint64_t idle_before[3], time_before[3];
  uint64_t idle = nxhud_idle[core], now = armGetSystemTick(), idle0 = idle_before[core], time0 = time_before[core];
  idle_before[core] = idle;
  time_before[core] = now;
  if (!idle || !idle0 || idle < idle0 || now <= time0) return -1;
  float load = 1.0f - (float)(idle - idle0) / (float)(now - time0);
  return load < 0 ? 0 : load;
}

/* Copies the panel to `out` when it was drawn again: its height, or 0. */
static int nxhud_draw(int res_w, int res_h, int out_w, int out_h, int cpu, int gpu, float c0, float c1, float c2, int ram, int ram_total, void *out)
{
  lnx_hud_stats st;
  int w = 0, h = 0, changed = 0;
  memset(&st, 0, sizeof(st));
  st.res_w = res_w; st.res_h = res_h; st.out_w = out_w; st.out_h = out_h;
  st.cpu_mhz = cpu; st.gpu_mhz = gpu;
  st.cores = 3; st.core[0] = c0; st.core[1] = c1; st.core[2] = c2;
  st.ram_used = ram; st.ram_total = ram_total;
  const uint32_t *px = lnx_hud_draw(&nxhud, &st, &w, &h, &changed);
  if (!px || !changed) return 0;
  memcpy(out, px, sizeof(nxhud.px));
  return h;
}
')
class NXHud
{
  static inline final CORES:Int = 3;

  static var ready:Bool = false;
  static var image:Null<Bitmap> = null;
  static var pixels:Null<haxe.io.Bytes> = null;

  static var gameDisplayVisible:Bool = true;
  static var cpuMhz:Int = 0;
  static var gpuMhz:Int = 0;
  static var ramUsed:Int = 0;
  static var ramTotal:Int = 0;
  static var sampleTime:Float = -1;
  static var load:Array<Float> = [for (_ in 0...CORES) -1.0];

  /** Once per frame, from NXPerformance.update. */
  public static function update():Void
  {
    if (!ready)
    {
      ready = true;
      untyped __cpp__('nxhud_init()');
    }
    untyped __cpp__('nxhud_swap = {0}', nx.controls.NXPads.isSingle());
    var now:Float = haxe.Timer.stamp() * 1e9;
    if (untyped __cpp__('nxhud_buttons((uint64_t){0}) != 0', now))
    {
      var on:Bool = untyped __cpp__('lnx_hud_visible(&nxhud) != 0');
      NXDeepTrace.logButtonEvent('PLUS+MINUS', on ? 'Performance panel shown' : 'Performance panel hidden');
      if (on) show();
      else hide();
    }
    untyped __cpp__('lnx_hud_frame(&nxhud, (uint64_t){0})', now);
    if (image != null) draw();
  }

  /** The panel is on the screen. */
  public static var visible(get, never):Bool;

  static function get_visible():Bool
  {
    return image != null;
  }

  static function show():Void
  {
    untyped __cpp__('nxhud_samplers_start()');
    sampleTime = -1;
    ramTotal = Std.int(NXPerformance.getHeapTotalMB());
    load = [for (_ in 0...CORES) -1.0];
    var stage = openfl.Lib.current.stage;
    pixels = haxe.io.Bytes.alloc(untyped __cpp__('(int)sizeof(nxhud.px)'));
    image = new Bitmap(new BitmapData(untyped __cpp__('LNX_HUD_W'), untyped __cpp__('LNX_HUD_H'), true, 0), null, false);
    image.x = image.y = 8;
    stage.addChild(image);
    if (Main.debugDisplay == null) return;
    gameDisplayVisible = Main.debugDisplay.visible;
    Main.debugDisplay.visible = false;
  }

  static function hide():Void
  {
    if (image == null) return;
    untyped __cpp__('nxhud_samplers_end()');
    if (image.parent != null) image.parent.removeChild(image);
    image.bitmapData.dispose();
    image = null;
    pixels = null;
    if (Main.debugDisplay != null) Main.debugDisplay.visible = gameDisplayVisible;
  }

  /** What changes slowly, twice per second. */
  static function measure():Void
  {
    var now:Float = haxe.Timer.stamp();
    if (sampleTime >= 0 && now - sampleTime < 0.5) return;
    sampleTime = now;
    for (i in 0...CORES)
      load[i] = untyped __cpp__('nxhud_load({0})', i);
    cpuMhz = NXClocks.mhz(0);
    gpuMhz = NXClocks.mhz(1);
    // What the game has allocated: the process itself always holds its whole heap.
    ramUsed = Std.int(NXPerformance.getNativeHeapUsed());
  }

  static function draw():Void
  {
    measure();
    var stage = openfl.Lib.current.stage;
    image.scaleX = image.scaleY = Math.max(1, Std.int(stage.stageHeight / 360));
    var data:haxe.io.BytesData = pixels.getData();
    var height:Int = untyped __cpp__('nxhud_draw({0}, {1}, {2}, {3}, {4}, {5}, {6}, {7}, {8}, {9}, {10}, &{11}[0])', flixel.FlxG.width, flixel.FlxG.height,
      stage.stageWidth, stage.stageHeight, cpuMhz, gpuMhz, load[0], load[1], load[2], ramUsed, ramTotal, data);
    if (height <= 0) return;
    var bitmap:BitmapData = image.bitmapData;
    bitmap.image.setPixels(new lime.math.Rectangle(0, 0, bitmap.width, height), pixels, lime.graphics.PixelFormat.RGBA32);
    image.bitmapData = bitmap; // marks the stage to be drawn again
    image.smoothing = false;
  }
}
#end
