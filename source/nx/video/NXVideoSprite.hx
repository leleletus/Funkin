package nx.video;

#if (switch && NX_NATIVE_VIDEO)
import flixel.FlxG;
import flixel.FlxSprite;
import flixel.graphics.FlxGraphic;
import flixel.util.FlxSignal;
import funkin.audio.FunkinSound;
import openfl.display.BitmapData;
import openfl.display3D.textures.RectangleTexture;

/**
 * The parts of hxvlc's video bitmap that scripts use with FunkinVideoSprite: its signals, the picture (null until
 * the video is open), the playback rate, the position and the length.
 */
class NXVideoBitmap
{
  public final onOpening:FlxSignal = new FlxSignal();
  public final onPlaying:FlxSignal = new FlxSignal();
  public final onPaused:FlxSignal = new FlxSignal();
  public final onStopped:FlxSignal = new FlxSignal();
  public final onEndReached:FlxSignal = new FlxSignal();
  public final onFormatSetup:FlxSignal = new FlxSignal();
  public final onEncounteredError:FlxTypedSignal<String->Void> = new FlxTypedSignal<String->Void>();

  public var bitmapData(default, null):Null<BitmapData> = null;

  /**
   * Accepted for compatibility (FunkinVideoSprite follows PlayState's playback rate on PC); videos play at 1x here.
   */
  public var rate:Float = 1.0;

  /**
   * Position in milliseconds.
   */
  public var time(get, never):Int;

  /**
   * Length in milliseconds (0 until the video is open).
   */
  public var length(get, never):Int;

  @:allow(nx.video.NXVideoSprite) var owner:Null<NXVideoSprite> = null;

  public function new() {}

  function get_time():Int
    return owner != null ? Std.int(owner.clock * 1000) : 0;

  function get_length():Int
    return owner != null && owner.isOpen ? Std.int(NXVideoDecoder.duration() * 1000) : 0;

  @:allow(nx.video.NXVideoSprite) function setBitmap(value:Null<BitmapData>):Void
    bitmapData = value;

  public function destroy():Void
  {
    for (signal in [onOpening, onPlaying, onPaused, onStopped, onEndReached, onFormatSetup])
      signal.removeAll();
    onEncounteredError.removeAll();
    bitmapData = null;
    owner = null;
  }
}

/**
 * A video drawn as a normal sprite (any camera, any zIndex, the song keeps running), with the API mods use from
 * the PC version's FunkinVideoSprite (hxvlc's FlxVideoSprite): load(), play(), pause(), resume(), stop() and
 * bitmap.onFormatSetup / onEndReached. The Switch has no hxvlc: frames come from the native decoder (NXVideoDecoder,
 * the one the cutscenes use) as two YUV planes turned into colour by NXYuvShader, and the soundtrack is decoded
 * from the same file.
 *
 * The decoder plays one video at a time: a cutscene (NXVideoPlayer) stops the sprite that is playing, and a sprite
 * does not start while a cutscene plays.
 */
class NXVideoSprite extends FlxSprite
{
  /**
   * The sprite whose video is open in the decoder, if any.
   */
  static var current:Null<NXVideoSprite> = null;

  public var bitmap(default, null):NXVideoBitmap = new NXVideoBitmap();

  /**
   * Restarts the video when it ends instead of finishing (hxvlc's ":input-repeat" option).
   */
  public var loop:Bool = false;

  public var isPlaying(default, null):Bool = false;
  public var isPaused(default, null):Bool = false;

  @:allow(nx.video.NXVideoBitmap) var clock:Float = 0;
  @:allow(nx.video.NXVideoBitmap) var isOpen:Bool = false;

  var videoPath:Null<String> = null;
  var audio:Null<FunkinSound> = null;
  var luma:Null<RectangleTexture> = null;
  var chroma:Null<RectangleTexture> = null;
  var lumaBitmap:Null<BitmapData> = null;
  var chromaBitmap:Null<BitmapData> = null;
  var awaitingFrames:Bool = false;
  var awaitStarted:Float = 0;
  var lastAudioSec:Float = 0;
  var lastWall:Float = 0;
  // The pause menu stops updating the song's sprites but still draws them: the soundtrack waits with the picture.
  var lastUpdate:Float = 0;
  var heldByPause:Bool = false;

  public function new(x:Float = 0, y:Float = 0)
  {
    super(x, y);
    bitmap.owner = this;
    makeGraphic(1, 1, 0x00000000);
  }

