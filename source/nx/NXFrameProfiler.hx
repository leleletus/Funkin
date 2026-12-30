package nx;

import flixel.FlxG;

/**
 * Test builds: per-frame profile of where the time goes, to find what limits a slow song before changing anything.
 *
 * A frame on Switch runs, on the main thread: lime's onUpdate, then lime's onRender, in which OpenFL broadcasts
 * ENTER_FRAME (flixel's update and draw: the game logic and the building of the draw lists) and then renders the stage
 * (the OpenGL calls); then lime swaps the buffers, which waits for the GPU and the display. Every frame is split into:
 *
 *   upd  flixel update (FlxG.signals.preUpdate -> postUpdate): game logic, scripts, animation
 *   drw  flixel draw (preDraw -> postDraw): draw lists, flixel-animate
 *   ren  OpenFL render (postDraw -> end of onRender): GL command submission on the CPU
 *   oth  the rest of onUpdate/onRender (events, audio and video updates)
 *   swp  end of onRender -> next frame: buffer swap (waits for the GPU and vsync) and lime's 60 Hz timer
 *   gpu  GPU time of the render (GL_TIME_ELAPSED query around it, read a few frames later)
 *
 * Every 2 s a line goes to logs/frameprof.log: drawn frames, worst frame, frames over 18 ms and 34 ms, average and
 * worst of each part, the busy share of cores 0-2 (idle tick counters), main-thread CPU, clocks, GC collections seen
 * (drops in hxcpp's MemUsage) and the breakdown of the worst frame. At the end of each song a SUMMARY line gives the
 * same over the whole song plus percentiles. The file is written by a separate thread: writing to the SD card from
 * the main thread would itself cause hitches.
 *
 * nx_devtools.cfg: frame_profiler=true turns it on (the PERF_SONGS autotest turns it on too).
 */
