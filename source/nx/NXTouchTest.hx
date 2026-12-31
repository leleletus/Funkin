package nx;

#if (switch && NX_DEV_TOOLS)
import flixel.FlxCamera;
import flixel.FlxG;
import flixel.FlxObject;
import funkin.Conductor;
import funkin.play.PauseSubState;
import funkin.play.PlayState;
import funkin.play.notes.NoteDirection;
import funkin.play.notes.Strumline;
import funkin.ui.freeplay.FreeplayState;
import funkin.ui.mainmenu.MainMenuState;
import funkin.ui.options.OptionsState;
import funkin.ui.options.OptionsState.OptionsMenu;
import funkin.ui.options.PreferencesMenu;
import funkin.ui.options.SwitchSettingsMenu;
import funkin.ui.story.StoryMenuState;
import funkin.ui.title.TitleState;
import nx.controls.NXTouch;
import nx.controls.NXTouchReader;

private typedef TouchStep =
{
  var name:String;
  var timeout:Float;
  var poll:Void->Null<Bool>; // true = pass, false = fail, null = keep waiting
}

/**
 * TOUCH: the whole game with fingers only (NXTouch), from the title screen to a song and back. The fingers go in where
 * the console's samples are read, so they follow the same way as real ones. TOUCH_SONGS=<song>:<variation>:<difficulty>,...
 * plays the start of each song instead, TOUCH_ONLY=<step>,... only those steps. Pictures in logs/screens/touch-*.png.
 */
@:access(funkin.ui.mainmenu.MainMenuState)
@:access(funkin.ui.title.TitleState)
@:access(funkin.ui.options.OptionsState)
@:access(funkin.ui.options.OptionsMenu)
@:access(funkin.ui.options.PreferencesMenu)
@:access(funkin.ui.options.SwitchSettingsMenu)
@:access(funkin.ui.freeplay.FreeplayState)
@:access(funkin.ui.charSelect.CharSelectSubState)
@:access(funkin.ui.story.StoryMenuState)
@:access(funkin.play.PlayState)
@:access(funkin.play.PauseSubState)
@:access(funkin.play.GameOverSubState)
@:access(nx.NXAutoTest)
class NXTouchTest
{
  static var running:Bool = false;
  static var steps:Array<TouchStep> = [];
  static var index:Int = 0;
  static var stepStart:Float = 0;
  static var results:Array<String> = [];
  static var failed:Bool = false;
  static var reason:String = '';

  // Of the step under way.
  static var phase:Int = 0;
  static var mark:Float = 0;
  static var count:Int = 0;
  static var number:Float = 0;

  /** What the fingers do in the next updates: the fingers down in each. */
  static var queue:Array<Array<Array<Int>>> = [];

  /** When the last of them ended: what they moved is still moving. */
  static var lifted:Float = 0;

  static var songs:Null<Array<Array<String>>> = null;

  public static inline function isOn():Bool
    return running;

  static inline function now():Float
    return haxe.Timer.stamp();

  public static function start(?list:String, from:Int = 1, ?only:Array<String>):Void
  {
    running = true;
    NXTouch.force = true;
    NXTouchReader.testFingers = [];
    // Two fingers on the console's panel would be real ones: from here on only the test's count.
    if (list != null)
    {
      steps = [for (entry in list.toLowerCase().split(',')) songStep(entry.split(':'))];
    }
    else
      steps = [
        {name: 'Reader: lists of samples', timeout: 10, poll: readerStep},
        {name: 'Title screen with a tap', timeout: 60, poll: titleStep},
        {name: 'Main menu: options', timeout: 30, poll: menuStep.bind('options', () -> Std.isOfType(FlxG.state, OptionsState))},
        {name: 'Options: down to a check box of the Switch page and back', timeout: 60, poll: optionsStep},
        {name: 'Preferences: the page moves with the finger, three quick taps go back once', timeout: 60, poll: scrollStep},
        {name: 'Main menu: credits and back', timeout: 40, poll: creditsStep},
        {name: 'Main menu: story mode', timeout: 30, poll: menuStep.bind('storymode', () -> Std.isOfType(FlxG.state, StoryMenuState))},
        {name: 'Story mode: another week, difficulty and back', timeout: 40, poll: storyStep},
        {name: 'Main menu: Freeplay', timeout: 30, poll: menuStep.bind('freeplay', () -> freeplay() != null)},
        {name: 'Freeplay: another character and back', timeout: 60, poll: characterStep},
        {name: 'Freeplay: scroll, difficulty and a song', timeout: 60, poll: freeplayStep},
        {name: 'Song played with fingers', timeout: 120, poll: songPlay.bind(20, 'song')},
        {name: 'Pause, resume and exit', timeout: 60, poll: pauseStep},
        {name: 'Game over and retry', timeout: 90, poll: gameOverStep},
        {name: 'Buttons still work with the touch mode on', timeout: 40, poll: buttonsStep},
        {name: 'Spaghetti: the pause button skips the scene', timeout: 90, poll: sceneStep.bind('spaghetti')},
        {name: 'Philly Nice (Pico): the pause button skips the scene', timeout: 90, poll: sceneStep.bind('philly-nice')},
        {name: 'Ugh: the pause button skips the video', timeout: 90, poll: videoStep}
      ];
    if (only != null) steps = [for (i => step in steps) if (only.contains('${i + 1}')) step];
    results = [];
    index = from - 1;
    if (from > 1 || only != null) FlxG.switchState(() -> new MainMenuState());
    trace('[AUTOTEST] TOUCH: ${steps.length} steps');
    begin();
  }

