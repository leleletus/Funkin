package nx;

#if switch
import lime.utils.Bytes;
import sys.thread.Mutex;

/**
 * Keeps the small text files Freeplay reads while it opens (shaders, atlas XMLs, JSON) in memory (INC-76).
 *
 * Opening a file on the SD card takes 3-4 ms on Switch 1 even when it is tiny, and Freeplay opens 110 in one frame:
 * each song's capsule reads gaussianBlur.frag and grayscale.frag again. Only base game files read during the entry
 * (NXImagePrefetch.entering) are kept; the ones of a mod go through Polymod, never through here. Used by
 * nx.macro.NXLibraryPatches.smallFiles.
 */
class NXSmallFiles
{
  /** Test builds: `small_files=false` in nx_devtools.cfg, to compare. */
  public static var enabled:Bool = true;

  static inline final MAX_FILE:Int = 256 * 1024;
  static inline final MAX_TOTAL:Int = 4 * 1024 * 1024;

  static final EXTENSIONS:Array<String> = ['frag', 'vert', 'xml', 'json'];

  static final mutex:Mutex = new Mutex();
  static final files:Map<String, Bytes> = [];
  static var total:Int = 0;

  /** The contents of `path`, as lime.utils.Bytes.fromFile. */
  public static function read(path:String):Bytes
  {
    if (!enabled || path == null || !EXTENSIONS.contains(haxe.io.Path.extension(path))) return Bytes.fromFile(path);
    mutex.acquire();
    var bytes:Null<Bytes> = files.get(path);
    mutex.release();
    if (bytes != null) return bytes;
    bytes = Bytes.fromFile(path);
    if (bytes != null && bytes.length <= MAX_FILE && NXImagePrefetch.entering())
    {
      mutex.acquire();
      if (!files.exists(path) && total + bytes.length <= MAX_TOTAL)
      {
        files.set(path, bytes);
        total += bytes.length;
      }
      mutex.release();
    }
    return bytes;
  }
}
#end
