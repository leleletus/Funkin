package nx;

#if switch
import flixel.sound.FlxSound;
import funkin.audio.FunkinSound;
import funkin.audio.VoicesGroup;

/**
 * Puts the vocals exactly on the instrumental (INC-75).
 *
 * Each track is started, paused and resumed by its own OpenAL call. When the mixer renders a block between the two
 * calls, the vocals stay one block (1024 samples at 44.1 kHz: 23 ms) ahead or behind for the whole song: a doubled,
 * out of step sound in some plays and not in others. It is too small for the other corrections (PlayState.resyncVocals
 * from 25 ms, beatHit from 85 ms, FunkinSound.set_time from 15 ms). Here the mixer is held while both positions are
 * read and the vocals are moved, so nothing can be rendered in between.
 */
@:access(flixel.sound.FlxSound)
@:access(funkin.audio.VoicesGroup)
class NXVocalSync
{
  /** Test builds: `vocal_align=false` in nx_devtools.cfg, to compare. */
  public static var enabled:Bool = true;

  #if NX_DEV_TOOLS
  /** Tests: seconds between starting the vocals and the instrumental, so the mixer always gets in between. */
  public static var testDelay:Float = 0;
  #end

  /** Positions are whole milliseconds, so smaller differences are only rounding. */
  static final TOLERANCE_MS:Float = 3;

  public static function align(vocals:Null<VoicesGroup>, music:Null<FlxSound>, reason:String):Void
  {
    if (!enabled || vocals == null || music == null || !music.playing || music._channel == null) return;
    var worst:Float = 0;
    var left:Float = 0;
    var device:Int = NXAudioNative.holdMixer();
    try
    {
      var position:Float = music._channel.position;
      var move = (voice:FunkinSound, offset:Float) -> {
        if (!voice.playing || voice._channel == null) return;
        var target:Float = position - offset;
        if (target < 0 || target > voice.length - 150) return;
        var error:Float = voice._channel.position - target;
        if (Math.abs(error) < TOLERANCE_MS) return;
        if (Math.abs(error) > Math.abs(worst)) worst = error;
        voice._channel.position = target;
        voice._time = target;
        left = Math.max(left, Math.abs(voice._channel.position - target));
      };
      vocals.playerVoices?.forEachAlive(voice -> move(voice, vocals.playerVoicesOffset));
      vocals.opponentVoices?.forEachAlive(voice -> move(voice, vocals.opponentVoicesOffset));
    }
    catch (e:Dynamic)
    {
      NXAudioNative.releaseMixer(device);
      throw e;
    }
    NXAudioNative.releaseMixer(device);
    NXDeepTrace.writeEntry('AUDIO', '[SYNC] $reason: vocals were ${Math.round(worst)} ms off${worst != 0 ? ", now " + Math.round(left) : ""}');
  }
}
#end
