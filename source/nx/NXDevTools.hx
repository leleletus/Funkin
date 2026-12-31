package nx;

/**
 * Test-only tools of the Switch port (botplay and automated tests).
 *
 * Compiled in only when building with `-DNX_DEV_TOOLS` (test builds). A build without it (public release) ignores
 * `autotest.cfg` and every option below except the two of botplay, which are off unless `nx_devtools.cfg` turns them on:
 * without that file R3 does nothing. A song or week in which the bot hit a note is never saved (PlayState.endSong).
 *
 * The options come from `nx_devtools.cfg` next to the .nro (copied by
 * tools/nx-tools/deploy_switch.sh from tools/nx-tools/nx_devtools.cfg on every deploy):
 *
 *   botplay_toggle=true   # R3 (right stick click) toggles botplay during a song
 *   botplay_start=false   # songs start with botplay already on
 *   heap_cap_mb=0         # 0 = off; e.g. 3110 caps the heap to emulate the console in Citron (INC49_REPRO)
 *   single_copy_decode=true  # false = lime's stock double-copy PNG decode, for A/B memory runs (INC-49)
 *   ordered_release=true     # false = Build 25 post-switch texture release (hash order, copies parked), A/B (INC-49)
 *   banded_upload=true       # false = OpenFL's single glTexImage2D (Mesa stages the whole image), A/B (INC-49)
 *   audio_thread_priority=high  # default = SDL's own audio thread priority (0x3B), A/B (INC-54)
 *   video_backend=sheets     # ffmpeg = cutscenes from the video files with NXVideoDecoder (Step 3), sheets as fallback
 *   video_simd=true          # false = FFmpeg without NEON (Citron: its dynarmic lacks an instruction HEVC uses)
 *   combo_lr=MEMORY_BUDGET_X3   # run started by holding L+R for 3 s (empty or off = nothing)
 *   combo_zlzr=PLAYTHROUGH      # run started by holding ZL+ZR for 3 s (empty or off = nothing)
 *
 * Automated tests (NXAutoTest) always run with botplay on. The botplay state is never saved, so a
 * save made with a test build cannot carry it into a release build.
 */
class NXDevTools
{
  static var loaded:Bool = false;
  static var cfgBotplayToggle:Bool = #if NX_DEV_TOOLS true #else false #end;
  static var cfgBotplayStart:Bool = false;
  static var botplayOverride:Null<Bool> = null;

  /** The `key=value` lines of nx_devtools.cfg, in lower case; null when there is no file. */
  static function readOptions():Null<Map<String, String>>
  {
    #if sys
    try
    {
      var path:String = #if switch NXMain.getSafeAppSubPath('nx_devtools.cfg') #else 'nx_devtools.cfg' #end;
      if (!sys.FileSystem.exists(path)) return null;
      var options:Map<String, String> = [];
      for (rawLine in sys.io.File.getContent(path).split('\n'))
      {
        var line:String = StringTools.trim(rawLine.split('#')[0]);
        var eq:Int = line.indexOf('=');
        if (eq > 0) options.set(StringTools.trim(line.substr(0, eq)).toLowerCase(), StringTools.trim(line.substr(eq + 1)).toLowerCase());
      }
      return options;
    }
    catch (e:Dynamic) {}
    #end
    return null;
  }

  static function isTrue(raw:Null<String>):Bool
  {
    return ['1', 'true', 'yes', 'on'].contains(raw);
  }

  public static function setBotplay(value:Bool):Void
  {
    botplayOverride = value;
  }

  #if NX_DEV_TOOLS
  static var cfgHeapCapMb:Int = 0;
  static var cfgComboLR:String = '';
  static var cfgComboZLZR:String = '';
  static var cfgAudioThreadHigh:Bool = true;
  // The asset-less build has no converted sheets: the official video files are its only cutscenes.
  static var cfgVideoBackend:String = #if NX_SD_ASSETS 'ffmpeg' #else 'sheets' #end;
  static var cfgVideoSimd:Bool = true;
  // hxcpp keeps free GC memory equal to this share of the memory in use (its default, 100, doubles the GC heap); 0 = default.
  static var cfgGcFreePercent:Int = 0;
  static var cfgFrameProfiler:Bool = false;

