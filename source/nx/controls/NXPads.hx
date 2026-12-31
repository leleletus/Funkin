package nx.controls;

#if (switch && cpp)
/**
 * Which controller player 1 uses (console in handheld mode, Pro Controller, both Joy-Cons, or one of them held sideways)
 * and the controller screen of the system (INC-73).
 *
 * SDL2's joystick driver opens that screen by itself, for 8 players, each time a controller changes, often twice in a
 * row. project.hxp links with --wrap so that its call does nothing; the driver still reads the new controller. The screen
 * opens from here only: for one player, one at a time, when the controller in use is gone (or is half a pair) for a while, or when
 * the player asks for it by holding both sticks in (one Joy-Con: SL, SR and its stick) for half a second.
 *
 * Held sideways, the buttons of a Joy-Con count by their position, the same as SDL's driver does: `map` turns what libnx
 * reads into the buttons of a whole controller. The stick arrives as if the Joy-Con were upright.
 *
 * SDL's driver only does that for the device types of the first Joy-Cons. The Joy-Cons of the Switch 2 may report another one, and it
 * took one of them for a whole controller: hidGetNpadDeviceType is wrapped as well, to answer by how the Joy-Con is held.
 */
@:cppFileCode('
#include <switch.h>

enum { NXP_NONE, NXP_HALF, NXP_HANDHELD, NXP_PRO, NXP_PAIR, NXP_LEFT, NXP_RIGHT };

extern "C" Result __wrap_hidLaShowControllerSupportForSystem(HidLaControllerSupportResultInfo *info, const HidLaControllerSupportArg *arg, bool flag)
{
  return 0;
}

extern "C" u32 __real_hidGetNpadDeviceType(HidNpadIdType id);

extern "C" u32 __wrap_hidGetNpadDeviceType(HidNpadIdType id)
{
  u32 s = hidGetNpadStyleSet(id);
  if (!(s & (HidNpadStyleTag_NpadFullKey | HidNpadStyleTag_NpadJoyDual)))
  {
    if (s & HidNpadStyleTag_NpadJoyLeft) return HidDeviceTypeBits_JoyLeft;
    if (s & HidNpadStyleTag_NpadJoyRight) return HidDeviceTypeBits_JoyRight;
  }
  return __real_hidGetNpadDeviceType(id);
}

/* A controller of its own goes before the Joy-Cons on the console, as in SDL. */
static int nxp_style(void)
{
  u32 s = hidGetNpadStyleSet(HidNpadIdType_No1);
  if (!s) return hidGetNpadStyleSet(HidNpadIdType_Handheld) & HidNpadStyleTag_NpadHandheld ? NXP_HANDHELD : NXP_NONE;
  if (s & HidNpadStyleTag_NpadFullKey) return NXP_PRO;
  if (s & HidNpadStyleTag_NpadJoyDual)
  {
    const u32 both = HidNpadAttribute_IsLeftConnected | HidNpadAttribute_IsRightConnected;
    HidNpadJoyDualState st = {};
    return hidGetNpadStatesJoyDual(HidNpadIdType_No1, &st, 1) && (st.attributes & both) != both ? NXP_HALF : NXP_PAIR;
  }
  if (s & HidNpadStyleTag_NpadJoyLeft) return NXP_LEFT;
  if (s & HidNpadStyleTag_NpadJoyRight) return NXP_RIGHT;
  return NXP_PRO;
}

static int nxp_map(int style, int bits)
{
  static const u32 left[][2] = {
    {HidNpadButton_Down, HidNpadButton_A}, {HidNpadButton_Left, HidNpadButton_B},
    {HidNpadButton_Right, HidNpadButton_X}, {HidNpadButton_Up, HidNpadButton_Y},
    {HidNpadButton_StickLUp, HidNpadButton_Left}, {HidNpadButton_StickLRight, HidNpadButton_Up},
    {HidNpadButton_StickLDown, HidNpadButton_Right}, {HidNpadButton_StickLLeft, HidNpadButton_Down},
    {HidNpadButton_LeftSL, HidNpadButton_ZL}, {HidNpadButton_LeftSR, HidNpadButton_ZR},
    {HidNpadButton_Minus, HidNpadButton_Plus}, {HidNpadButton_StickL, HidNpadButton_Minus}};
  static const u32 right[][2] = {
    {HidNpadButton_X, HidNpadButton_A}, {HidNpadButton_A, HidNpadButton_B},
    {HidNpadButton_Y, HidNpadButton_X}, {HidNpadButton_B, HidNpadButton_Y},
    {HidNpadButton_StickRDown, HidNpadButton_Left}, {HidNpadButton_StickRLeft, HidNpadButton_Up},
    {HidNpadButton_StickRUp, HidNpadButton_Right}, {HidNpadButton_StickRRight, HidNpadButton_Down},
    {HidNpadButton_RightSL, HidNpadButton_ZL}, {HidNpadButton_RightSR, HidNpadButton_ZR},
    {HidNpadButton_Plus, HidNpadButton_Plus}, {HidNpadButton_StickR, HidNpadButton_Minus}};
  if (style != NXP_LEFT && style != NXP_RIGHT) return bits;
  u32 out = 0;
  for (int i = 0; i < 12; i++)
  {
    const u32 *m = style == NXP_LEFT ? left[i] : right[i];
    if ((u32)bits & m[0]) out |= m[1];
  }
  return (int)out;
}

static bool nxp_chord(int style, int bits)
{
  u32 all = style == NXP_LEFT ? HidNpadButton_LeftSL | HidNpadButton_LeftSR | HidNpadButton_StickL
          : style == NXP_RIGHT ? HidNpadButton_RightSL | HidNpadButton_RightSR | HidNpadButton_StickR
                               : HidNpadButton_StickL | HidNpadButton_StickR;
  return ((u32)bits & all) == all;
}

/* Blocks until the player closes it. */
static int nxp_open(void)
{
  HidLaControllerSupportArg arg;
  HidLaControllerSupportResultInfo info;
  padConfigureInput(1, HidNpadStyleSet_NpadStandard); /* SDL asked for 8 */
  hidSetNpadJoyHoldType(HidNpadJoyHoldType_Horizontal);
  hidLaCreateControllerSupportArg(&arg);
  arg.hdr.player_count_min = 1;
  arg.hdr.player_count_max = 1;
  arg.hdr.enable_single_mode = 1; /* one player with any controller, handheld mode too */
  __hxcpp_enter_gc_free_zone();
  Result rc = hidLaShowControllerSupport(&info, &arg);
  __hxcpp_exit_gc_free_zone();
  return (int)rc;
}
')
class NXPads
{
  static final NAMES:Array<String> = ['none', 'one Joy-Con of a pair', 'handheld', 'Pro Controller', 'Joy-Con pair', 'Joy-Con (L)', 'Joy-Con (R)'];

  /** Docking or taking a Joy-Con off drops every controller for a moment: that is not a lost one. */
  static inline final LOST_SECONDS:Float = 2;

  static inline final CHORD_SECONDS:Float = 0.5;

  /** The system moves the controllers around while its screen closes. */
  static inline final REST_SECONDS:Float = 3;

  static var style:Int = -1;
  static var held:Int = 0;
  static var lostAt:Float = -1;
  static var chordAt:Float = -1;
  static var closedAt:Float = -10;
  static var lastUpdate:Float = 0;
  static var openIn:Int = 0;

  /** The buttons libnx read, as those of a whole controller. */
  public static function map(bits:Int):Int
  {
    return untyped __cpp__('nxp_map(nxp_style(), {0})', bits);
  }

  /** One Joy-Con held sideways. */
  public static function isSingle():Bool
  {
    return untyped __cpp__('nxp_style() >= NXP_LEFT');
  }

  /** Once per frame, with the buttons held as libnx reads them. */
  public static function update(buttons:Int):Void
  {
    held = buttons;
    var now:Float = haxe.Timer.stamp();
    var current:Int = untyped __cpp__('nxp_style()');
    if (current != style)
    {
      var styles:Int = untyped __cpp__('(int)hidGetNpadStyleSet(HidNpadIdType_No1)');
      var type:Int = untyped __cpp__('(int)__real_hidGetNpadDeviceType(HidNpadIdType_No1)');
      NXDeepTrace.writeEntry('PAD', 'Controller: ${NAMES[current]} (styles 0x${StringTools.hex(styles)}, type 0x${StringTools.hex(type)})');
      // One Joy-Con of a pair lacks half of the buttons: the player chooses how to hold it.
      lostAt = (current == 1 || (current == 0 && style > 0)) ? now : -1;
      style = current;
    }
    // Coming back from sleep: the controllers need a moment to connect again.
    if (lostAt >= 0 && now - lastUpdate > 1) lostAt = now;
    lastUpdate = now;

    if (openIn > 0)
    {
      if (--openIn == 0) open();
      return;
    }
    if (now - closedAt < REST_SECONDS || nx.NXAutoTest.isActive()) return;

    if (!untyped __cpp__('nxp_chord({0}, {1})', style, held)) chordAt = -1;
    else if (chordAt < 0) chordAt = now;

    if (lostAt >= 0 && now - lostAt > LOST_SECONDS) request('controller lost');
    else if (chordAt >= 0 && now - chordAt > CHORD_SECONDS) request('asked by the player');
  }

  static function request(why:String):Void
  {
    NXDeepTrace.writeEntry('PAD', 'Controller screen: $why');
    lostAt = chordAt = -1;
    var ps = funkin.play.PlayState.instance;
    if (ps != null && flixel.FlxG.state == ps && ps.subState == null) @:privateAccess ps.pause();
    openIn = 3; // the pause menu gets drawn before the game stops
  }

  static function open():Void
  {
    var rc:Int = untyped __cpp__('nxp_open()');
    closedAt = lastUpdate = haxe.Timer.stamp();
    NXDeepTrace.writeEntry('PAD', 'Controller screen closed: 0x${StringTools.hex(rc)} (0x5D59: cancelled)');
  }
}
#end
