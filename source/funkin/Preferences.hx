package funkin;

#if mobile
import funkin.mobile.ui.FunkinHitbox;
import funkin.mobile.util.InAppPurchasesUtil;
#end
import funkin.save.Save;
import funkin.util.WindowUtil;
import funkin.util.HapticUtil.HapticsMode;
import funkin.ui.debug.FunkinDebugDisplay.DebugDisplayMode;
#if FEATURE_DISCORD_RPC
import funkin.api.discord.DiscordClient;
#end

/**
 * A core class which provides a store of user-configurable, globally relevant values.
 */
@:nullSafety
class Preferences
{
  /**
   * FPS
   * Always the refresh rate of the display on mobile, or 60 on web.
   * @default `60`
   */
  public static var framerate(get, set):Int;

  static function get_framerate():Int
  {
    #if web
    return 60;
    #elseif mobile
    var refreshRate:Int = FlxG.stage.window.displayMode.refreshRate;

    if (refreshRate < 60) refreshRate = 60;

    return refreshRate;
    #else
    return Save?.instance?.options?.framerate ?? 60;
    #end
  }

  static function set_framerate(value:Int):Int
  {
    #if web
    return 60;
    #elseif mobile
    var refreshRate:Int = FlxG.stage.window.displayMode.refreshRate;

    if (refreshRate < 60) refreshRate = 60;

    return refreshRate;
    #else
    var save:Save = Save.instance;
    save.options.framerate = value;
    Save.system.flush();

    if (!unlockedFramerate)
    {
      FlxG.updateFramerate = value;
      FlxG.drawFramerate = value;
    }

    return value;
    #end
  }

  /**
   * Whether some particularly foul language is displayed.
   * @default `true`
   */
  public static var naughtyness(get, set):Bool;

  static function get_naughtyness():Bool
  {
    #if NO_FEATURE_NAUGHTYNESS
    return false;
    #else
    return Save?.instance?.options?.naughtyness ?? true;
    #end
  }

  static function set_naughtyness(value:Bool):Bool
  {
    #if NO_FEATURE_NAUGHTYNESS
    return false;
    #else
    var save:Save = Save.instance;
    save.options.naughtyness = value;
    Save.system.flush();
    return value;
    #end
  }

  /**
   * If enabled, the strumline is at the bottom of the screen rather than the top.
   * @default `false`
   */
  public static var downscroll(get, set):Bool;

  static function get_downscroll():Bool
  {
    return Save?.instance?.options?.downscroll #if mobile ?? true #else ?? false #end;
  }

  static function set_downscroll(value:Bool):Bool
  {
    var save:Save = Save.instance;
    save.options.downscroll = value;
    Save.system.flush();
    return value;
  }

  /**
   * If disabled, flashing lights in the main menu and other areas will be less intense.
   * @default `true`
   */
  public static var flashingLights(get, set):Bool;

  static function get_flashingLights():Bool
  {
    return Save?.instance?.options?.flashingLights ?? true;
  }

  static function set_flashingLights(value:Bool):Bool
  {
    var save:Save = Save.instance;
    save.options.flashingLights = value;
    Save.system.flush();
    return value;
  }

  /**
   * If disabled, the camera bump synchronized to the beat.
   * @default `false`
   */
  public static var zoomCamera(get, set):Bool;

  static function get_zoomCamera():Bool
  {
    return Save?.instance?.options?.zoomCamera ?? true;
  }

  static function set_zoomCamera(value:Bool):Bool
  {
    var save:Save = Save.instance;
    save.options.zoomCamera = value;
    Save.system.flush();
    return value;
  }

  /**
   * If enabled, an FPS and memory counter will be displayed even if this is not a debug build.
   * Always disabled on release mobile builds.
   * @default `Off`
   */
  public static var debugDisplay(get, set):DebugDisplayMode;

  static function get_debugDisplay():DebugDisplayMode
  {
    #if NO_FEATURE_DEBUG_DISPLAY
    return DebugDisplayMode.Off;
    #else
    return Save?.instance?.options?.debugDisplay ?? #if (switch && NX_DEV_TOOLS) DebugDisplayMode.Advanced #else 'Off' #end;
    #end
  }

