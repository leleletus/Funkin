package nx;

#if switch
import polymod.fs.PolymodFileSystem.IFileSystem;

/**
 * Remembers which mods have a `_merge` or `_append` folder (INC-76).
 *
 * Polymod asks, for every text file the game reads (each sparrow XML, each JSON) and for every loaded mod, whether
 * `<mod>/_merge/<file>` and `<mod>/_append/<file>` exist, without keeping the answer. A missing path makes its
 * case-insensitive search walk up the folders and list the mod's one, all on the SD card: with one mod installed,
 * opening Freeplay spent 0.7 s of 3 s there on Switch 1. A mod without the folder cannot have the file, so that is
 * asked once per mod. Forgotten when Polymod loads its mods again (nx.macro.NXLibraryPatches.modTextFolders).
 */
class NXModTextFolders
{
  /** Test builds: `mod_text_folders=false` in nx_devtools.cfg, to compare. */
  public static var enabled:Bool = true;

  static var known:Map<String, Bool> = [];

  /** @param folder `PolymodConfig.mergeFolder` or `appendFolder`; `path` is the file inside that folder of `mod`. */
  public static function exists(files:IFileSystem, path:String, mod:String, folder:String):Bool
  {
    if (!enabled) return files.exists(path);
    var folderPath:String = polymod.util.Util.pathJoin(mod, folder);
    var has:Null<Bool> = known.get(folderPath);
    if (has == null)
    {
      has = files.exists(folderPath);
      known.set(folderPath, has);
    }
    return has && files.exists(path);
  }

  public static function clear():Void
  {
    known = [];
  }
}
#end