  /**
   * Stops the sprite that holds the decoder (a cutscene is about to use it).
   */
  public static function stopActive():Void
  {
    if (current != null) current.stop();
  }

  /**
   * Finds the file of `location` (a path from Paths.videos(), with or without its library prefix): in the enabled
   * mods first, then in the game's own files. hxvlc options are accepted; ":input-repeat=N" (N > 0) loops it.
   */
  public function load(location:String, ?options:Array<String>):Bool
  {
    videoPath = NXVideoFiles.resolve(location);
    loop = false;
    if (options != null) for (option in options)
      if (StringTools.startsWith(option, ':input-repeat') && option != ':input-repeat=0') loop = true;
    if (videoPath == null)
    {
      trace('[NXVideoSprite] No video file for "$location"');
      bitmap.onEncounteredError.dispatch('No video file for "$location"');
      return false;
    }
    return true;
  }

  public function play():Bool
  {
    if (videoPath == null) return false;
    if (isPlaying && isPaused)
    {
      resume();
      return true;
    }
    if (NXVideoPlayer.isCutscenePlaying())
    {
      trace('[NXVideoSprite] A cutscene is playing; "$videoPath" does not start');
      return false;
    }
    if (current != null && current != this) current.stop();
    if (!open()) return false;
    current = this;
    isPlaying = true;
    isPaused = false;
    clock = 0;
    lastAudioSec = 0;
    lastWall = lastUpdate = haxe.Timer.stamp();
    // The soundtrack starts once the decoder has frames ready, so picture and sound begin together.
    awaitingFrames = true;
    awaitStarted = haxe.Timer.stamp();
    bitmap.onOpening.dispatch();
    bitmap.onFormatSetup.dispatch();
    return true;
  }

  public function pause():Void
  {
    if (!isPlaying || isPaused) return;
    isPaused = true;
    if (audio != null && audio.playing) audio.pause();
    bitmap.onPaused.dispatch();
  }

  public function resume():Void
  {
    if (!isPlaying || !isPaused) return;
    isPaused = false;
    lastWall = haxe.Timer.stamp();
    if (audio != null && !awaitingFrames) audio.resume();
    bitmap.onPlaying.dispatch();
  }

  public function togglePaused():Void
  {
    isPaused ? resume() : pause();
  }

  public function stop():Void
  {
    if (!isOpen && !isPlaying) return;
    close();
    bitmap.onStopped.dispatch();
  }

  override public function update(elapsed:Float):Void
  {
    super.update(elapsed);
    lastUpdate = haxe.Timer.stamp();
    if (!isPlaying || isPaused) return;
    if (heldByPause)
    {
      heldByPause = false;
      lastWall = lastUpdate;
      if (audio != null) audio.resume();
    }
    if (awaitingFrames)
    {
      // At most half a second of waiting: a video without frames yet still starts.
      if (NXVideoDecoder.queued() == 0 && haxe.Timer.stamp() - awaitStarted < 0.5) return;
      awaitingFrames = false;
      lastWall = haxe.Timer.stamp();
      if (audio != null) audio.play(true, 0);
      bitmap.onPlaying.dispatch();
    }
    // The soundtrack is the clock; without one (or once it ends) the wall clock carries on.
    var now:Float = haxe.Timer.stamp();
    if (audio != null && audio.playing)
    {
      clock = audio.time / 1000.0;
      lastAudioSec = clock;
      lastWall = now;
    }
    else
      clock = lastAudioSec + (now - lastWall);
    uploadFrame();
    if (NXVideoDecoder.finished() && (audio == null || !audio.playing || clock >= NXVideoDecoder.duration()))
    {
      if (loop)
      {
        NXVideoDecoder.seekStart();
        clock = lastAudioSec = 0;
        lastWall = now;
        if (audio != null) audio.play(true, 0);
        return;
      }
      close();
      bitmap.onEndReached.dispatch();
    }
  }

  override public function draw():Void
  {
    // Drawn but no longer updated (a substate such as the pause menu froze the state): hold the soundtrack too.
    if (isPlaying && !isPaused && !heldByPause && !awaitingFrames && haxe.Timer.stamp() - lastUpdate > 0.15)
    {
      heldByPause = true;
      if (audio != null && audio.playing) audio.pause();
    }
    super.draw();
  }

  override public function destroy():Void
  {
    close();
    if (bitmap != null) bitmap.destroy();
    super.destroy();
  }

