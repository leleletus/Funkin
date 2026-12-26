package nx;

/**
 * How frames are paced on Switch (performance work; measured with nx.NXFrameProfiler).
 *
 * The game asks lime for vsync off (project.hxp), so lime sets a swap interval of 0 and paces frames only with its own
 * 60 Hz timer, which counts whole milliseconds (SDL_GetTicks: 16, 17, 17...). The display refreshes at a steady 60 Hz,
 * so frames are not aligned with the refresh: some are shown twice and others never.
 *
 *   timer  as the official game: swap interval 0, lime's 60 Hz timer (the default)
 *   vsync  swap interval 1 (the swap waits for the refresh) and lime's timer out of the way (240 Hz cap)
 *   both   swap interval 1 and lime's 60 Hz timer
 *
 * Test builds choose with nx_devtools.cfg frame_pacing=timer|vsync|both.
 */
#if (switch && cpp)
@:cppFileCode('
extern "C" int SDL_GL_SetSwapInterval(int interval);
extern "C" int SDL_GL_GetSwapInterval(void);
')
#end
class NXFramePacing
{
  public static var mode(default, null):String = 'timer';

  static inline final UNCAPPED_RATE:Int = 240;

  public static function setMode(value:String):Void
  {
    mode = ['vsync', 'both'].contains(value) ? value : 'timer';
  }

  /** Applies the mode; again after each state switch, since flixel sets the stage frame rate when it changes it. */
  public static function apply():Void
  {
    #if (switch && cpp)
    if (mode == 'timer') return;
    var interval:Int = untyped __cpp__('SDL_GL_SetSwapInterval(1)');
    applyRate();
    flixel.FlxG.signals.postStateSwitch.add(applyRate);
    NXDeepTrace.writeEntry('PACING', 'frame_pacing=$mode: swap interval 1 (result $interval, now ${untyped __cpp__('SDL_GL_GetSwapInterval()')}), stage frame rate ${openfl.Lib.current.stage.frameRate}');
    #end
  }

  static function applyRate():Void
  {
    if (mode == 'vsync') openfl.Lib.current.stage.frameRate = UNCAPPED_RATE;
  }
}