  static function set_debugDisplay(value:DebugDisplayMode):DebugDisplayMode
  {
    #if NO_FEATURE_DEBUG_DISPLAY
    return DebugDisplayMode.Off;
    #else
    #if switch
    // The Switch HUD combo can change the mode before the save is loaded.
    if (Save.instance == null || Save.instance.options == null) return value;
    #end
    if (value != Save.instance.options.debugDisplay) setDebugDisplayMode(value);

    var save = Save.instance;
    save.options.debugDisplay = value;
    #if switch
    if (Save.system != null) Save.system.flush();
    #else
    Save.system.flush();
    #end
    return value;
    #end
  }

  /**
   * Opacity of the debug display's background.
   * @default `50`
   */
  public static var debugDisplayBGOpacity(get, set):Int;

  static function get_debugDisplayBGOpacity():Int
  {
    return Save?.instance?.options?.debugDisplayBGOpacity ?? 50;
  }

  static function set_debugDisplayBGOpacity(value:Int):Int
  {
    setDebugDisplayBGOpacity(value / 100);

    var save:Save = Save.instance;
    save.options.debugDisplayBGOpacity = value;
    Save.system.flush();
    return value;
  }

  /**
   * If enabled, haptic feedback will be enabled.
   * @default `All`
   */
  public static var hapticsMode(get, set):HapticsMode;

  static function get_hapticsMode():HapticsMode
  {
    var value = Save?.instance?.options?.hapticsMode ?? 'All';

    return switch (value)
    {
      case 'None':
        HapticsMode.NONE;
      case 'Notes Only':
        HapticsMode.NOTES_ONLY;
      default:
        HapticsMode.ALL;
    };
  }

  static function set_hapticsMode(value:HapticsMode):HapticsMode
  {
    var string;

    switch (value)
    {
      case HapticsMode.NONE:
        string = 'None';
      case HapticsMode.NOTES_ONLY:
        string = 'Notes Only';
      default:
        string = 'All';
    };

    var save:Save = Save.instance;
    save.options.hapticsMode = string;
    Save.system.flush();
    return value;
  }

  /**
   * Multiplier of intensity for all the haptic feedback effects.
   * @default `2.5`
   */
  public static var hapticsIntensityMultiplier(get, set):Float;

  static function get_hapticsIntensityMultiplier():Float
  {
    return Save?.instance?.options?.hapticsIntensityMultiplier ?? 1;
  }

  static function set_hapticsIntensityMultiplier(value:Float):Float
  {
    var save:Save = Save.instance;
    save.options.hapticsIntensityMultiplier = value;
    Save.system.flush();
    return value;
  }

  /**
   * If enabled, the game will automatically pause when tabbing out.
   * Always enabled on mobile.
   * @default `true`
   */
  public static var autoPause(get, set):Bool;

  static function get_autoPause():Bool
  {
    #if (mobile || switch)
    return false;
    #else
    return Save?.instance?.options?.autoPause ?? true;
    #end
  }

  static function set_autoPause(value:Bool):Bool
  {
    #if mobile
    return false;
    #else
    if (value != Save.instance.options.autoPause) FlxG.autoPause = value;

    var save:Save = Save.instance;
    save.options.autoPause = value;
    Save.system.flush();
    return value;
    #end
  }

  /**
   * If enabled, the game will automatically launch in fullscreen on startup.
   * @default `true`
   */
  public static var autoFullscreen(get, set):Bool;

  static function get_autoFullscreen():Bool
  {
    return Save?.instance?.options?.autoFullscreen ?? true;
  }

  static function set_autoFullscreen(value:Bool):Bool
  {
    var save:Save = Save.instance;
    save.options.autoFullscreen = value;
    Save.system.flush();
    return value;
  }

  /**
   * A global audio offset in milliseconds.
   * This is used to sync the audio.
   * @default `0`
   */
  public static var globalOffset(get, set):Int;

  static function get_globalOffset():Int
  {
    return Save?.instance?.options?.globalOffset ?? 0;
  }

