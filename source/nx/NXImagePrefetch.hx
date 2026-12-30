package nx;

#if switch
import flixel.FlxG;
import flixel.util.FlxTimer;
import funkin.Paths;
import lime.graphics.ImageBuffer;
import openfl.utils.Assets;

/**
 * Decodes the images of Freeplay ahead of time, on core 2, while the main menu or the results are on screen (INC-75).
 *
 * Entering Freeplay decodes all its PNGs on the main thread in one frame (47 % of a freeze of several seconds on
 * Switch 1), and they cannot stay in memory during a song. NXImageDecode.loadFile takes the pixels from here when they
 * are ready and decodes as always when they are not, so a miss costs nothing. Every entry records which files it
 * decoded; the next one prefetches exactly those (the first uses SEEDS). Leftovers are dropped after entering.
 *
 * All the state is touched with NXImageDecode's mutex held (take, store) or is only used by the main thread.
 */
@:cppFileCode("#include <switch.h>")
class NXImagePrefetch
{
  /** Test builds: `freeplay_prefetch=false` in nx_devtools.cfg, to compare. */
  public static var enabled:Bool = true;

  /** Never keep more decoded pixels than this. */
  static final MAX_BYTES:Int = 96 * 1024 * 1024;

  /** After this long in Freeplay, whatever was not used is dropped. */
  static final ENTRY_SECONDS:Float = 3;

  /** For the first entry: what Freeplay decodes with Boyfriend, the biggest first. */
  static final SEEDS:Array<String> = [
    'digital_numbers', 'freeplay/freeplay-boyfriend/spritemap1', 'freeplay/freeplayCapsule/capsule/freeplayCapsule', 'freeplay/freeplayBGweek1-bf', 'freeplay/beatglow',
    'freeplay/cardGlow', 'freeplay/confirmGlow', 'freeplay/confirmGlow2', 'freeplay/pinkBack', 'freeplay/rankVignette', 'freeplay/glowingText',
    'freeplay/backing-text-yeah/spritemap1', 'freeplay/albumRoll/freeplayAlbum/spritemap1', 'freeplay/freeplayFlame', 'freeplay/freeplayStars/spritemap1',
    'freeplay/albumRoll/volume1-text', 'freeplay/miniArrow', 'freeplay/sortedLetters/spritemap1', 'freeplay/seperator', 'freeplay/freeplaySelector/freeplaySelector',
    'freeplay/freeplayeasy', 'freeplay/freeplaynormal', 'freeplay/freeplayhard', 'freeplay/freeplayerect', 'freeplay/freeplaynightmare', 'freeplay/dotPulse',
    'freeplay/highscore', 'freeplay/clearBox', 'freeplay/freeplayCapsule/bpmtext', 'freeplay/freeplayCapsule/difficultytext', 'freeplay/freeplayCapsule/new',
    'freeplay/freeplayCapsule/bignumbers', 'freeplay/freeplayCapsule/smallnumbers', 'freeplay/rankbadges', 'freeplay/sparkle', 'freeplay/favHeart',
    'freeplay/icons/gfpixel', 'freeplay/icons/dadpixel', 'freeplay/icons/spookypixel', 'freeplay/icons/monsterpixel', 'freeplay/icons/picopixel',
    'freeplay/icons/mompixel', 'freeplay/icons/parents-christmaspixel', 'freeplay/icons/senpaipixel', 'freeplay/icons/spiritpixel', 'freeplay/icons/tankmanpixel',
    'freeplay/icons/darnellpixel', 'freeplay/icons/sserafim-kazuhapixel'
  ];

  /** Files each kind of entry decoded last time. The one after a song also builds the main menu. */
  static var learned:Map<String, Array<String>> = [];

  static var ready:Map<String, ImageBuffer> = [];
  static var readyBytes:Int = 0;
  static var queue:Array<String> = [];
  static var working:Bool = false;

  static var recording:Null<Array<String>> = null;
  static var from:String = 'menu';
  static var hits:Int = 0;
  static var misses:Int = 0;

  /** Call when a screen that usually leads to Freeplay appears; `delay` lets that screen finish loading. */
  public static function prepare(screen:String, delay:Float):Void
  {
    from = screen;
    if (!enabled) return;
    new FlxTimer().start(delay, _ -> if (from == screen && recording == null) start(screen));
  }

  static function start(screen:String):Void
  {
    var files:Null<Array<String>> = learned.get(screen);
    if (files == null)
    {
      files = [];
      for (seed in SEEDS)
      {
        var path:Null<String> = Assets.getPath(Paths.image(seed));
        if (path != null) files.push(path);
      }
    }
    NXImageDecode.locked(() -> {
      queue = [for (file in files) if (!ready.exists(file)) file];
      if (working || queue.length == 0) return;
      working = true;
      sys.thread.Thread.create(work);
    });
  }

  static function work():Void
  {
    // Below the priority of the audio and video threads, away from the main thread's core.
    untyped __cpp__('svcSetThreadCoreMask(CUR_THREAD_HANDLE, 2, 1u << 2)');
    untyped __cpp__('svcSetThreadPriority(CUR_THREAD_HANDLE, 0x3B)');
    var more:Bool = true;
    while (more)
    {
      NXImageDecode.locked(() -> {
        var path:Null<String> = queue.shift();
        if (path == null || readyBytes >= MAX_BYTES)
        {
          queue = [];
          working = more = false;
          return;
        }
        try
        {
          var buffer:Null<ImageBuffer> = NXImageDecode.decodeFileLocked(path);
          if (buffer == null || buffer.data == null) return;
          ready.set(path, buffer);
          readyBytes += buffer.data.length;
        }
        catch (e:Dynamic) {} // The main thread will try it again and report it as always.
      });
      Sys.sleep(0.002); // Lets the main thread take the mutex between two images.
    }
  }

  /** The decoded pixels of `path`, once, or null. Call with NXImageDecode's mutex held. */
  public static function take(path:String):Null<ImageBuffer>
  {
    if (recording != null && !recording.contains(path)) recording.push(path);
    queue.remove(path);
    var buffer:Null<ImageBuffer> = ready.get(path);
    if (buffer == null)
    {
      if (recording != null) misses++;
      return null;
    }
    ready.remove(path);
    readyBytes -= buffer.data.length;
    hits++;
    return buffer;
  }

  /** True while Freeplay is being built. */
  public static inline function entering():Bool
    return recording != null;

  /** Freeplay starts being built. */
  public static function onFreeplayEnter():Void
  {
    if (!enabled) return;
    var screen:String = from;
    var list:Array<String> = [];
    hits = misses = 0;
    recording = list;
    var start:Float = Sys.time();
    // Not an FlxTimer: they are all cancelled by the state switch in the middle of this.
    var check:Void->Void = null;
    check = () -> {
      if (Sys.time() - start < ENTRY_SECONDS) return;
      FlxG.signals.postUpdate.remove(check);
      if (recording != list) return;
      recording = null;
      if (list.length > 0) learned.set(screen, list);
      NXDeepTrace.writeEntry('MEMORY', '[PREFETCH] Freeplay from $screen: $hits images ready, $misses decoded on entry');
      drop();
    };
    FlxG.signals.postUpdate.add(check);
  }

  /** Frees what was not used (also before a song loads: it needs the memory). */
  public static function drop():Void
  {
    NXImageDecode.locked(() -> {
      queue = [];
      ready.clear();
      readyBytes = 0;
    });
  }
}
#end