  static function begin():Void
  {
    phase = count = 0;
    number = 0;
    mark = stepStart = now();
    reason = 'nothing happened';
    queue = [];
    trace('[AUTOTEST] TOUCH step ${index + 1}/${steps.length}: ${steps[index].name}');
  }

  /** From NXAutoTest, after each update. */
  public static function update():Void
  {
    if (!running) return;
    if (queue.length > 0) lifted = now();
    NXTouchReader.testFingers = queue.length > 0 ? queue.shift() : playing ? songFingers() : [];

    var step = steps[index];
    var result:Null<Bool> = null;
    try
    {
      result = step.poll();
    }
    catch (e:haxe.Exception)
    {
      reason = 'exception: ${e.details()}';
      result = false;
    }
    if (result == null && now() - stepStart > step.timeout)
    {
      reason += ' (phase $phase, timeout)';
      result = false;
    }
    if (result == null) return;

    results.push(result ? 'PASS  ${index + 1}. ${step.name}' : 'FAIL  ${index + 1}. ${step.name}: $reason');
    trace('[AUTOTEST] [TOUCH] ${results[results.length - 1]}');
    if (!result)
    {
      failed = true;
      shot('fail-${index + 1}');
      // The next step does not pay for this one.
      if (songs == null && index < 9) haxe.Timer.delay(() -> FlxG.switchState(() -> new MainMenuState()), 300);
    }
    playing = false;
    index++;
    if (index < steps.length)
    {
      begin();
      return;
    }
    running = false;
    NXTouchReader.testFingers = [];
    for (line in results) trace('[AUTOTEST] $line');
    trace('[AUTOTEST] Touches: ${NXTouchReader.started} started, ${NXTouchReader.ended} ended, ${NXTouchReader.count()} down');
    if (NXTouchReader.started != NXTouchReader.ended) failed = true;
    haxe.Timer.delay(() -> {
      if (failed) NXAutoTest.failTest('TOUCH: ${results.filter(line -> StringTools.startsWith(line, "FAIL")).length} step(s) failed');
      else
        NXAutoTest.passTest();
    }, 1000);
  }

  // ------------------------------------------------------------------ fingers

  static function shot(name:String):Void
  {
    NXScreenshot.capture(NXMain.getSafeAppSubPath('logs/screens/touch-$name.png'), _ -> {});
  }

  static function next():Void
  {
    phase++;
    mark = now();
    count = 0;
  }

  static inline function waited(seconds:Float):Bool
    return queue.length == 0 && now() - Math.max(mark, lifted) > seconds;

  static function tap(x:Float, y:Float):Void
  {
    trace('[AUTOTEST] tap at ${Math.round(x)},${Math.round(y)}');
    for (i in 0...4) queue.push([[0, Std.int(x), Std.int(y)]]);
    for (i in 0...3) queue.push([]);
  }

  static function drag(x:Float, y:Float, toX:Float, toY:Float, updates:Int = 12):Void
  {
    trace('[AUTOTEST] drag from ${Math.round(x)},${Math.round(y)} to ${Math.round(toX)},${Math.round(toY)}');
    for (i in 0...updates + 1)
      queue.push([[0, Std.int(x + (toX - x) * i / updates), Std.int(y + (toY - y) * i / updates)]]);
    // Still for a moment, so it is not also thrown.
    for (i in 0...10) queue.push([[0, Std.int(toX), Std.int(toY)]]);
    for (i in 0...3) queue.push([]);
  }