  static function set_globalOffset(value:Int):Int
  {
    var save:Save = Save.instance;
    save.options.globalOffset = value;
    Save.system.flush();
    return value;
  }

  /**
   * If enabled, the game will utilize VSync (or adaptive VSync) on startup.
   * @default `OFF`
   */
  public static var vsyncMode(get, set):lime.ui.WindowVSyncMode;

  static function get_vsyncMode():lime.ui.WindowVSyncMode
  {
    #if (mobile || web || switch)
    return lime.ui.WindowVSyncMode.OFF;
    #else
    var value = Save?.instance?.options?.vsyncMode ?? 'Off';

    return switch (value)
    {
      case 'Off':
        lime.ui.WindowVSyncMode.OFF;
      case 'On':
        lime.ui.WindowVSyncMode.ON;
      case 'Adaptive':
        lime.ui.WindowVSyncMode.ADAPTIVE;
      default:
        lime.ui.WindowVSyncMode.OFF;
    };
    #end
  }

  static function set_vsyncMode(value:lime.ui.WindowVSyncMode):lime.ui.WindowVSyncMode
  {
    #if (mobile || web || switch)
    return lime.ui.WindowVSyncMode.OFF;
    #else
    var string;

    switch (value)
    {
      case lime.ui.WindowVSyncMode.OFF:
        string = 'Off';
      case lime.ui.WindowVSyncMode.ON:
        string = 'On';
      case lime.ui.WindowVSyncMode.ADAPTIVE:
        string = 'Adaptive';
      default:
        string = 'Off';
    };

    WindowUtil.setVSyncMode(value);

    var save:Save = Save.instance;
    save.options.vsyncMode = string;
    Save.system.flush();
    return value;
    #end
  }

  public static var unlockedFramerate(get, set):Bool;

  static function get_unlockedFramerate():Bool
  {
    #if (mobile || web || switch)
    return false;
    #else
    return Save?.instance?.options?.unlockedFramerate ?? false;
    #end
  }

  static function set_unlockedFramerate(value:Bool):Bool
  {
    #if (mobile || web || switch)
    return false;
    #else
    if (value != Save.instance.options.unlockedFramerate)
    {
      toggleFramerateCap(value);
    }

    var save:Save = Save.instance;
    save.options.unlockedFramerate = value;
    Save.system.flush();
    return value;
    #end
  }

  public static var enabledDiscordRPC(get, set):Bool;

  static function get_enabledDiscordRPC():Bool
  {
    return Save?.instance?.options?.enabledDiscordRPC ?? true;
  }

  static function set_enabledDiscordRPC(value:Bool):Bool
  {
    #if FEATURE_DISCORD_RPC
    toggleDiscordRPC(value);
    #end

    var save:Save = Save.instance;
    save.options.enabledDiscordRPC = value;
    Save.system.flush();
    return value;
  }

  #if FEATURE_DISCORD_RPC
  public static function toggleDiscordRPC(enable:Bool)
  {
    if (DiscordClient.instance == null) return;

    if (enable)
    {
      DiscordClient.instance.init();

      if (DiscordClient.presenceParamsCache != null)
      {
        DiscordClient.instance.setPresence(DiscordClient.presenceParamsCache);
      }
    }
    else
    {
      DiscordClient.instance.shutdown();
    }
  }
  #end

  /**
   * If >0, the game will display a semi-opaque background under the notes.
   * `0` for no background, `100` for solid black if you're freaky like that
   * @default `0`
   */
  public static var strumlineBackgroundOpacity(get, set):Int;

  static function get_strumlineBackgroundOpacity():Int
  {
    return (Save?.instance?.options?.strumlineBackgroundOpacity ?? 0);
  }

  static function set_strumlineBackgroundOpacity(value:Int):Int
  {
    var save:Save = Save.instance;
    save.options.strumlineBackgroundOpacity = value;
    Save.system.flush();
    return value;
  }

  /**
   * If enabled, the game will hide the mouse when taking a screenshot.
   * @default `true`
   */
  public static var shouldHideMouse(get, set):Bool;

  static function get_shouldHideMouse():Bool
  {
    return Save?.instance?.options?.screenshot?.shouldHideMouse ?? true;
  }

