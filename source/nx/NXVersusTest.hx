package nx;

#if (switch && NX_DEV_TOOLS)
import flixel.FlxG;
import funkin.data.song.SongRegistry;
import funkin.play.PlayState;
import funkin.play.PlayStatePlaylist;
import funkin.ui.transition.LoadingState;

/**
 * Same test for old and new versions (INC-75). VERSUS_PLAY: Spaghetti played by NXHumanPlayer, up to the outro.
 * VERSUS_FREEPLAY: Freeplay opened from the main menu 6 times, with the worst frame and the frozen time of each entry.
 * VERSUS_STARTS: the song started, paused, resumed and restarted ROUNDS times, with the vocals' offset each time.
 */
@:access(flixel.sound.FlxSound)
@:access(funkin.audio.VoicesGroup)
@:access(funkin.play.PlayState)
@:access(nx.NXAutoTest)
class NXVersusTest
{
  static final ROUNDS:Int = 25;

  static var starts:Bool = false;
  static var entries:Array<String> = [];
  static var frozen:Float = 0;
  static var worst:Float = 0;
  static var last:Float = 0;
  static var phase:Int = 0;
  static var mark:Float = 0;
  static var round:Int = 0;
  static var startOffsets:Array<Int> = [];
  static var resumeOffsets:Array<Int> = [];
  static var samples:Array<Int> = [];
  static var seen:Bool = false;

  static inline function now():Float
    return haxe.Timer.stamp();

  public static function start(scenario:String):Void
  {
    starts = scenario.indexOf('STARTS') != -1;
    if (scenario.indexOf('FREEPLAY') != -1)
    {
      FlxG.signals.postUpdate.add(updateFreeplay);
      FlxG.switchState(() -> new funkin.ui.mainmenu.MainMenuState());
      return;
    }
    if (!starts) NXHumanPlayer.enable();
    PlayStatePlaylist.reset();
    PlayStatePlaylist.isStoryMode = false;
    LoadingState.loadPlayState({targetSong: SongRegistry.instance.fetchEntry('spaghetti'), targetDifficulty: 'hard', targetVariation: 'default'}, true);
    FlxG.signals.postUpdate.add(update);
  }

  /** Vocals minus instrumental, in ms, both read with the mixer stopped. */
  static function offset(ps:PlayState):Int
  {
    var result:Int = 9999;
    var device:Int = NXAudioNative.holdMixer();
    var voice = ps.vocals.members[0];
    if (voice != null && voice._channel != null && FlxG.sound.music._channel != null)
      result = Math.round(voice._channel.position - FlxG.sound.music._channel.position);
    NXAudioNative.releaseMixer(device);
    return result;
  }

  static function updateFreeplay():Void
  {
    var menu = Std.downcast(FlxG.state, funkin.ui.mainmenu.MainMenuState);
    switch (phase)
    {
      case 0:
        if (menu == null) return;
        phase = 1;
        mark = now();
      case 1:
        if (now() - mark < 2.5) return;
        phase = 2;
        frozen = worst = 0;
        mark = last = now();
        @:privateAccess for (item in menu.menuItems.members) if (item.name == 'freeplay') item.callback();
      case 2:
        var ms:Float = (now() - last) * 1000;
        last = now();
        if (ms > 34) frozen += ms;
        if (ms > worst) worst = ms;
        if (now() - mark < 4) return;
        entries.push('${Math.round(worst)}/${Math.round(frozen)}');
        phase = 0;
        if (entries.length >= 6)
        {
          FlxG.signals.postUpdate.remove(updateFreeplay);
          NXDeepTrace.writeEntry('PERF', '[VERSUS] SUMMARY freeplay worst/frozen ms: ${entries.join(" ")}');
          NXAutoTest.passTest();
          return;
        }
        FlxG.switchState(() -> new funkin.ui.mainmenu.MainMenuState());
    }
  }

  static function finish():Void
  {
    FlxG.signals.postUpdate.remove(update);
    var off = (list:Array<Int>) -> '${list.filter(v -> Math.abs(v) > 2).length} of ${list.length} off [${list.join(" ")}]';
    if (starts) NXDeepTrace.writeEntry('PERF', '[VERSUS] SUMMARY starts: ${off(startOffsets)} | resumes: ${off(resumeOffsets)}');
    else
      NXDeepTrace.writeEntry('PERF', '[VERSUS] SUMMARY during the song: ${off(samples)}');
    NXAutoTest.passTest();
    // passTest leaves the song playing, and its end would save this score.
    if (PlayState.instance != null) FlxG.switchState(() -> new funkin.ui.mainmenu.MainMenuState());
  }

  static function update():Void
  {
    var ps = PlayState.instance;
    if (ps == null)
    {
      if (seen) finish();
      return;
    }
    var playing:Bool = !ps.startingSong && !ps.isInCutscene && !ps.isGamePaused && ps.vocals != null && FlxG.sound.music != null
      && FlxG.sound.music.playing;
    if (!starts)
    {
      // Leave during the outro: the results would save this score over the player's own.
      if (seen && FlxG.sound.music != null && FlxG.sound.music.time > 165000)
      {
        finish();
        return;
      }
      if (!playing || now() - mark < 5) return;
      mark = now();
      if (seen)
      {
        samples.push(offset(ps));
        NXDeepTrace.writeEntry('PERF', '[VERSUS] at ${Std.int(FlxG.sound.music.time)} ms: offset ${samples[samples.length - 1]} ms');
      }
      seen = true;
      return;
    }
    switch (phase)
    {
      case 0:
        if (!playing) mark = now();
        else if (now() - mark > 1.2)
        {
          startOffsets.push(offset(ps));
          ps.pause();
          phase = 1;
          mark = now();
        }
      case 1:
        if (now() - mark < 0.4 || ps.subState == null) return;
        ps.subState.close();
        phase = 2;
        mark = now();
      case 2:
        if (!playing) mark = now();
        else if (now() - mark > 0.8)
        {
          resumeOffsets.push(offset(ps));
          NXDeepTrace.writeEntry('PERF', '[VERSUS] round $round: start ${startOffsets[round]} ms, resume ${resumeOffsets[round]} ms');
          if (++round >= ROUNDS)
          {
            finish();
            return;
          }
          ps.pause();
          phase = 3;
          mark = now();
        }
      case 3:
        if (now() - mark < 0.3 || ps.subState == null) return;
        ps.needsReset = true;
        ps.subState.close();
        phase = 4;
        mark = now();
      case 4:
        if (now() - mark < 0.5) return;
        phase = 0;
        mark = now();
    }
  }
}
#end
