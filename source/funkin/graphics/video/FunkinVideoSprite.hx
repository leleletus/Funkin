package funkin.graphics.video;

#if hxvlc
import funkin.play.PlayState;
import hxvlc.flixel.FlxVideoSprite;

/**
 * Not to be confused with FlxVideo, this is a hxvlc based video class.
 */
@:nullSafety
class FunkinVideoSprite extends FlxVideoSprite
{
  public function new(x:Float = 0, y:Float = 0)
  {
    super(x, y);

    if (bitmap != null)
    {
      bitmap.onOpening.add(function():Void
      {
        if (bitmap != null)
        {
          if (PlayState.instance != null)
          {
            bitmap.rate = PlayState.instance.playbackRate;
          }
        }
      });
    }
  }
}
#elseif (switch && NX_NATIVE_VIDEO)
/**
 * The Switch has no hxvlc: the same class for scripts and mods (new FunkinVideoSprite(), load(), play(),
 * bitmap.onEndReached...) drawn with the native decoder (nx.video.NXVideoSprite).
 */
@:keep
class FunkinVideoSprite extends nx.video.NXVideoSprite
{
  public function new(x:Float = 0, y:Float = 0)
  {
    super(x, y);
  }
}
#end