  static function set_shouldHideMouse(value:Bool):Bool
  {
    var save:Save = Save.instance;
    save.options.screenshot.shouldHideMouse = value;
    Save.system.flush();
    return value;
  }

  /**
   * If enabled, the game will show a preview after taking a screenshot.
   * @default `true`
   */
  public static var fancyPreview(get, set):Bool;

  static function get_fancyPreview():Bool
  {
    return Save?.instance?.options?.screenshot?.fancyPreview ?? true;
  }

  static function set_fancyPreview(value:Bool):Bool
  {
    var save:Save = Save.instance;
    save.options.screenshot.fancyPreview = value;
    Save.system.flush();
    return value;
  }

  /**
   * If enabled, the game will show the preview only after a screenshot is saved.
   * @default `true`
   */
  public static var previewOnSave(get, set):Bool;

  static function get_previewOnSave():Bool
  {
    return Save?.instance?.options?.screenshot?.previewOnSave ?? true;
  }

  static function set_previewOnSave(value:Bool):Bool
  {
    var save:Save = Save.instance;
    save.options.screenshot.previewOnSave = value;
    Save.system.flush();
    return value;
  }

  /**
   * Loads the user's preferences from the save data and apply them.
   */
  public static function init():Void
  {
    #if switch
    // Direct loading by default; test builds (NX_DEV_TOOLS) also show the Advanced debug display (botplay lives in nx.NXDevTools)
    if (Save.instance != null && Save.instance.options != null)
    {
      #if NX_DEV_TOOLS
      if (Save.instance.options.debugDisplay == null)
        Save.instance.options.debugDisplay = DebugDisplayMode.Advanced;
      #end
      if (Save.instance.options.switchShowLoadingScreen == null)
        Save.instance.options.switchShowLoadingScreen = false;
    }
    #end

    // Apply the autoPause setting (enables automatic pausing on focus lost).
    FlxG.autoPause = Preferences.autoPause;

    // Apply the debugDisplay setting (enables the FPS and RAM display).
    setDebugDisplayMode(Preferences.debugDisplay);
    setDebugDisplayBGOpacity(Preferences.debugDisplayBGOpacity / 100);

    toggleFramerateCap(Preferences.unlockedFramerate);

    #if mobile
    // Apply the allowScreenTimeout setting.
    lime.system.System.allowScreenTimeout = Preferences.screenTimeout;
    #end
  }

  static function toggleFramerateCap(unlocked:Bool):Void
  {
    #if !(mobile || web)
    FlxG.drawFramerate = unlocked ? 0 : framerate;
    FlxG.updateFramerate = unlocked ? 0 : framerate;
    #end
  }

  public static function setDebugDisplayMode(mode:DebugDisplayMode):Void
  {
    #if switch
    // The Switch HUD can be toggled before the game or the display exist.
    if (FlxG.game == null || Main.debugDisplay == null) return;
    #end

    if (FlxG.game.contains(Main.debugDisplay)) FlxG.game.removeChild(Main.debugDisplay);

    if (mode == DebugDisplayMode.Off) return;

    Main.debugDisplay.isAdvanced = (mode == DebugDisplayMode.Advanced);

    FlxG.game.addChild(Main.debugDisplay);
  }

  static function setDebugDisplayBGOpacity(value:Float):Void
  {
    if (Main.debugDisplay == null) return;

    Main.debugDisplay.backgroundOpacity = value;
  }

  /**
   * If enabled, subtitles will appear during some songs and cutscenes.
   * @default `true`
   */
  public static var subtitles(get, set):Bool;

  static function get_subtitles():Bool
  {
    return Save?.instance?.options?.subtitles ?? true;
  }

  static function set_subtitles(value:Bool):Bool
  {
    var save:Save = Save.instance;
    save.options.subtitles = value;
    Save.system.flush();
    return value;
  }

  #if mobile
  /**
   * If enabled, device will be able to sleep on its own.
   * @default `false`
   */
  public static var screenTimeout(get, set):Bool;

