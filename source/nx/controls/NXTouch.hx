package nx.controls;

#if switch
import flixel.FlxG;
import funkin.Preferences;
import funkin.util.TouchUtil;

/**
 * The touch mode ("Touch Controls" in the Nintendo Switch settings, off by default): the game's own touch interface, the
 * one of phones. The buttons keep working with it.
 *
 * The menus take the option when a screen is changed, so the one on display never mixes both ways. A song decides when it
 * starts, and keeps it until it is left: played on the TV, where there is nothing to touch, it has the usual layout.
 */
class NXTouch
{
  static var menus:Bool = false;

  /** The song being played, and how many there have been; 0 = none. */
  static var song:Int = 0;

  static var songs:Int = 0;
  static var songTouch:Bool = false;

  #if NX_DEV_TOOLS
  /** Tests: the touch mode is on and the TV does not matter (the emulator may be docked). */
  public static var force:Bool = false;
  #end

  /** Whether the screen on display is made for fingers. */
  public static var layout(get, never):Bool;

  static function get_layout():Bool
    return song != 0 ? songTouch : menus;

  /** Whether the last press in the menus was of a finger; in a song played by touch, always. */
  public static function usingTouch():Bool
    return layout && (song != 0 || (canTouch() && funkin.mobile.input.ControlsHandler.lastInputTouch));

  /** There is no panel on the TV. */
  public static function canTouch():Bool
    return #if NX_DEV_TOOLS force || #end !NXMain.IS_DOCKED;

  static function isEnabled():Bool
    return #if NX_DEV_TOOLS force || #end Preferences.switchTouchControls;

  public static function init():Void
  {
    NXTouchReader.init();
    FlxG.signals.preStateSwitch.add(() -> menus = isEnabled());
  }

  /** Before flixel's update. */
  public static function update():Void
  {
    NXTouchReader.update(layout && canTouch() && NXMain.appState == APP_IN_FOCUS);
  }

  /**
   * A tap on the pause button in a scene made with the characters of the song (Spaghetti, Eggnog Erect, Philly Nice): the
   * first one says that it can be skipped and the second one skips it. Their scripts only look at that button on phones.
   */
  public static function sceneTapped():Bool
  {
    if (song == 0 || !songTouch) return false;
    var game = funkin.play.PlayState.instance;
    if (game == null || !game.isInCutscene || game.currentConversation != null) return false;
    if (funkin.play.cutscene.VideoCutscene.isPlaying()) return false;
    return TouchUtil.justPressed && @:privateAccess TouchUtil.overlapsComplex(game.pauseButton);
  }

  /** From the constructor of the song, before its strumlines are made. */
  public static function beginSong():Int
  {
    songTouch = isEnabled() && canTouch();
    return song = ++songs;
  }

  /** A song that replaces another one starts before the other is destroyed. */
  public static function endSong(id:Int):Void
  {
    if (song == id) song = 0;
  }
}
#end