  /** Where the middle of `object` is on the screen. */
  static function middle(object:FlxObject, camera:FlxCamera):{x:Float, y:Float}
  {
    var p = object.getScreenPosition(null, camera);
    var x:Float = (p.x + object.width / 2 - camera.width / 2) * camera.zoom + camera.width / 2 + camera.x;
    var y:Float = (p.y + object.height / 2 - camera.height / 2) * camera.zoom + camera.height / 2 + camera.y;
    p.put();
    return {x: x, y: y};
  }

  static function tapOn(object:FlxObject, camera:FlxCamera):Void
  {
    var p = middle(object, camera);
    tap(p.x, p.y);
  }

  // ------------------------------------------------------------------ steps

  static function readerStep():Null<Bool>
  {
    var wrong = NXTouchReader.selfTest();
    reason = wrong.join(' | ');
    return wrong.length == 0;
  }

  static function titleStep():Null<Bool>
  {
    var title = Std.downcast(FlxG.state, TitleState);
    switch (phase)
    {
      case 0:
        FlxG.switchState(() -> new TitleState());
        next();
      case 1:
        reason = 'the title screen did not open';
        if (title != null && waited(3)) next();
      case 2:
        // One skips the introduction, the next one enters.
        reason = 'the taps did not enter the game';
        if (Std.isOfType(FlxG.state, MainMenuState)) next();
        else if (title != null && waited(1.2)) { tap(640, 400); mark = now(); }
      case 3:
        if (waited(1.5)) { shot('mainmenu'); next(); }
      default:
        return waited(0.5) ? true : null;
    }
    return null;
  }

  static function menuStep(item:String, opened:Void->Bool):Null<Bool>
  {
    if (opened()) return true;
    var menu = Std.downcast(FlxG.state, MainMenuState);
    if (menu == null || !menu.canInteract || !waited(1.2)) return null;
    // The first tap chooses it and the second one enters.
    reason = '$item did not open after $count taps';
    if (count >= 4) return false;
    for (entry in menu.menuItems.members)
    {
      if (entry.name != item) continue;
      var p = entry.getScreenPosition(null, FlxG.camera);
      tap(p.x, p.y);
    }
    count++;
    mark = now();
    return null;
  }

  static function tapBack(state:Dynamic):Bool
  {
    var button:Dynamic = state.backButton;
    if (button == null) return false;
    var object:FlxObject = button;
    tapOn(object, object.cameras[0]);
    return true;
  }

  static function optionsStep():Null<Bool>
  {
    var options = Std.downcast(FlxG.state, OptionsState);
    if (options == null)
    {
      if (phase < 8) return null;
      return Std.isOfType(FlxG.state, MainMenuState) && waited(1) ? true : null;
    }
    var page:Dynamic = options.optionsCodex.currentPage;

    // Two taps on an entry of the page on display; first a drag, until it can be seen.
    function choose(match:String, camera:FlxCamera):Bool
    {
      var items:funkin.ui.TextMenuList = page.items;
      for (i => item in items.members)
      {
        if (item.name.toLowerCase().indexOf(match) == -1) continue;
        var p = middle(item, camera);
        if (p.y < 60 || p.y > 600)
        {
          // The finger goes up to see what is below.
          drag(500, p.y > 600 ? 560 : 160, 500, p.y > 600 ? 160 : 560, 24);
          return false;
        }
        tap(Math.min(p.x, 700), p.y);
        return true;
      }
      reason = 'no entry like "$match"';
      return false;
    }

    switch (phase)
    {
      case 0:
        if (waited(1)) { shot('options'); next(); }
      case 1:
        reason = 'the preferences did not open';
        if (Std.isOfType(page, PreferencesMenu)) next();
        else if (waited(0.8)) { choose('preferences', FlxG.camera); mark = now(); }
      case 2:
        if (waited(1)) { shot('preferences'); next(); }
      case 3:
        reason = 'the page of the Switch did not open';
        if (Std.isOfType(page, SwitchSettingsMenu)) next();
        else if (waited(0.8)) { choose('switch', page.menuCamera); mark = now(); }
      case 4:
        number = funkin.Preferences.switchNoteSplashes ? 1 : 0;
        if (waited(1)) { shot('switch-settings'); next(); }
      case 5:
        reason = 'the check box did not change';
        if ((funkin.Preferences.switchNoteSplashes ? 1 : 0) != number)
        {
          funkin.Preferences.switchNoteSplashes = number == 1;
          next();
        }
        else if (waited(0.8)) { choose('note splashes', page.menuCamera); mark = now(); }
      case 6 | 7 | 8:
        reason = 'the back button does not go back';
        if (!waited(1.2)) return null;
        var found:Bool = false;
        var members:Array<Dynamic> = page.members;
        for (member in members)
        {
          var button = Std.downcast(member, funkin.mobile.ui.FunkinBackButton);
          if (button == null) continue;
          found = true;
          var p = button.getScreenPosition(null, FlxG.camera);
          tap(FlxG.width - 230 + button.width / 2, FlxG.height - 200 + button.height / 2);
          p.put();
        }
        if (!found) { reason = 'there is no back button (phase $phase)'; return false; }
        next();
      case 9 | 10:
        if (waited(4)) return false;
      default:
    }
    return null;
  }