  static function get_screenTimeout():Bool
  {
    return Save?.instance?.mobileOptions?.screenTimeout ?? false;
  }

  static function set_screenTimeout(value:Bool):Bool
  {
    if (value != Save.instance.mobileOptions.screenTimeout) lime.system.System.allowScreenTimeout = value;

    var save:Save = Save.instance;
    save.mobileOptions.screenTimeout = value;
    Save.system.flush();
    return value;
  }

  /**
   * Controls Scheme for the hitbox.
   * @default `4 Lanes`
   */
  public static var controlsScheme(get, set):String;

  static function get_controlsScheme():String
  {
    return Save?.instance?.mobileOptions?.controlsScheme ?? FunkinHitboxControlSchemes.Arrows;
  }

  static function set_controlsScheme(value:String):String
  {
    var save:Save = Save.instance;
    save.mobileOptions.controlsScheme = value;
    Save.system.flush();
    return value;
  }

  #if FEATURE_MOBILE_IAP
  /**
   * If bought, the game will not show any ads.
   * @default `false`
   */
  @:unreflective
  public static var noAds(get, set):Bool;

  @:unreflective
  static function get_noAds():Bool
  {
    if (InAppPurchasesUtil.hasInitialized) noAds = InAppPurchasesUtil.isPurchased(InAppPurchasesUtil.UPGRADE_PRODUCT_ID);
    var returnedValue = Save?.instance?.mobileOptions?.noAds ?? false;
    return returnedValue;
  }

  @:unreflective
  static function set_noAds(value:Bool):Bool
  {
    var save:Save = Save.instance;
    save.mobileOptions.noAds = value;
    Save.system.flush();
    return value;
  }
  #end
  #end

  #if switch
  /**
   * Resolution mode on Nintendo Switch.
   * @default `"720p"`
   */
  public static var switchResolutionMode(get, set):String;

  static function get_switchResolutionMode():String
  {
    return Save?.instance?.options?.switchResolutionMode ?? "720p";
  }

  static function set_switchResolutionMode(value:String):String
  {
    if (Save.instance != null && Save.instance.options != null)
    {
      var save:Save = Save.instance;
      save.options.switchResolutionMode = value;
      if (Save.system != null) Save.system.flush();
    }
    #if switch
    nx.NXPerformance.applyResolutionMode(value);
    #end
    return value;
  }

  /**
   * Whether camera post-processing shaders are enabled on Switch.
   * @default `false`
   */
  public static var switchEnableShaders(get, set):Bool;

  static function get_switchEnableShaders():Bool
  {
    return Save?.instance?.options?.switchEnableShaders ?? true;
  }

  static function set_switchEnableShaders(value:Bool):Bool
  {
    if (Save.instance != null && Save.instance.options != null)
    {
      var save:Save = Save.instance;
      save.options.switchEnableShaders = value;
      if (Save.system != null) Save.system.flush();
    }
    return value;
  }

  /**
   * Whether antialiasing is enabled on Switch (Options > Nintendo Switch > Antialiasing).
   * @default `true`
   */
  public static var switchAntialiasing(get, set):Bool;

  static function get_switchAntialiasing():Bool
  {
    return Save?.instance?.options?.switchAntialiasing ?? true;
  }

  static function set_switchAntialiasing(value:Bool):Bool
  {
    if (Save.instance != null && Save.instance.options != null)
    {
      var save:Save = Save.instance;
      save.options.switchAntialiasing = value;
      if (Save.system != null) Save.system.flush();
    }
    return value;
  }

  /**
   * Whether Sick note splashes are spawned on Switch.
   * @default `true`
   */
  public static var switchNoteSplashes(get, set):Bool;

  static function get_switchNoteSplashes():Bool
  {
    return Save?.instance?.options?.switchNoteSplashes ?? true;
  }

  static function set_switchNoteSplashes(value:Bool):Bool
  {
    if (Save.instance != null && Save.instance.options != null)
    {
      var save:Save = Save.instance;
      save.options.switchNoteSplashes = value;
      if (Save.system != null) Save.system.flush();
    }
    return value;
  }

