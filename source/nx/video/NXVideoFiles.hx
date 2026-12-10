package nx.video;

#if switch
/**
 * Where a video's file is on the Switch, for the native decoder (which reads files, not OpenFL assets): mods first,
 * like Polymod (the last enabled mod wins), then the game's own videos.
 */
class NXVideoFiles
{
  static final EXTENSIONS:Array<String> = ['.mp4', '.webm', '.mkv'];

  /**
   * `location` is a path from Paths.videos() ("videos:assets/videos/videos/name.mp4" and the like) or a bare name.
   */
  public static function resolve(location:String):Null<String>
  {
    if (location == null || location.length == 0) return null;
    var colon:Int = location.indexOf(':');
    // A library prefix ("videos:"), but not a device ("sdmc:/", "romfs:/").
    if (colon > 0 && location.charAt(colon + 1) != '/') location = location.substr(colon + 1);
    if (sys.FileSystem.exists(location) && !sys.FileSystem.isDirectory(location)) return location;
    var relative:String = StringTools.startsWith(location, 'assets/') ? location.substr('assets/'.length) : location;
    var name:String = haxe.io.Path.withoutDirectory(haxe.io.Path.withoutExtension(relative));
    var candidates:Array<String> = [relative];
    for (ext in EXTENSIONS)
      for (dir in ['videos/videos/', 'videos/'])
        candidates.push(dir + name + ext);

    var mods:String = nx.NXMain.getSafeAppSubPath('mods');
    var ids:Array<String> = funkin.modding.PolymodHandler.loadedModIds;
    var i:Int = ids.length;
    while (i-- > 0)
      for (candidate in candidates)
      {
        var path:String = '$mods/${ids[i]}/$candidate';
        if (sys.FileSystem.exists(path)) return path;
      }
    for (candidate in candidates)
    {
      var path:String = nx.NXAssetRoot.path('assets/' + candidate);
      if (sys.FileSystem.exists(path)) return path;
    }
    return null;
  }

  /**
   * A mod's own video called `name` (the story cutscenes a mod adds), or null.
   */
  public static function modVideo(name:String):Null<String>
  {
    var mods:String = nx.NXMain.getSafeAppSubPath('mods');
    var ids:Array<String> = funkin.modding.PolymodHandler.loadedModIds;
    var i:Int = ids.length;
    while (i-- > 0)
      for (ext in EXTENSIONS)
        for (dir in ['videos/videos/', 'videos/'])
        {
          var path:String = '$mods/${ids[i]}/$dir$name$ext';
          if (sys.FileSystem.exists(path)) return path;
        }
    return null;
  }
}
#end