#if (switch && cpp)
@:buildXml("<files id='haxe'><compilerflag value='-I${DEVKITPRO}/portlibs/switch/include'/><compilerflag value='-DNXIO_WRAP' if='NX_IO_PROFILE'/></files>")
@:cppFileCode('
#include <stdio.h>
#include <switch.h>
#include <EGL/egl.h>

typedef void (*nxfp_gen_t)(int, unsigned int *);
typedef void (*nxfp_begin_t)(unsigned int, unsigned int);
typedef void (*nxfp_end_t)(unsigned int);
typedef void (*nxfp_geti_t)(unsigned int, unsigned int, int *);
typedef void (*nxfp_getu64_t)(unsigned int, unsigned int, uint64_t *);

static nxfp_gen_t nxfp_gen = 0;
static nxfp_begin_t nxfp_begin = 0;
static nxfp_end_t nxfp_end = 0;
static nxfp_geti_t nxfp_geti = 0;
static nxfp_getu64_t nxfp_getu64 = 0;
static unsigned int nxfp_queries[4];
static int nxfp_used[4];
static int nxfp_gl_ok = -1;

#define NXFP_TIME_ELAPSED 0x88BF
#define NXFP_QUERY_RESULT 0x8866
#define NXFP_QUERY_RESULT_AVAILABLE 0x8867

static int nxfp_gl_init(void)
{
  if (nxfp_gl_ok >= 0) return nxfp_gl_ok;
  nxfp_gen = (nxfp_gen_t)eglGetProcAddress("glGenQueries");
  nxfp_begin = (nxfp_begin_t)eglGetProcAddress("glBeginQuery");
  nxfp_end = (nxfp_end_t)eglGetProcAddress("glEndQuery");
  nxfp_geti = (nxfp_geti_t)eglGetProcAddress("glGetQueryObjectiv");
  nxfp_getu64 = (nxfp_getu64_t)eglGetProcAddress("glGetQueryObjectui64v");
  nxfp_gl_ok = (nxfp_gen && nxfp_begin && nxfp_end && nxfp_geti && nxfp_getu64) ? 1 : 0;
  if (nxfp_gl_ok) nxfp_gen(4, nxfp_queries);
  return nxfp_gl_ok;
}

// Reads the query of slot i if it was used and its result is ready: GPU ms, or -1.
static double nxfp_gl_read(int i)
{
  if (!nxfp_gl_ok || !nxfp_used[i]) return -1.0;
  int ready = 0;
  nxfp_geti(nxfp_queries[i], NXFP_QUERY_RESULT_AVAILABLE, &ready);
  if (!ready) return -2.0;
  uint64_t ns = 0;
  nxfp_getu64(nxfp_queries[i], NXFP_QUERY_RESULT, &ns);
  nxfp_used[i] = 0;
  return (double)ns / 1000000.0;
}

static void nxfp_gl_begin(int i) { if (nxfp_gl_ok) nxfp_begin(NXFP_TIME_ELAPSED, nxfp_queries[i]); }
static void nxfp_gl_end(int i) { if (nxfp_gl_ok) { nxfp_end(NXFP_TIME_ELAPSED); nxfp_used[i] = 1; } }

// Horizon only gives the idle tick counter of the core the calling thread runs on: one small sampler thread per core
// (0-2; 3 belongs to the system) reads it every 100 ms. High priority so it is not starved when its core is busy; it runs
// for a few microseconds per wake-up.
static volatile uint64_t nxfp_idle[3];
static Thread nxfp_samplers[3];
static int nxfp_samplers_on = 0;

static void nxfp_sampler(void *arg)
{
  int core = (int)(intptr_t)arg;
  while (1)
  {
    u64 v = 0;
    if (R_SUCCEEDED(svcGetInfo(&v, InfoType_IdleTickCount, INVALID_HANDLE, (u64)-1))) nxfp_idle[core] = v;
    svcSleepThread(100000000ULL);
  }
}

static void nxfp_start_samplers(void)
{
  if (nxfp_samplers_on) return;
  nxfp_samplers_on = 1;
  for (int c = 0; c < 3; c++)
    if (R_SUCCEEDED(threadCreate(&nxfp_samplers[c], nxfp_sampler, (void *)(intptr_t)c, NULL, 0x4000, 0x20, c)))
      threadStart(&nxfp_samplers[c]);
}

static uint64_t nxfp_idle_ticks(int core) { return nxfp_idle[core]; }

static double nxfp_thread_cpu_ms(void)
{
  u64 ticks = 0;
  if (R_FAILED(svcGetInfo(&ticks, InfoType_ThreadTickCount, CUR_THREAD_HANDLE, (u64)-1))) return -1.0;
  return (double)ticks * 1000.0 / 19200000.0;
}

static double nxfp_now_ms(void) { return (double)armGetSystemTick() * 1000.0 / 19200000.0; }

// File reads (test builds link fread through here, project.hxp configureSwitchIoProfile): time, bytes and reads over
// 1 ms on the main thread, and time on the other threads.
static Handle nxfp_main_thread = 0;
static volatile uint64_t nxfp_io_main_ticks = 0, nxfp_io_main_bytes = 0, nxfp_io_main_slow = 0, nxfp_io_other_ticks = 0;
#ifdef NXIO_WRAP
extern "C" size_t __real_fread(void *ptr, size_t size, size_t n, FILE *f);
extern "C" size_t __wrap_fread(void *ptr, size_t size, size_t n, FILE *f)
{
  uint64_t t0 = armGetSystemTick();
  size_t got = __real_fread(ptr, size, n, f);
  uint64_t dt = armGetSystemTick() - t0;
  if (nxfp_main_thread != 0 && threadGetCurHandle() == nxfp_main_thread)
  {
    nxfp_io_main_ticks += dt;
    nxfp_io_main_bytes += (uint64_t)got * size;
    if (dt > 19200) nxfp_io_main_slow++;
  }
  else __atomic_add_fetch(&nxfp_io_other_ticks, dt, __ATOMIC_RELAXED);
  return got;
}
#endif
static double nxfp_io_ms(int which)
{
  switch (which)
  {
    case 0: return (double)nxfp_io_main_ticks * 1000.0 / 19200000.0;
    case 1: return (double)nxfp_io_main_bytes / 1048576.0;
    case 2: return (double)nxfp_io_main_slow;
    default: return (double)nxfp_io_other_ticks * 1000.0 / 19200000.0;
  }
}
static double nxfp_ticks_ms(uint64_t t) { return (double)t * 1000.0 / 19200000.0; }

// ---- Sampling profiler (test builds; the build keeps HXCPP_STACK_TRACE, so every thread has a stack of Haxe frames).
// A thread on core 2 reads the top frame of the main thread every millisecond while a song plays and counts the function
// (StackPosition) it is in, and its caller. Every pointer is checked against the stack of the main thread, the heap and the
// image of the game before it is followed, so a read that races with a push or a pop is dropped, never dereferenced.
#ifdef HXCPP_STACK_TRACE
extern char *fake_heap_start;
extern char *fake_heap_end;
static hx::StackContext *nxfp_ctx = 0;
static uintptr_t nxfp_img_lo = 0, nxfp_img_hi = 0, nxfp_stk_lo = 0, nxfp_stk_hi = 0;
static volatile int nxfp_sampling = 0;
static volatile uint32_t nxfp_samples = 0, nxfp_unknown = 0;
#define NXFP_SLOTS 4096
static const void *volatile nxfp_key[NXFP_SLOTS];
static volatile uint32_t nxfp_cnt[NXFP_SLOTS];
static const void *volatile nxfp_pkey[NXFP_SLOTS][2];
static volatile uint32_t nxfp_pcnt[NXFP_SLOTS];
static Thread nxfp_prof_thread;

static int nxfp_in(uintptr_t p, uintptr_t lo, uintptr_t hi) { return p >= lo && p < hi; }
static int nxfp_in_img(const void *p) { return nxfp_in((uintptr_t)p, nxfp_img_lo, nxfp_img_hi); }

static void nxfp_count1(const void *k)
{
  uint32_t h = (uint32_t)(((uintptr_t)k >> 3) * 2654435761u) & (NXFP_SLOTS - 1);
  for (int n = 0; n < NXFP_SLOTS; n++, h = (h + 1) & (NXFP_SLOTS - 1))
  {
    if (nxfp_key[h] == k) { nxfp_cnt[h]++; return; }
    if (nxfp_key[h] == 0) { nxfp_key[h] = k; nxfp_cnt[h] = 1; return; }
  }
}

static void nxfp_count2(const void *a, const void *b)
{
  uint32_t h = (uint32_t)((((uintptr_t)a >> 3) * 2654435761u) ^ (((uintptr_t)b >> 3) * 40503u)) & (NXFP_SLOTS - 1);
  for (int n = 0; n < NXFP_SLOTS; n++, h = (h + 1) & (NXFP_SLOTS - 1))
  {
    if (nxfp_pkey[h][0] == a && nxfp_pkey[h][1] == b) { nxfp_pcnt[h]++; return; }
    if (nxfp_pkey[h][0] == 0) { nxfp_pkey[h][0] = a; nxfp_pkey[h][1] = b; nxfp_pcnt[h] = 1; return; }
  }
}

static const hx::StackPosition *nxfp_frame_pos(hx::StackFrame **frames, int i)
{
  hx::StackFrame *f = frames[i];
  if (!nxfp_in((uintptr_t)f, nxfp_stk_lo, nxfp_stk_hi)) return 0;
  const hx::StackPosition *pos = f->position;
  if (!nxfp_in_img(pos) || !nxfp_in_img(pos->fullName)) return 0;
  return pos;
}

static void nxfp_prof_loop(void *arg)
{
  (void)arg;
  while (1)
  {
    svcSleepThread(1000000ULL);
    if (!nxfp_sampling || nxfp_ctx == 0) continue;
    int size = nxfp_ctx->mStackFrames.mSize;
    hx::StackFrame **frames = nxfp_ctx->mStackFrames.mPtr;
    if (size <= 0 || size > 100000 || !nxfp_in((uintptr_t)frames, (uintptr_t)fake_heap_start, (uintptr_t)fake_heap_end)) continue;
    const hx::StackPosition *top = nxfp_frame_pos(frames, size - 1);
    nxfp_samples++;
    if (!top) { nxfp_unknown++; continue; }
    nxfp_count1(top);
    const hx::StackPosition *parent = size > 1 ? nxfp_frame_pos(frames, size - 2) : 0;
    if (parent) nxfp_count2(parent, top);
  }
}

static void nxfp_region(uintptr_t addr, uintptr_t *lo, uintptr_t *hi)
{
  MemoryInfo mi; u32 pi;
  if (R_FAILED(svcQueryMemory(&mi, &pi, addr))) return;
  *lo = mi.addr; *hi = mi.addr + mi.size;
}

static void nxfp_prof_init(void)
{
  if (nxfp_ctx) return;
  nxfp_ctx = hx::StackContext::getCurrent();
  // The game image: the code region of this function and the code/data regions that follow it.
  MemoryInfo mi; u32 pi;
  uintptr_t a = (uintptr_t)&nxfp_prof_loop;
  if (R_FAILED(svcQueryMemory(&mi, &pi, a))) return;
  nxfp_img_lo = mi.addr; nxfp_img_hi = mi.addr + mi.size;
  // An .nro loaded by hbloader is mapped as module code (text and rodata static, data mutable); a program as code.
  while (R_SUCCEEDED(svcQueryMemory(&mi, &pi, nxfp_img_hi)))
  {
    u32 t = mi.type & 0xff;
    if (t != MemType_CodeStatic && t != MemType_CodeMutable && t != MemType_ModuleCodeStatic && t != MemType_ModuleCodeMutable) break;
    nxfp_img_hi = mi.addr + mi.size;
  }
  int local = 0;
  nxfp_region((uintptr_t)&local, &nxfp_stk_lo, &nxfp_stk_hi);
  if (R_SUCCEEDED(threadCreate(&nxfp_prof_thread, nxfp_prof_loop, 0, NULL, 0x4000, 0x20, 2))) threadStart(&nxfp_prof_thread);
}

static void nxfp_prof_reset(void)
{
  for (int i = 0; i < NXFP_SLOTS; i++) { nxfp_key[i] = 0; nxfp_cnt[i] = 0; nxfp_pkey[i][0] = 0; nxfp_pkey[i][1] = 0; nxfp_pcnt[i] = 0; }
  nxfp_samples = 0; nxfp_unknown = 0;
}

// The n most sampled functions (or caller > callee pairs), as "share% name; ...".
static ::String nxfp_prof_top(int n, int pairs)
{
  static int used[NXFP_SLOTS];
  for (int i = 0; i < NXFP_SLOTS; i++) used[i] = 0;
  ::String out = HX_CSTRING("");
  uint32_t total = nxfp_samples ? nxfp_samples : 1;
  for (int k = 0; k < n; k++)
  {
    int best = -1; uint32_t bestc = 0;
    for (int i = 0; i < NXFP_SLOTS; i++)
    {
      uint32_t c = pairs ? nxfp_pcnt[i] : nxfp_cnt[i];
      if (!used[i] && c > bestc) { best = i; bestc = c; }
    }
    if (best < 0) break;
    used[best] = 1;
    char buf[512];
    if (pairs)
      snprintf(buf, sizeof(buf), "%.1f%% %s > %s; ", bestc * 100.0 / total,
        ((const hx::StackPosition *)nxfp_pkey[best][0])->fullName, ((const hx::StackPosition *)nxfp_pkey[best][1])->fullName);
    else
      snprintf(buf, sizeof(buf), "%.1f%% %s; ", bestc * 100.0 / total, ((const hx::StackPosition *)nxfp_key[best])->fullName);
    out = out + ::String(buf);
  }
  return out;
}
#else
static void nxfp_prof_init(void) {}
static void nxfp_prof_reset(void) {}
static volatile int nxfp_sampling = 0;
static volatile uint32_t nxfp_samples = 0, nxfp_unknown = 0;
static ::String nxfp_prof_top(int n, int pairs) { return HX_CSTRING("(no HXCPP_STACK_TRACE)"); }
#endif
')
#end
class NXFrameProfiler
{
  public static var enabled(default, null):Bool = false;

  // Zones inside the game logic (PlayState, test builds): time per frame in each.
  public static inline final ZONE_SUPER:Int = 0; // super.update: sprites, characters, stage and the UPDATE script event
  public static inline final ZONE_NOTES:Int = 1; // processNotes
  public static inline final ZONE_SCRIPTS:Int = 2; // everything inside PlayState.dispatchEvent (mod and game scripts)
  static var zones:Array<Float> = [0, 0, 0];
  static var scriptDepth:Int = 0;

  public static inline function zoneStart():Float
  {
    return enabled ? nowMs() : -1;
  }

  public static function zoneEnd(zone:Int, start:Float):Void
  {
    if (start >= 0) zones[zone] += nowMs() - start;
  }

  /** dispatchEvent can be called from inside a script: only the outermost call counts. */
  public static function scriptsStart():Float
  {
    if (!enabled) return -1;
    scriptDepth++;
    return (scriptDepth == 1) ? nowMs() : -1;
  }

  public static function scriptsEnd(start:Float):Void
  {
    if (!enabled) return;
    scriptDepth--;
    if (start >= 0) zones[ZONE_SCRIPTS] += nowMs() - start;
  }

  #if (switch && cpp && NX_DEV_TOOLS)
  static inline final WINDOW_MS:Float = 2000.0;
  static inline final SLOW_MS:Float = 18.0;
  static inline final MISS_MS:Float = 34.0;

  // Marks of the current frame (ms, system tick clock), -1 when not seen this frame.
  static var frameStart:Float = -1;
  static var preUpdate:Float = -1;
  static var postUpdate:Float = -1;
  static var preDraw:Float = -1;
  static var postDraw:Float = -1;
  static var renderEnd:Float = -1;
  static var querySlot:Int = 0;
  static var queryOpen:Bool = false;
  static var lastGcUsage:Float = 0;
  static var gcThisFrame:Bool = false;

  static var win:Window = null;
  static var song:Window = null;
  static var songLabel:String = '';
  static var writer:Null<sys.thread.Deque<String>> = null;
  #end

  /** Test scenarios: while set, everything counts as one "song" with this name (its own SUMMARY and PROFILE). */
  public static var captureLabel:Null<String> = null;

  public static function enable():Void
  {
    #if (switch && cpp && NX_DEV_TOOLS)
    if (enabled) return;
    enabled = true;
    var app = lime.app.Application.current;
    app.onUpdate.add(onLimeUpdate, false, 100000);
    app.window.onRender.add(onRenderEnd, false, -100000);
    FlxG.signals.preUpdate.add(() -> if (frameStart >= 0) preUpdate = now());
    FlxG.signals.postUpdate.add(() -> if (frameStart >= 0) postUpdate = now());
    FlxG.signals.preDraw.add(() -> if (frameStart >= 0) preDraw = now());
    FlxG.signals.postDraw.add(onPostDraw);
    var gl:Int = untyped __cpp__('nxfp_gl_init()');
    untyped __cpp__('nxfp_main_thread = threadGetCurHandle()');
    untyped __cpp__('nxfp_start_samplers()');
    untyped __cpp__('nxfp_prof_init()');
    startWriter();
    log('START pacing=${NXFramePacing.mode} gpu_timer=${gl == 1 ? "yes" : "no"} window=${WINDOW_MS}ms slow>${SLOW_MS}ms miss>${MISS_MS}ms');
    #end
  }

  #if (switch && cpp && NX_DEV_TOOLS)
  static inline function now():Float
  {
    return nowMs();
  }

  static function onPostDraw():Void
  {
    if (frameStart < 0) return;
    postDraw = now();
    // The GPU work of this frame is the OpenFL render that follows.
    var result:Float = untyped __cpp__('nxfp_gl_read({0})', querySlot);
    if (result >= 0) addGpu(result);
    if (result != -2.0)
    {
      untyped __cpp__('nxfp_gl_begin({0})', querySlot);
      queryOpen = true;
    }
  }

  static function onRenderEnd(_):Void
  {
    if (frameStart < 0) return;
    if (queryOpen)
    {
      untyped __cpp__('nxfp_gl_end({0})', querySlot);
      queryOpen = false;
      querySlot = (querySlot + 1) % 4;
    }
    renderEnd = now();
  }

  static function onLimeUpdate(_:Int):Void
  {
    var t:Float = now();
    if (queryOpen)
    {
      // A frame that drew but did not render: close its query so the next one can begin.
      untyped __cpp__('nxfp_gl_end({0})', querySlot);
      queryOpen = false;
      querySlot = (querySlot + 1) % 4;
    }
    var usage:Float = untyped __global__.__hxcpp_gc_mem_info(0);
    if (usage < lastGcUsage) gcThisFrame = true;
    lastGcUsage = usage;
    if (frameStart >= 0) endFrame(t);
    frameStart = t;
    preUpdate = postUpdate = preDraw = postDraw = renderEnd = -1;
    gcThisFrame = false;
  }

  static var pendingGpu:Float = -1;

  static function addGpu(ms:Float):Void
  {
    pendingGpu = ms;
  }

  static function endFrame(t:Float):Void
  {
    var label:String = where();
    var inSong:Bool = label.indexOf('@') != -1;
    var songKey:String = inSong ? label.split('@')[0] : '';
    if (songKey != songLabel)
    {
      if (song != null && song.frames > 0)
      {
        log(song.summary('SUMMARY $songLabel'));
        var samples:Int = untyped __cpp__('(int)nxfp_samples');
        var unknown:Int = untyped __cpp__('(int)nxfp_unknown');
        var top:String = untyped __cpp__('nxfp_prof_top(30, 0)');
        var pairs:String = untyped __cpp__('nxfp_prof_top(30, 1)');
        log('PROFILE $songLabel samples $samples (dropped $unknown), self: $top');
        log('PROFILE $songLabel caller > callee: $pairs');
      }
      song = (songKey != '') ? new Window() : null;
      songLabel = songKey;
      untyped __cpp__('nxfp_prof_reset()');
      untyped __cpp__('nxfp_sampling = {0}', songKey != '' ? 1 : 0);
    }
    if (win == null) win = new Window();

    var frame:Float = t - frameStart;
    var upd:Float = (preUpdate >= 0 && postUpdate >= 0) ? postUpdate - preUpdate : 0;
    var drw:Float = (preDraw >= 0 && postDraw >= 0) ? postDraw - preDraw : 0;
    var ren:Float = (postDraw >= 0 && renderEnd >= 0) ? renderEnd - postDraw : 0;
    var swp:Float = (renderEnd >= 0) ? t - renderEnd : 0;
    var oth:Float = Math.max(0, frame - upd - drw - ren - swp);
    var gpu:Float = pendingGpu;
    pendingGpu = -1;
    win.add(frame, upd, drw, ren, oth, swp, gpu, gcThisFrame, zones);
    if (song != null) song.add(frame, upd, drw, ren, oth, swp, gpu, gcThisFrame, zones);
    zones = [0, 0, 0];
    scriptDepth = 0;

    if (t - win.start >= WINDOW_MS)
    {
      log(win.line(label));
      win = new Window();
    }
  }

  static function where():String
  {
    if (captureLabel != null) return captureLabel + '@';
    var ps = funkin.play.PlayState.instance;
    if (ps != null)
    {
      if (ps.subState != null || @:privateAccess ps.startingSong || ps.isInCutscene) return 'song-other';
      return '${ps.currentSong?.id}@${Math.round(funkin.Conductor.instance.songPosition / 1000)}s';
    }
    var state = FlxG.state;
    return (state == null) ? '-' : Type.getClassName(Type.getClass(state)).split('.').pop();
  }

  static function startWriter():Void
  {
    var queue = new sys.thread.Deque<String>();
    writer = queue;
    var path:String = NXMain.getSafeAppSubPath('logs/frameprof.log');
    sys.thread.Thread.create(function()
    {
      var out:Null<sys.io.FileOutput> = null;
      while (true)
      {
        var line:String = queue.pop(true);
        try
        {
          if (out == null) out = sys.io.File.append(path);
          out.writeString(line + '\n');
          out.flush();
        }
        catch (e:Dynamic) {}
      }
    });
  }

  static function log(line:String):Void
  {
    if (writer == null) return;
    var stamp:String = DateTools.format(Date.now(), '%H:%M:%S');
    writer.add('[$stamp] $line');
  }
  #end

  public static function nowMs():Float
  {
    #if (switch && cpp)
    return untyped __cpp__('nxfp_now_ms()');
    #else
    return haxe.Timer.stamp() * 1000;
    #end
  }

  public static function cpuOfCores():Array<Float>
  {
    #if (switch && cpp)
    return [for (c in 0...3) untyped __cpp__('nxfp_ticks_ms(nxfp_idle_ticks({0}))', c)];
    #else
    return [];
    #end
  }

  /** [main-thread read ms, main-thread MB read, main-thread reads over 1 ms, other threads read ms], cumulative. */
  public static function io():Array<Float>
  {
    #if (switch && cpp)
    return [for (i in 0...4) untyped __cpp__('nxfp_io_ms({0})', i)];
    #else
    return [0, 0, 0, 0];
    #end
  }

  public static function mainThreadCpu():Float
  {
    #if (switch && cpp)
    return untyped __cpp__('nxfp_thread_cpu_ms()');
    #else
    return -1;
    #end
  }
}

#if (switch && cpp && NX_DEV_TOOLS)
/** Accumulated frame times over a window (2 s, or a whole song). */
private class Window
{
  public var start:Float;
  public var frames:Int = 0;
  public var worst:Float = 0;
  public var slow:Int = 0;
  public var miss:Int = 0;
  public var gcs:Int = 0;
  public var sum:Array<Float> = [0, 0, 0, 0, 0, 0];
  public var max:Array<Float> = [0, 0, 0, 0, 0, 0];
  public var gpuSum:Float = 0;
  public var gpuMax:Float = 0;
  public var gpuCount:Int = 0;
  public var worstParts:Array<Float> = [];
  public var worstGc:Bool = false;
  public var histogram:Array<Int> = [for (_ in 0...101) 0];
  public var zoneSum:Array<Float> = [0, 0, 0];
  public var zoneMax:Array<Float> = [0, 0, 0];

  var idleStart:Array<Float>;
  var cpuStart:Float;
  var ioStart:Array<Float>;

  public function new()
  {
    start = NXFrameProfiler.nowMs();
    idleStart = NXFrameProfiler.cpuOfCores();
    cpuStart = NXFrameProfiler.mainThreadCpu();
    ioStart = NXFrameProfiler.io();
  }

  public function add(frame:Float, upd:Float, drw:Float, ren:Float, oth:Float, swp:Float, gpu:Float, gc:Bool, zones:Array<Float>):Void
  {
    frames++;
    for (z in 0...3)
    {
      zoneSum[z] += zones[z];
      if (zones[z] > zoneMax[z]) zoneMax[z] = zones[z];
    }
    var parts:Array<Float> = [upd, drw, ren, oth, swp, frame];
    for (i in 0...6)
    {
      sum[i] += parts[i];
      if (parts[i] > max[i]) max[i] = parts[i];
    }
    if (gpu >= 0)
    {
      gpuSum += gpu;
      gpuCount++;
      if (gpu > gpuMax) gpuMax = gpu;
    }
    if (frame > worst)
    {
      worst = frame;
      worstParts = parts.concat([gpu]);
      worstGc = gc;
    }
    if (frame > 18.0) slow++;
    if (frame > 34.0) miss++;
    if (gc) gcs++;
    histogram[Std.int(Math.min(100, frame))]++;
  }

  static inline function r(v:Float):Float
  {
    return Math.round(v * 10) / 10;
  }

  function common():String
  {
    var elapsed:Float = NXFrameProfiler.nowMs() - start;
    var idleNow:Array<Float> = NXFrameProfiler.cpuOfCores();
    var cores:Array<String> = [];
    for (c in 0...idleNow.length)
      cores.push('${Math.round(100 - (idleNow[c] - idleStart[c]) / elapsed * 100)}%');
    var cpu:Float = NXFrameProfiler.mainThreadCpu() - cpuStart;
    var n:Int = (frames > 0) ? frames : 1;
    var names:Array<String> = ['upd', 'drw', 'ren', 'oth', 'swp'];
    var parts:String = [for (i in 0...5) '${names[i]} ${r(sum[i] / n)}/${r(max[i])}'].join(' ');
    var gpu:String = (gpuCount > 0) ? 'gpu ${r(gpuSum / gpuCount)}/${r(gpuMax)}' : 'gpu ?';
    var zoneNames:Array<String> = ['sup', 'nts', 'scr'];
    var zoneText:String = 'in upd: ' + [for (z in 0...3) '${zoneNames[z]} ${r(zoneSum[z] / n)}/${r(zoneMax[z])}'].join(' ');
    var worstText:String = (worstParts.length == 7)
      ? 'worst ${r(worst)} = upd ${r(worstParts[0])} drw ${r(worstParts[1])} ren ${r(worstParts[2])} oth ${r(worstParts[3])} swp ${r(worstParts[4])} gpu ${r(worstParts[6])}${worstGc ? " +GC" : ""}'
      : 'worst ${r(worst)}';
    var ioNow:Array<Float> = NXFrameProfiler.io();
    var io:String = 'sd main ${r(ioNow[0] - ioStart[0])} ms ${r(ioNow[1] - ioStart[1])} MB >1ms ${Std.int(ioNow[2] - ioStart[2])}, other ${r(ioNow[3] - ioStart[3])} ms';
    return 'fps ${r(frames / elapsed * 1000)} | n $frames slow>18 $slow miss>34 $miss gc $gcs | $parts $gpu ms (avg/max) | $zoneText | cores0-2 ${cores.join(" ")}'
      + ' | main cpu ${r(cpu / n)} ms/f | $io | $worstText | ${NXClocks.describe()}';
  }

  public function line(label:String):String
  {
    return 'FP [$label] ' + common();
  }

  public function summary(title:String):String
  {
    var p = function(q:Float):Int {
      var target:Int = Std.int(frames * q);
      var acc:Int = 0;
      for (ms in 0...histogram.length)
      {
        acc += histogram[ms];
        if (acc > target) return ms + 1;
      }
      return 101;
    };
    return '$title ' + common() + ' | p50 <${p(0.5)} p95 <${p(0.95)} p99 <${p(0.99)} ms';
  }
}
#end