  /**
   * Whether the game is played with the fingers, with the touch interface of phones, on Switch (see NXTouch).
   * @default `false`
   */
  public static var switchTouchControls(get, set):Bool;

  static function get_switchTouchControls():Bool
  {
    return Save?.instance?.options?.switchTouchControls ?? false;
  }

  static function set_switchTouchControls(value:Bool):Bool
  {
    if (Save.instance != null && Save.instance.options != null)
    {
      var save:Save = Save.instance;
      save.options.switchTouchControls = value;
      if (Save.system != null) Save.system.flush();
    }
    return value;
  }

  /**
   * The layout of the notes in the touch mode: the arrows themselves, at the bottom. The official game has no other one
   * on display either (its menu is disabled in OptionsState).
   */
  public static var controlsScheme(get, never):String;

  static function get_controlsScheme():String
  {
    return funkin.mobile.ui.FunkinHitbox.FunkinHitboxControlSchemes.Arrows;
  }

  /**
   * Whether performance HUD (FPS / RAM) is shown on Switch.
   * @default `true`
   */
  public static var switchShowPerfHud(get, set):Bool;

  static function get_switchShowPerfHud():Bool
  {
    return Save?.instance?.options?.switchShowPerfHud ?? #if NX_DEV_TOOLS true #else false #end;
  }

  static function set_switchShowPerfHud(value:Bool):Bool
  {
    if (Save.instance != null && Save.instance.options != null)
    {
      var save:Save = Save.instance;
      save.options.switchShowPerfHud = value;
      if (Save.system != null) Save.system.flush();
    }
    #if switch
    nx.NXPerformance.updatePerfHud();
    #end
    return value;
  }

  /**
   * Whether ghost tapping is allowed without miss penalties.
   * @default `true`
   */
  public static var ghostTapping(get, set):Bool;

  static function get_ghostTapping():Bool
  {
    return Save?.instance?.options?.ghostTapping ?? true;
  }

  static function set_ghostTapping(value:Bool):Bool
  {
    if (Save.instance != null && Save.instance.options != null)
    {
      var save:Save = Save.instance;
      save.options.ghostTapping = value;
      if (Save.system != null) Save.system.flush();
    }
    return value;
  }

  /**
   * Whether verbose audio telemetry logging is enabled on Switch.
   * @default `false`
   */
  public static var switchVerboseAudioLog(get, set):Bool;

  static function get_switchVerboseAudioLog():Bool
  {
    return Save?.instance?.options?.switchVerboseAudioLog ?? false;
  }

  static function set_switchVerboseAudioLog(value:Bool):Bool
  {
    if (Save.instance != null && Save.instance.options != null)
    {
      var save:Save = Save.instance;
      save.options.switchVerboseAudioLog = value;
      if (Save.system != null) Save.system.flush();
    }
    return value;
  }

  /**
   * Whether Botplay / Autoplay is enabled.
   * @default `false`
   */
  public static var botplay(get, set):Bool;

  static function get_botplay():Bool
  {
    #if switch
    return nx.NXDevTools.isBotplayOn();
    #else
    return Save?.instance?.options?.botplay ?? false;
    #end
  }

  static function set_botplay(value:Bool):Bool
  {
    #if switch
    nx.NXDevTools.setBotplay(value);
    #else
    if (Save.instance != null && Save.instance.options != null)
    {
      var save:Save = Save.instance;
      save.options.botplay = value;
      if (Save.system != null) Save.system.flush();
    }
    #end
    return value;
  }

  /**
   * Whether the loading screen is shown between songs in Story Mode on Switch.
   * When false (default), transitions between songs are native and direct 1:1 like PC.
   * @default `false`
   */
  public static var switchShowLoadingScreen(get, set):Bool;

  static function get_switchShowLoadingScreen():Bool
  {
    return Save?.instance?.options?.switchShowLoadingScreen ?? false;
  }

  static function set_switchShowLoadingScreen(value:Bool):Bool
  {
    if (Save.instance != null && Save.instance.options != null)
    {
      var save:Save = Save.instance;
      save.options.switchShowLoadingScreen = value;
      if (Save.system != null) Save.system.flush();
    }
    return value;
  }
  #end
}


