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
      if (song != null && song.frames > 0) log(song.summary('SUMMARY $songLabel'));
      song = (songKey != '') ? new Window() : null;
      songLabel = songKey;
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
