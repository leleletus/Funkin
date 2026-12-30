package nx;

#if (switch && NX_DEV_TOOLS)
import flixel.FlxG;
import funkin.Conductor;
import funkin.play.PlayState;
import nx.controls.NXControlButton;

private typedef HumanTap =
{
  var time:Float;
  var dir:Int;
  var down:Bool;
}

/**
 * Test builds: plays the song like a person, for what botplay hides (the vocals are muted by a miss or a dropped hold).
 * `PERF_SONGS=<song> HUMAN` in autotest.cfg. Every press goes through both readers of a physical button: the SDL
 * controller event and the state NXController polls. The errors come from a fixed seed, so two builds get the same
 * presses. Logs [HUMAN] lines: every time the player vocals go off or on, and a summary at the end.
 */
class NXHumanPlayer
{
  /** Standard deviation of the presses, and how late they are on average. */
  static final SPREAD_MS:Float = 28;

  static final LATE_MS:Float = 12;

  /** One note in this many is not pressed at all. */
  static final SKIP_ONE_IN:Int = 60;

  // SDL controller buttons and HidNpadButton names of the D-pad, by note direction (left, down, up, right).
  static final SDL_BUTTONS:Array<Int> = [13, 12, 11, 14];
  static final NX_BUTTONS:Array<NXControlButton> = [LEFT, DOWN, UP, RIGHT];

  static var enabled:Bool = false;
  static var song:PlayState = null;
  static var taps:Array<HumanTap> = [];
  static var next:Int = 0;
  static var held:Array<Bool> = [false, false, false, false];
  static var seed:Int = 1;
  static var pressed:Int = 0;
  static var skipped:Int = 0;

  /** Presses the game received: more than `pressed` means a button counted twice. */
  static var events:Int = 0;

  static var sdlEvents:Int = 0;

  static var mutedSince:Float = -1;
  static var mutedTotal:Float = 0;
  static var mutes:Int = 0;
  static var lastPosition:Float = 0;

  public static inline function isOn():Bool
    return enabled;

  public static function enable():Void
  {
    if (enabled) return;
    enabled = true;
    FlxG.signals.preUpdate.add(update);
    funkin.input.PreciseInputManager.instance.onInputPressed.add(event -> event.keyCode < 8 ? events++ : sdlEvents++);
  }

  /** Whether this player is holding `button`: NXController adds it to what the console reports. */
  public static function isHolding(button:NXControlButton):Bool
  {
    if (!enabled) return false;
    var i:Int = NX_BUTTONS.indexOf(button);
    return i != -1 && held[i];
  }

  static function random():Float
  {
    seed = (seed * 1103 + 12345) % 1000003;
    return seed / 1000003;
  }

  static function build(ps:PlayState):Void
  {
    seed = 4242;
    taps = [];
    next = pressed = skipped = events = sdlEvents = mutes = 0;
    mutedSince = -1;
    mutedTotal = 0;
    @:privateAccess var notes = ps.playerStrumline.noteData.copy();
    notes.sort((a, b) -> a.time < b.time ? -1 : a.time > b.time ? 1 : 0);
    for (i in 0...notes.length)
    {
      var note = notes[i];
      var dir:Int = note.getDirection();
      var error:Float = LATE_MS + (random() + random() + random() + random() - 2) * 1.73 * SPREAD_MS;
      var release:Float = 60 + random() * 50;
      if (Std.int(random() * SKIP_ONE_IN) == 0)
      {
        skipped++;
        continue;
      }
      // Holds are let go up to 90 ms before the end or 60 ms after it.
      if (note.length > 0) release = note.length - 90 + random() * 150;
      var start:Float = note.time + error;
      var end:Float = start + Math.max(release, 40);
      for (j in (i + 1)...notes.length)
      {
        if (notes[j].getDirection() != dir) continue;
        end = Math.min(end, Math.max(start + 40, notes[j].time - 70));
        break;
      }
      taps.push({time: start, dir: dir, down: true});
      taps.push({time: end, dir: dir, down: false});
    }
    taps.sort((a, b) -> a.time < b.time ? -1 : a.time > b.time ? 1 : 0);
    NXDeepTrace.writeEntry('PERF', '[HUMAN] ${ps.currentSong.id}: ${notes.length} notes, ${skipped} skipped on purpose');
  }

  static function set(dir:Int, down:Bool):Void
  {
    held[dir] = down;
    NXInputInject.push(SDL_BUTTONS[dir], down);
    if (down) pressed++;
  }

  static function update():Void
  {
    var ps = PlayState.instance;
    if (ps == null || ps.vocals == null || ps.playerStrumline == null || !@:privateAccess ps.generatedMusic)
    {
      if (song != null) finish();
      return;
    }
    if (ps != song)
    {
      if (song != null) finish();
      song = ps;
      build(ps);
    }
    var position:Float = Conductor.instance.songPosition;
    lastPosition = position;
    while (next < taps.length && taps[next].time <= position)
    {
      set(taps[next].dir, taps[next].down);
      next++;
    }
    var muted:Bool = ps.vocals.playerVolume == 0;
    if (muted == (mutedSince >= 0)) return;
    if (muted)
    {
      mutes++;
      mutedSince = position;
      NXDeepTrace.writeEntry('PERF', '[HUMAN] vocals off at ${Math.round(position)} ms');
    }
    else
    {
      mutedTotal += position - mutedSince;
      NXDeepTrace.writeEntry('PERF', '[HUMAN] vocals on at ${Math.round(position)} ms (${Math.round(position - mutedSince)} ms off)');
      mutedSince = -1;
    }
  }

  static function finish():Void
  {
    if (mutedSince >= 0) mutedTotal += lastPosition - mutedSince;
    song = null;
    for (dir in 0...4) if (held[dir]) set(dir, false);
    var t = funkin.Highscore.tallies;
    NXDeepTrace.writeEntry('PERF',
      '[HUMAN] SUMMARY: ${pressed} presses (received: ${events} NXController, ${sdlEvents} SDL), ${skipped} skipped | sick ${t.sick}, good ${t.good}, bad ${t.bad}, shit ${t.shit}, missed ${t.missed}, hit ${t.totalNotesHit} | vocals off ${mutes} times, ${Math.round(mutedTotal)} ms in total');
  }
}
#end