  /**
   * Reads nx_devtools.cfg once (missing file = defaults) and logs the active options.
   */
  public static function init():Void
  {
    if (loaded) return;
    loaded = true;
    var options = readOptions();
    var source:String = (options == null) ? 'defaults (no readable nx_devtools.cfg)' : 'nx_devtools.cfg';
    if (options != null)
    {
      for (key => raw in options)
      {
        var value:Bool = isTrue(raw);
        switch (key)
        {
          case 'botplay_toggle':
            cfgBotplayToggle = value;
          case 'botplay_start':
            cfgBotplayStart = value;
          case 'heap_cap_mb':
            var mb:Null<Int> = Std.parseInt(raw);
            cfgHeapCapMb = (mb != null && mb > 0) ? mb : 0;
          case 'single_copy_decode':
            NXImageDecode.enabled = value;
          case 'ordered_release':
            NXTextureMemory.orderedRelease = value;
          case 'banded_upload':
            NXTextureUpload.enabled = value;
          case 'combo_lr':
            cfgComboLR = comboValue(raw);
          case 'combo_zlzr':
            cfgComboZLZR = comboValue(raw);
          case 'audio_thread_priority':
            cfgAudioThreadHigh = (raw != 'default');
          case 'video_backend':
            cfgVideoBackend = (raw == 'ffmpeg') ? 'ffmpeg' : 'sheets';
          case 'video_simd':
            cfgVideoSimd = value;
          case 'group_vocals_miss_mute':
            funkin.play.PlayState.groupVocalsMissMute = value;
          case 'vocal_align':
            NXVocalSync.enabled = value;
          case 'freeplay_prefetch':
            NXImagePrefetch.enabled = value;
          case 'mod_text_folders':
            NXModTextFolders.enabled = value;
          case 'text_shapes':
            NXTextShapes.enabled = value;
          case 'small_files':
            NXSmallFiles.enabled = value;
          case 'frame_profiler':
            cfgFrameProfiler = value;
          #if switch
          case 'touch_controls':
            // force: the touch mode on, and also on the TV (the emulator).
            nx.controls.NXTouch.force = raw == 'force';
          #end
          case 'frame_pacing':
            NXFramePacing.setMode(raw);
          case 'gc_free_space_percent':
            var percent:Null<Int> = Std.parseInt(raw);
            cfgGcFreePercent = (percent != null && percent > 0) ? percent : 0;
          default:
        }
      }
    }
    #if switch
    NXAudioDriver.setHighThreadPriority(cfgAudioThreadHigh);
    #end
    // nx.NXFrameProfiler hooks flixel's signals, which exist once the game has been created.
    if (cfgFrameProfiler) haxe.Timer.delay(NXFrameProfiler.enable, 1000);
    // After InitState, which sets the frame rate.
    haxe.Timer.delay(NXFramePacing.apply, 1500);
    #if cpp
    if (cfgGcFreePercent > 0) untyped __global__.__hxcpp_set_target_free_space_percentage(cfgGcFreePercent);
    #end
    NXDeepTrace.writeEntry('DEVTOOLS', 'Test build: botplay_toggle=$cfgBotplayToggle botplay_start=$cfgBotplayStart heap_cap_mb=$cfgHeapCapMb single_copy_decode=${NXImageDecode.enabled} ordered_release=${NXTextureMemory.orderedRelease} banded_upload=${NXTextureUpload.enabled} combo_lr=${cfgComboLR == "" ? "off" : cfgComboLR} combo_zlzr=${cfgComboZLZR == "" ? "off" : cfgComboZLZR} audio_thread_priority=${cfgAudioThreadHigh ? "high" : "default"} video_backend=$cfgVideoBackend video_simd=$cfgVideoSimd gc_free_space_percent=${cfgGcFreePercent == 0 ? "default" : Std.string(cfgGcFreePercent)} frame_profiler=$cfgFrameProfiler frame_pacing=${NXFramePacing.mode} from $source');
    #if switch
    NXDeepTrace.writeEntry('MEMORY', '[HEAP] boot: ${NXPerformance.describeHeapBounds()} | ${NXPerformance.describeHeap()}');
    // Citron's heap is ~98 MB larger than the console's: heap_cap_mb lets long-session tests run with the console's ceiling.
    if (cfgHeapCapMb > 0) NXDeepTrace.writeEntry('MEMORY', '[HEAP] ${NXPerformance.capHeap(cfgHeapCapMb)}');
    #end
  }

  static function comboValue(raw:String):String
  {
    return (raw == '' || raw == 'off' || raw == 'false' || raw == 'none') ? '' : raw.toUpperCase();
  }

  /**
   * Run that a held button combo starts on the console ('lr' or 'zlzr'), as set in nx_devtools.cfg; '' = none.
   */
  public static function comboScenario(combo:String):String
  {
    init();
    return (combo == 'lr') ? cfgComboLR : cfgComboZLZR;
  }

  /**
   * How cutscenes are played: 'ffmpeg' (video files, NXVideoDecoder) or 'sheets'.
   */
  public static function videoBackend():String
  {
    init();
    return cfgVideoBackend;
  }

  public static function videoSimd():Bool
  {
    init();
    return cfgVideoSimd;
  }

  /**
   * Whether the R3 botplay shortcut works in songs.
   */
  public static function botplayToggleAllowed():Bool
  {
    init();
    return cfgBotplayToggle || NXAutoTest.isActive();
  }

  /**
   * Current botplay state (cfg start value, forced on during automated tests, or the last R3 toggle).
   */
  public static function isBotplayOn():Bool
  {
    init();
    if (NXAutoTest.isActive()) return !NXHumanPlayer.isOn() #if switch && !NXTouchTest.isOn() #end;
    if (botplayOverride != null) return botplayOverride;
    return cfgBotplayStart || NXAutoTest.isActive();
  }

  /**
   * Whether autotest.cfg may start an automated test.
   */
  public static inline function autotestsAllowed():Bool
    return true;
  #else
  public static function init():Void
  {
    if (loaded) return;
    loaded = true;
    var options = readOptions();
    if (options == null) return;
    cfgBotplayToggle = isTrue(options.get('botplay_toggle'));
    cfgBotplayStart = isTrue(options.get('botplay_start'));
  }

  public static function botplayToggleAllowed():Bool
  {
    init();
    return cfgBotplayToggle;
  }

  public static inline function videoBackend():String
    return #if NX_NATIVE_VIDEO 'ffmpeg' #else 'sheets' #end;

  public static inline function videoSimd():Bool
    return true;

  public static function isBotplayOn():Bool
  {
    init();
    return botplayOverride ?? cfgBotplayStart;
  }

  public static inline function autotestsAllowed():Bool
    return false;
  #end
}