  static var scrolled:Float = 0;

  /** From the main menu: a slow drag, a throw and three taps on the back button. */
  static function scrollStep():Null<Bool>
  {
    var options = Std.downcast(FlxG.state, OptionsState);
    if (options == null)
    {
      if (phase == 0) menuStep('options', () -> false);
      if (phase < 9) return phase == 0 ? null : false;
      return Std.isOfType(FlxG.state, MainMenuState) && waited(1) ? true : null;
    }
    if (phase == 0) next();
    var page:Dynamic = options.optionsCodex.currentPage;
    var preferences = Std.downcast(page, PreferencesMenu);

    function back(times:Int):Void
    {
      for (i in 0...times) tap(FlxG.width - 150, FlxG.height - 130);
    }

    switch (phase)
    {
      case 1:
        if (!waited(1)) return null;
        // This page fits in the screen: a drag leaves it as it is.
        if (count == 0)
        {
          count = 1;
          number = page.items.selectedIndex;
          scrolled = FlxG.camera.scroll.y;
          drag(640, 560, 640, 160, 12);
          drag(640, 160, 640, 460, 12);
          return null;
        }
        trace('[AUTOTEST] options after two drags: chosen ${page.items.selectedIndex} (before $number), camera ${FlxG.camera.scroll.y} (before $scrolled)');
        reason = 'a drag moved the page of the options, which fits in the screen';
        if (page.items.selectedIndex != number || Math.abs(FlxG.camera.scroll.y - scrolled) > 1) return false;
        options.optionsCodex.switchPage(Preferences);
        next();
      case 2:
        if (!waited(1)) return null;
        scrolled = preferences.menuCamera.scroll.y;
        drag(500, 560, 500, 260, 24);
        next();
      case 3:
        if (!waited(0.6)) return null;
        var moved:Float = preferences.menuCamera.scroll.y - scrolled;
        trace('[AUTOTEST] 300 px of finger moved the page ${Math.round(moved)} px; chosen: ${preferences.items.selectedIndex}');
        reason = 'the page did not go with the finger ($moved px)';
        if (moved < 240 || moved > 320) return false;
        shot('preferences-dragged');
        scrolled = preferences.menuCamera.scroll.y;
        // Lifted while it moves.
        for (i in 0...9) queue.push([[0, 500, 560 - i * 30]]);
        for (i in 0...3) queue.push([]);
        next();
      case 4:
        if (!waited(1.8)) return null;
        var moved:Float = preferences.menuCamera.scroll.y - scrolled;
        trace('[AUTOTEST] a throw of 240 px moved the page ${Math.round(moved)} px; chosen: ${preferences.items.selectedIndex}');
        reason = 'the page did not keep going when thrown ($moved px)';
        if (moved < 300) return false;
        shot('preferences-thrown');
        // To the end, and not back to the start.
        for (i in 0...4) drag(500, 560, 500, 160, 12);
        next();
      case 5:
        if (!waited(1)) return null;
        var y:Float = preferences.items.members[preferences.items.length - 1].y - preferences.menuCamera.scroll.y;
        reason = 'the last entry is at $y after going to the end';
        if (y < 300 || y > 560) return false;
        shot('preferences-end');
        next();
      case 6:
        // Not in the update of the picture, which stops the game for a moment.
        if (!waited(1)) return null;
        number = now();
        back(3);
        next();
      case 7:
        reason = 'the back button did not go back';
        if (Std.isOfType(page, OptionsMenu))
        {
          trace('[AUTOTEST] back ${Math.round((now() - number) * 1000)} ms after the finger went down');
          next();
        }
        else if (waited(1)) return false;
      case 8:
        reason = 'three taps on the back button left more than one page';
        if (!Std.isOfType(page, OptionsMenu)) return false;
        if (!waited(1.5)) return null;
        back(1);
        next();
      default:
        reason = 'the back button did not leave the options';
        if (waited(5)) return false;
    }
    return null;
  }

