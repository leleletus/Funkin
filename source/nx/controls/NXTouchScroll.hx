package nx.controls;

#if switch
import flixel.FlxCamera;
import flixel.FlxObject;
import flixel.math.FlxMath;
import funkin.ui.MenuList;
import funkin.util.TouchUtil;

/**
 * A long list of options moved with the finger, like the songs of Freeplay: the page goes with it and keeps going when it
 * is thrown. The chosen entry only changes when it would leave the screen. With the buttons the camera follows the chosen
 * entry again, as always. A list that fits in the screen does not move.
 */
class NXTouchScroll<T:MenuListItem>
{
  /** Further than this it is a drag, not a tap. */
  static inline var TAP:Float = 18;

  /** How fast a thrown list slows down, and the speeds (pixels per second) where it starts and stops. */
  static inline var FRICTION:Float = 3;

  static inline var SLOWEST:Float = 25;
  static inline var FASTEST:Float = 5000;

  static inline var ITEM_HEIGHT:Float = 70;

  /** Whether a finger moves a list: what it goes sideways is not for the value of the chosen entry. */
  public static var scrolling(default, null):Bool = false;

  /** The finger down has moved the list, or stopped it: it is not a tap. */
  public var caught(default, null):Bool = false;

  final list:MenuTypedList<T>;
  final camera:FlxCamera;
  final follow:FlxObject;
  final margin:Float;
  final columns:Int;

  var finger:Int = -1;
  var startX:Float = 0;
  var startY:Float = 0;
  var lastY:Float = 0;
  var sideways:Bool = false;
  var velocity:Float = 0;

  /** `margin`: what stays free under the last entry, and under the chosen one while the page moves. */
  public function new(list:MenuTypedList<T>, camera:FlxCamera, follow:FlxObject, margin:Float, columns:Int = 1)
  {
    this.list = list;
    this.camera = camera;
    this.follow = follow;
    this.margin = margin;
    this.columns = columns;
  }

  public function update(elapsed:Float):Void
  {
    if (!list.enabled || !NXTouch.usingTouch())
    {
      release();
      return;
    }

    var touch = TouchUtil.touch;
    if (touch == null || !touch.pressed)
    {
      finger = -1;
      scrolling = false;
      if (velocity == 0) return;
      move(-velocity * elapsed);
      velocity *= Math.exp(-FRICTION * elapsed);
      if (Math.abs(velocity) < SLOWEST) velocity = 0;
      return;
    }

    var place = touch.getViewPosition();
    var x:Float = place.x;
    var y:Float = place.y;
    place.put();

    if (touch.touchPointID != finger)
    {
      finger = touch.touchPointID;
      startX = x;
      startY = lastY = y;
      scrolling = sideways = false;
      caught = velocity != 0;
      velocity = 0;
      camera.target = null;
      return;
    }

    if (!scrolling && !sideways)
    {
      var movedX:Float = Math.abs(x - startX);
      var movedY:Float = Math.abs(y - startY);
      if (Math.max(movedX, movedY) < TAP) return;
      if (movedX > movedY) sideways = true;
      else
      {
        scrolling = caught = true;
        lastY = y;
      }
    }
    if (!scrolling || elapsed <= 0) return;

    velocity = FlxMath.bound(FlxMath.lerp(velocity, (y - lastY) / elapsed, 0.35), -FASTEST, FASTEST);
    move(lastY - y);
    lastY = y;
  }

  /** Back to the camera that follows the chosen entry, from where it is. */
  public function release():Void
  {
    velocity = 0;
    finger = -1;
    scrolling = caught = false;
    if (camera.target != null) return;
    @:privateAccess camera._scrollTarget.copyFrom(camera.scroll);
    camera.target = follow;
  }

  /** Whether the page stays where the finger left it. */
  public inline function isHeld():Bool
    return camera.target == null;

  function move(distance:Float):Void
  {
    var last:T = list.members[list.length - 1];
    var end:Float = Math.max(0, last.y + ITEM_HEIGHT + margin - camera.height);
    var wanted:Float = camera.scroll.y + distance;
    camera.scroll.y = FlxMath.bound(wanted, 0, end);
    // At an end there is nothing left to throw.
    if (wanted != camera.scroll.y && !scrolling) velocity = 0;
    keepOnScreen();
  }

  function keepOnScreen():Void
  {
    var index:Int = list.selectedIndex;
    var y:Float = list.members[index].y - camera.scroll.y;
    var lowest:Float = camera.height - margin - ITEM_HEIGHT + 1;
    var step:Int = y < 0 ? columns : y > lowest ? -columns : 0;
    if (step == 0) return;

    var i:Int = index + step;
    while (i >= 0 && i < list.length)
    {
      y = list.members[i].y - camera.scroll.y;
      if (list.members[i].available && (step > 0 ? y >= 0 : y <= lowest))
      {
        list.selectItem(i);
        return;
      }
      i += step;
    }
  }
}
#end
