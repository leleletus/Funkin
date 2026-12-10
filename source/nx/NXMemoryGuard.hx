package nx;

#if switch
import flixel.FlxG;
import flixel.text.FlxText;
import flixel.util.FlxColor;
import funkin.Paths;
import funkin.play.PlayState;
import funkin.play.PlayStatePlaylist;
import funkin.ui.MusicBeatState;
import funkin.ui.freeplay.FreeplayState;
import funkin.ui.story.StoryMenuState;

/**
 * Stops a song that would not fit in the Switch's memory before it crashes the game (INC-69).
 *
 * Right after a song is built and its textures are uploaded (NXTextureMemory's pass at postStateSwitch, before the first
 * gameplay frame), the heap in use is compared with the console's: the official songs stay at or below ~59 % (MEMORY_BUDGET,
 * every week with the console heap), a mod stage that leaves 80 % or more in use has no room for the textures, sounds and
 * GC growth that come during the song (vs-sonicexe's Triple Trouble: 83 % here, then the game closed). A GL_OUT_OF_MEMORY
 * during the load means a texture already failed. Either way the song is not started: NXMemoryWarningState explains why and
 * what to do, and goes back to Freeplay or Story Mode.
 */
class NXMemoryGuard
{
  /**
   * Share of the heap that may be in use after loading a song.
   */
  public static inline final LIMIT:Float = 0.80;

  static var oomAtLoadStart:Int = 0;

  /**
   * Heap in use after loading the last song, in percent (FULL_GAME reports it per chart).
   */
  public static var lastUsedPercent(default, null):Float = 0.0;

  /**
   * NXTextureMemory.onPreStateCreate, when a PlayState is about to be built.
   */
  public static function onSongLoadStart():Void
  {
    oomAtLoadStart = NXTextureUpload.outOfMemory;
  }

  /**
   * NXTextureMemory.onPostStateSwitch, after the upload pass of a PlayState.
   * @return true if the song was stopped.
   */
  public static function checkAfterLoad():Bool
  {
    var ps:Null<PlayState> = PlayState.instance;
    if (ps == null) return false;
    var total:Float = NXPerformance.getHeapTotalMB();
    if (total <= 0) return false;
    var used:Float = NXPerformance.getNativeHeapUsed();
    var gpuFailed:Bool = NXTextureUpload.outOfMemory > oomAtLoadStart;
    var song:String = ps.currentSong?.songName ?? ps.currentSong?.id ?? 'This song';
    lastUsedPercent = used / total * 100.0;
    var over:Bool = used >= total * LIMIT || gpuFailed;
    #if NX_DEV_TOOLS
    // Every song: the margin data behind LIMIT.
    NXDeepTrace.writeEntry('MEMORY', '[NXMemoryGuard] "$song" after loading: ${Math.round(used)} of ${Math.round(total)} MB in use'
      + ' (${Math.round(used / total * 1000) / 10} %, limit ${Math.round(LIMIT * 100)} %), GL_OUT_OF_MEMORY during the load: $gpuFailed'
      + (over ? ' -> STOPPED | ${NXPerformance.describeHeap()}' : ''));
    #end
    // Automated runs only log it: they check memory themselves and must not leave the song.
    if (!over || NXAutoTest.isActive()) return false;

    var storyMode:Bool = PlayStatePlaylist.isStoryMode;
    if (storyMode) PlayStatePlaylist.reset();
    ps.persistentDraw = false;
    ps.persistentUpdate = false;
    ps.visible = false;
    FlxG.switchState(() -> new NXMemoryWarningState(song, used, total, gpuFailed, storyMode));
    return true;
  }
}

/**
 * Explains why a song was not started (NXMemoryGuard) and returns to the menu it came from.
 */
class NXMemoryWarningState extends MusicBeatState
{
  final song:String;
  final usedMb:Float;
  final totalMb:Float;
  final gpuFailed:Bool;
  final storyMode:Bool;
  var leaving:Bool = false;

  public function new(song:String, usedMb:Float, totalMb:Float, gpuFailed:Bool, storyMode:Bool)
  {
    super();
    this.song = song;
    this.usedMb = usedMb;
    this.totalMb = totalMb;
    this.gpuFailed = gpuFailed;
    this.storyMode = storyMode;
  }

  override public function create():Void
  {
    super.create();
    bgColor = FlxColor.BLACK;
    var title = new FlxText(80, 120, FlxG.width - 160, 'Not enough memory for "$song"', 40);
    title.setFormat(Paths.font('vcr.ttf'), 40, FlxColor.YELLOW, CENTER);
    add(title);
    var reason:String = gpuFailed ? 'Its textures did not fit in the Switch\'s memory while loading.' : 'After loading it, ${Math.round(usedMb)} of the Switch\'s ${Math.round(totalMb)} MB were in use, too much to play it safely.';
    var body = new FlxText(80, 240, FlxG.width - 160, reason
      + '\n\nThe song was not started so the game would not close.'
      + '\n\nIf it comes from a mod, convert the mod\'s textures to ASTC on a PC (they take 4 times less memory):'
      + '\npython3 tools/nx-tools/convert_mod_textures.py <mod folder>'
      + '\nSee "Mods" in the README of the Switch port.', 24);
    body.setFormat(Paths.font('vcr.ttf'), 24, FlxColor.WHITE, CENTER);
    add(body);
    var prompt = new FlxText(80, FlxG.height - 90, FlxG.width - 160, 'Press A to go back', 28);
    prompt.setFormat(Paths.font('vcr.ttf'), 28, FlxColor.WHITE, CENTER);
    add(prompt);
  }

  override public function update(elapsed:Float):Void
  {
    super.update(elapsed);
    if (leaving || !(controls.ACCEPT || controls.BACK)) return;
    leaving = true;
    if (storyMode) FlxG.switchState(() -> new StoryMenuState(null));
    else FlxG.switchState(() -> FreeplayState.build(null));
  }
}
#end