  /** The scenes made with the characters: a tap on the pause button says it can be skipped and another one skips it. */
  static function sceneStep(song:String):Null<Bool>
  {
    var ps = PlayState.instance;
    if (phase == 0)
    {
      if (!waited(1)) return null;
      var pico:Bool = song == 'philly-nice';
      @:privateAccess NXRegressionSuite.launchFreeplayChart(song, pico ? 'pico' : 'default', 'hard');
      next();
      return null;
    }
    if (ps == null || ps.currentSong?.id != song || !Std.isOfType(FlxG.state, PlayState))
    {
      mark = now();
      return null;
    }
    switch (phase)
    {
      case 1:
        reason = 'the scene did not start';
        if (!ps.isInCutscene || !waited(2)) return null;
        number = now();
        tapOn(ps.pauseButton, ps.camControls);
        next();
      case 2:
        reason = 'the first tap already left the scene';
        if (!ps.isInCutscene) return false;
        if (!waited(1)) return null;
        shot('scene-$song');
        if (!waited(1.6)) return null;
        tapOn(ps.pauseButton, ps.camControls);
        next();
      default:
        reason = 'the second tap did not skip the scene';
        if (ps.isInCutscene) return waited(2) ? false : null;
        trace('[AUTOTEST] $song: scene skipped ${Math.round((now() - number) * 10) / 10} s after the first tap');
        if (!waited(3)) return null;
        reason = 'the song did not start after the scene';
        if (ps.subState != null) return false;
        shot('scene-$song-after');
        return true;
    }
    return null;
  }

  /** A video: the pause button opens its menu, with the entry that skips it. */
  static function videoStep():Null<Bool>
  {
    var ps = PlayState.instance;
    if (phase == 0)
    {
      // Out of the song before, as a player would.
      if (count == 0)
      {
        count = 1;
        FlxG.switchState(() -> new MainMenuState());
      }
      if (!Std.isOfType(FlxG.state, MainMenuState) || !waited(2)) return null;
      @:privateAccess NXRegressionSuite.launchStory('week7');
      next();
      return null;
    }
    if (ps == null || ps.currentSong?.id != 'ugh' || !Std.isOfType(FlxG.state, PlayState))
    {
      mark = now();
      return null;
    }
    var playingVideo:Bool = funkin.play.cutscene.VideoCutscene.isPlaying();
    var menu = pause();
    switch (phase)
    {
      case 1:
        reason = 'the video did not start';
        if (!playingVideo || !waited(3)) return null;
        shot('video');
        next();
      case 2:
        if (!waited(1)) return null;
        tapOn(ps.pauseButton, ps.camControls);
        next();
      case 3:
        reason = 'the pause button did not open the menu of the video';
        if (menu == null) return waited(2) ? false : null;
        if (!waited(1.5)) return null;
        shot('video-pause');
        reason = 'there is no entry to skip the video';
        var found:Bool = false;
        for (item in menu.currentMenuEntries)
        {
          if (item.text != 'Skip Cutscene') continue;
          found = true;
          tapOn(item.sprite, menu.camera);
        }
        if (!found) return false;
        count++;
        phase++;
        mark = now();
      default:
        reason = 'the video was not skipped';
        if (menu != null && waited(1.2) && count++ < 3)
        {
          for (item in menu.currentMenuEntries) if (item.text == 'Skip Cutscene') tapOn(item.sprite, menu.camera);
          mark = now();
        }
        if (playingVideo || menu != null) return waited(4) ? false : null;
        return waited(2) ? true : null;
    }
    return null;
  }

  static function creditsStep():Null<Bool>
  {
    var credits = Std.downcast(FlxG.state, funkin.ui.credits.CreditsState);
    if (phase == 0)
    {
      if (credits != null) next();
      else if (menuStep('credits', () -> false) == false) return false;
      return null;
    }
    reason = 'the back button does not leave the credits';
    if (credits == null) return Std.isOfType(FlxG.state, MainMenuState) && waited(1) ? true : null;
    if (waited(2.5)) { shot('credits'); tapBack(credits); mark = now(); }
    return null;
  }