  function open():Bool
  {
    var error:String = NXVideoDecoder.open(videoPath, nx.NXDevTools.videoSimd());
    if (error != '')
    {
      trace('[NXVideoSprite] Cannot open "$videoPath": $error');
      bitmap.onEncounteredError.dispatch(error);
      return false;
    }
    isOpen = true;
    var width:Int = NXVideoDecoder.width();
    var height:Int = NXVideoDecoder.height();
    try
    {
      var context = FlxG.stage.context3D;
      // Like NXVideoPlayer: luma and chroma packed in BGRA textures, black until the first frame (16 / 128).
      luma = context.createRectangleTexture(Std.int(width / 4), height, openfl.display3D.Context3DTextureFormat.BGRA, false);
      chroma = context.createRectangleTexture(Std.int(width / 8), height, openfl.display3D.Context3DTextureFormat.BGRA, false);
      var black = new lime.utils.UInt8Array(width * height);
      for (i in 0...black.length)
        black[i] = 16;
      luma.uploadFromTypedArray(black);
      var grey = new lime.utils.UInt8Array(Std.int(width * height / 2));
      for (i in 0...grey.length)
        grey[i] = 128;
      chroma.uploadFromTypedArray(grey);
      lumaBitmap = BitmapData.fromTexture(luma);
      chromaBitmap = BitmapData.fromTexture(chroma);
      var graphic = FlxGraphic.fromBitmapData(lumaBitmap, false, null, false);
      graphic.persist = false;
      graphic.destroyOnNoUse = false;

      var shader = new NXYuvShader();
      shader.uvTex.input = chromaBitmap;
      shader.uvTex.filter = openfl.display3D.Context3DTextureFilter.NEAREST;
      shader.videoSize.value = [width, height];
      @:privateAccess shader.swapRB.value = [openfl.display3D.textures.TextureBase.__supportsBGRA == true ? 1.0 : 0.0];

      loadGraphic(graphic);
      // The packed texture is a quarter as wide as the picture: shown at the video's own size.
      setGraphicSize(width, height);
      updateHitbox();
      this.shader = shader;
      bitmap.setBitmap(lumaBitmap);
    }
    catch (e:Dynamic)
    {
      trace('[NXVideoSprite] Video setup failed for "$videoPath": $e');
      release();
      return false;
    }
    try
    {
      var buffer:Null<lime.media.AudioBuffer> = NXVideoDecoder.decodeAudio(videoPath);
      if (buffer != null)
      {
        audio = FunkinSound.load(openfl.media.Sound.fromAudioBuffer(buffer), 1.0, false, false, false, false, null, null, true);
        if (audio != null) FlxG.sound.list.add(audio);
      }
    }
    catch (e:Dynamic)
    {
      trace('[NXVideoSprite] Soundtrack of "$videoPath" failed: $e');
    }
    trace('[NXVideoSprite] Playing $videoPath (${width}x$height, ${Math.round(NXVideoDecoder.fps() * 100) / 100} fps, audio: ${audio != null})');
    return true;
  }

  function uploadFrame():Void
  {
    if (!isOpen || luma == null || chroma == null || !NXVideoDecoder.acquire(clock)) return;
    var context = FlxG.stage.context3D;
    @:privateAccess
    {
      context.__bindGLTexture2D(luma.__textureID);
      NXVideoDecoder.upload(0, luma.__format);
      context.__bindGLTexture2D(chroma.__textureID);
      NXVideoDecoder.upload(1, chroma.__format);
      context.__bindGLTexture2D(null);
    }
    dirty = true;
  }

  function close():Void
  {
    isPlaying = false;
    isPaused = false;
    awaitingFrames = false;
    heldByPause = false;
    if (audio != null)
    {
      audio.stop();
      FlxG.sound.list.remove(audio, true);
      audio.destroy();
      audio = null;
    }
    release();
  }

  function release():Void
  {
    if (isOpen) NXVideoDecoder.close();
    isOpen = false;
    if (current == this) current = null;
    if (bitmap != null) bitmap.setBitmap(null);
    if (chromaBitmap != null) chromaBitmap.dispose();
    chromaBitmap = null;
    if (chroma != null) chroma.dispose();
    chroma = null;
    if (lumaBitmap != null) lumaBitmap.dispose();
    lumaBitmap = null;
    if (luma != null) luma.dispose();
    luma = null;
  }
}
#end