  static function storyStep():Null<Bool>
  {
    var story = Std.downcast(FlxG.state, StoryMenuState);
    if (story == null)
    {
      if (phase < 4) return waited(8) ? false : null;
      return Std.isOfType(FlxG.state, MainMenuState) && waited(1) ? true : null;
    }
    switch (phase)
    {
      case 0:
        if (!waited(1.5)) return null;
        shot('story');
        next();
      case 1:
        if (!waited(0.5)) return null;
        number = story.levelList.indexOf(story.currentLevelId);
        // The title under the one chosen.
        var title = story.levelTitles.members[Std.int(number) + 1];
        if (title == null) { reason = 'there is no other week'; return false; }
        tapOn(title, FlxG.camera);
        next();
      case 2:
        reason = 'the tap did not change the week';
        if (story.levelList.indexOf(story.currentLevelId) == number + 1) next();
        else if (waited(2)) return false;
      case 3:
        reason = 'the arrow did not change the difficulty';
        if (count == 0 && waited(0.8))
        {
          count = 1;
          difficulty = story.currentDifficultyId;
          tapOn(story.rightDifficultyArrow, FlxG.camera);
        }
        else if (count == 1 && story.currentDifficultyId != difficulty) next();
        else if (waited(3)) return false;
      case 4:
        reason = 'the back button does not leave the story mode';
        if (waited(0.8)) { tapBack(story); next(); }
      default:
        if (waited(5)) return false;
    }
    return null;
  }

  static var difficulty:String = '';

  static function freeplay():Null<FreeplayState>
  {
    var state:Dynamic = FlxG.state;
    while (state != null)
    {
      if (Std.isOfType(state, FreeplayState)) return state;
      state = state.subState;
    }
    return null;
  }

  /** A tap on the DJ, another character (a tap to go to it and another one to choose it), and the same to return. */
  static function characterStep():Null<Bool>
  {
    var menu = freeplay();
    var select = Std.downcast(FlxG.state, funkin.ui.charSelect.CharSelectSubState);
    switch (phase)
    {
      case 0 | 3:
        reason = 'the tap on the DJ did not open the characters';
        if (select != null) next();
        else if (menu != null && menu.uiStateMachine.canInteract() && waited(2))
        {
          if (phase == 0) difficulty = menu.currentCharacterId;
          if (count++ >= 3) return false;
          tapOn(menu.djHitbox, menu.funnyCam);
          mark = now();
        }
      case 1 | 4:
        if (select == null) { next(); return null; }
        if (!select.allowInput || select.pressedSelect) { mark = now(); return null; }
        if (!waited(1)) return null;
        reason = 'the character was not chosen';
        if (count++ >= 4) return false;
        if (count == 2) shot('characters-$phase');
        for (cell => id in select.availableChars)
        {
          if (phase == 1 ? (id == difficulty || (id != 'pico' && id != 'bf')) : id != difficulty) continue;
          tapOn(select.grpHitboxes.members[cell], FlxG.camera);
          break;
        }
        mark = now();
      case 2 | 5:
        reason = 'Freeplay did not come back with the character';
        if (menu == null || !menu.uiStateMachine.canInteract() || !waited(2)) return null;
        trace('[AUTOTEST] Freeplay with ${menu.currentCharacterId}, before $difficulty');
        if ((menu.currentCharacterId == difficulty) != (phase == 5)) return false;
        if (phase == 5) return true;
        shot('freeplay-character');
        next();
      default:
    }
    return null;
  }

  static function freeplayStep():Null<Bool>
  {
    var menu = freeplay();
    if (menu == null)
    {
      if (phase < 5) return waited(8) ? false : null;
      return Std.isOfType(FlxG.state, PlayState) ? true : null;
    }
    if (phase < 5 && !menu.uiStateMachine.canInteract())
    {
      mark = now();
      return null;
    }
    switch (phase)
    {
      case 0:
        if (!waited(2)) return null;
        number = menu.curSelected;
        shot('freeplay');
        next();
      case 1:
        if (count == 0 && waited(0.4))
        {
          count = 1;
          drag(800, 560, 800, 320, 24);
        }
        else if (count == 1 && waited(1.5))
        {
          reason = 'the drag did not move the list';
          trace('[AUTOTEST] 240 px moved the list from $number to ${menu.curSelected}; between capsules: ${Math.round(menu.grpCapsules.members[2].targetPos.y - menu.grpCapsules.members[1].targetPos.y)} px');
          if (menu.curSelected <= number) return false;
          shot('freeplay-scrolled');
          next();
        }
      case 2:
        reason = 'the arrow did not change the difficulty';
        if (count == 0 && waited(0.5))
        {
          count = 1;
          difficulty = menu.currentDifficulty;
          tapOn(menu.diffSelRight, menu.funnyCam);
        }
        else if (count == 1 && menu.currentDifficulty != difficulty) next();
        else if (waited(3)) return false;
      case 3:
        if (!waited(1)) return null;
        // Without going through the list: a song with a chart in every difficulty.
        for (i => capsule in menu.grpCapsules.members)
          if (capsule.freeplayData?.data.id == 'dadbattle') menu.changeSelection(i - menu.curSelected);
        next();
      case 4:
        if (!waited(1.5)) return null;
        reason = 'the tap did not open the song';
        tapOn(menu.currentCapsule.theActualHitbox, menu.funnyCam);
        next();
      default:
        if (waited(15)) return false;
    }
    return null;
  }

  // ------------------------------------------------------------------ songs

  static var playing:Bool = false;
  static var plan:Array<{from:Float, to:Float, dir:Int}> = [];

  static function songFingers():Array<Array<Int>>
  {
    var ps = PlayState.instance;
    var down:Array<Array<Int>> = [];
    if (ps == null || ps.hitbox == null || ps.subState != null) return down;
    var position:Float = Conductor.instance.getTimeWithDelta();
    while (plan.length > 0 && plan[0].to < position && plan[0].from < position) plan.shift();
    for (press in plan)
    {
      if (press.from > position + 1000) break;
      if (press.from > position || press.to < position) continue;
      var hint = ps.hitbox.getFirstHintByDirection(press.dir);
      if (hint == null) continue;
      var p = middle(hint, ps.camControls);
      // On the arrow: the area that counts goes from the middle of the screen to below its edge.
      down.push([press.dir + 1, Std.int(p.x), 590]);
    }
    return down;
  }

  static function planSong(ps:PlayState):Void
  {
    plan = [];
    var notes = ps.playerStrumline.noteData.copy();
    notes.sort((a, b) -> a.time < b.time ? -1 : a.time > b.time ? 1 : 0);
    for (i => note in notes)
    {
      if (note.time < Conductor.instance.songPosition + 200) continue;
      var dir:Int = note.getDirection();
      var end:Float = note.time + Math.max(note.length, 70);
      for (j in (i + 1)...notes.length)
      {
        if (notes[j].getDirection() != dir) continue;
        end = Math.min(end, Math.max(note.time + 30, notes[j].time - 45));
        break;
      }
      // The game hears a finger one update later.
      plan.push({from: note.time - 12, to: end, dir: dir});
    }
  }

  static function tally():String
  {
    var t = funkin.Highscore.tallies;
    return 'sick ${t.sick}, good ${t.good}, bad ${t.bad}, shit ${t.shit}, missed ${t.missed}';
  }

  static function songPlay(seconds:Float, name:String):Null<Bool>
  {
    var ps = PlayState.instance;
    if (songs == null && ps == null && count == 0 && waited(6))
    {
      // Freeplay did not get here.
      count = 1;
      @:privateAccess NXRegressionSuite.launchFreeplayChart('dadbattle', 'default', 'hard');
    }
    if (ps == null || !Std.isOfType(FlxG.state, PlayState) || ps.startingSong || ps.playerStrumline == null)
    {
      // A conversation or a video before the song.
      if (ps != null && ps.isInCutscene && waited(2))
      {
        if (phase == 0 && count++ == 0) shot('$name-cutscene');
        tap(400, 300);
        mark = now();
      }
      reason = 'the song did not start';
      return null;
    }
    switch (phase)
    {
      case 0:
        if (ps.hitbox == null || !ps.playerStrumline.isDownscroll)
        {
          reason = 'the song does not have the touch layout';
          return false;
        }
        ps.isPracticeMode = songs != null;
        planSong(ps);
        playing = true;
        var where = [for (dir in 0...4) {
          var p = middle(ps.hitbox.getFirstHintByDirection(dir), ps.camControls);
          '${Math.round(p.x)},${Math.round(p.y)}';
        }];
        trace('[AUTOTEST] $name: botplay ${ps.isBotPlayMode}, ${plan.length} presses, the arrows are at ${where.join(" ")}');
        next();
      case 1:
        if (now() - mark < seconds * 0.6) return null;
        // Saving a picture stops the game for a moment and the fingers of this test would miss a note.
        if (songs == null) shot(name);
        phase = 2;
      case 2:
        if (now() - mark < seconds) return null;
        playing = false;
        var t = funkin.Highscore.tallies;
        var hit:Int = t.sick + t.good;
        trace('[AUTOTEST] $name with fingers: ${tally()}');
        reason = 'too few notes hit: ${tally()}';
        return hit >= 4 && t.missed + t.bad + t.shit <= hit * 0.05;
      default:
    }
    return null;
  }

  static function pause():Null<PauseSubState>
    return Std.downcast(PlayState.instance?.subState, PauseSubState);

  static function pauseStep():Null<Bool>
  {
    var ps = PlayState.instance;
    var menu = pause();

    function entry(text:String):Void
    {
      for (item in menu.currentMenuEntries) if (item.text == text) tapOn(item.sprite, menu.camera);
    }

    switch (phase)
    {
      case 0 | 3:
        if (ps == null || !waited(1)) return null;
        tapOn(ps.pauseButton, ps.camControls);
        next();
      case 1:
        reason = 'the pause button did not pause';
        if (menu == null) return waited(2) ? false : null;
        if (!waited(1.5)) return null;
        shot('pause');
        entry('Resume');
        next();
      case 2:
        reason = 'Resume did not resume';
        if (menu != null) return waited(3) ? false : null;
        if (waited(1.5)) { shot('resumed'); next(); }
      case 4:
        reason = 'the second pause did not open';
        if (menu == null) return waited(2) ? false : null;
        if (!waited(1.5)) return null;
        entry('Restart Song');
        next();
      case 5:
        if (waited(0.8)) { entry('Restart Song'); next(); }
      case 6:
        reason = 'the song did not restart';
        if (menu != null) return waited(4) ? false : null;
        return waited(3) ? true : null;
      default:
    }
    return null;
  }

  static function gameOverStep():Null<Bool>
  {
    var ps = PlayState.instance;
    var over = Std.downcast(ps?.subState, funkin.play.GameOverSubState);
    switch (phase)
    {
      case 0:
        if (ps == null || ps.startingSong || !waited(1)) return null;
        ps.health = 0;
        next();
      case 1:
        reason = 'there was no game over';
        if (over == null || !waited(4)) return null;
        shot('gameover');
        tap(500, 300);
        next();
      case 2:
        reason = 'the tap did not retry';
        if (over == null && ps != null && !ps.isPlayerDying) return waited(1) ? true : null;
      default:
    }
    return null;
  }

  static function buttonsStep():Null<Bool>
  {
    var ps = PlayState.instance;
    switch (phase)
    {
      case 0:
        if (ps == null || ps.startingSong || !waited(1)) return null;
        NXInputInject.tap(NXInputInject.SWITCH_PLUS);
        next();
      case 1:
        reason = '+ did not pause';
        if (pause() == null) return waited(3) ? false : null;
        if (!waited(1)) return null;
        NXInputInject.tap(NXInputInject.SWITCH_DPAD_UP);
        next();
      case 2:
        // From the first entry up: the last one, to leave.
        if (!waited(0.7)) return null;
        var menu = pause();
        reason = 'the D-pad did not go to the last entry';
        if (menu.currentEntry != menu.currentMenuEntries.length - 1)
        {
          if (count++ > 6) return false;
          NXInputInject.tap(NXInputInject.SWITCH_DPAD_DOWN);
          mark = now();
          return null;
        }
        NXInputInject.tap(NXInputInject.SWITCH_A);
        next();
      default:
        reason = 'A did not leave the song';
        return freeplay() != null && waited(1) ? true : null;
    }
    return null;
  }

  static function songStep(chart:Array<String>):TouchStep
  {
    if (songs == null) songs = [];
    songs.push(chart);
    var launched:Bool = false;
    return {
      name: 'Song ${chart.join(":")}',
      timeout: 150,
      poll: () -> {
        if (!launched)
        {
          launched = true;
          @:privateAccess NXRegressionSuite.launchFreeplayChart(chart[0], chart[1] ?? 'default', chart[2] ?? 'hard');
          return null;
        }
        if (PlayState.instance?.currentSong?.id != chart[0]) return null;
        return songPlay(20, chart[0]);
      }
    };
  }
}
#end
