package nx.controls;

#if switch
import lime.ui.Touch;

/** A finger on the panel. */
private class Contact
{
  /** The id the console gives it. */
  public var finger:Int;

  /** The touch lime, OpenFL and flixel see; its id is the lowest one free. */
  public var touch:Touch;

  /** Where the finger is now and where the game was last told it is, in the pixels of the panel (1280x720). */
  public var x:Int;

  public var y:Int;
  public var sentX:Int;
  public var sentY:Int;

  /** The update it started in. */
  public var update:Int;

  /** Whether a sample without the "just started" mark was seen, so the next mark is another finger. */
  public var settled:Bool = false;

  public function new(finger:Int, x:Int, y:Int, update:Int)
  {
    this.finger = finger;
    this.x = sentX = x;
    this.y = sentY = y;
    this.update = update;
  }
}

/**
 * Reads the fingers from the console and gives them to lime. SDL's own driver uses the position of a finger in the list
 * as its id, so with two fingers it mixes them up when the first one is lifted (INC-52). This one follows each finger by
 * the id of the console, reads every sample since the last update (a tap shorter than an image is not lost) and never
 * starts and ends a touch in the same update.
 */
@:buildXml("<files id='haxe'><compilerflag value='-I${DEVKITPRO}/portlibs/switch/include'/></files>")
@:cppFileCode('
#include <switch.h>
#include <SDL2/SDL.h>

// Newest first, like the console gives them.
static HidTouchScreenState nx_touchStates[17];

static void nx_touchTakeOver()
{
  SDL_EventState(SDL_FINGERDOWN, SDL_IGNORE);
  SDL_EventState(SDL_FINGERUP, SDL_IGNORE);
  SDL_EventState(SDL_FINGERMOTION, SDL_IGNORE);
  SDL_SetHintWithPriority(SDL_HINT_TOUCH_MOUSE_EVENTS, "0", SDL_HINT_OVERRIDE);
}

static int nx_touchRead() { return (int)hidGetTouchScreenStates(nx_touchStates, 17); }
static double nx_touchNumber(int i) { return (double)nx_touchStates[i].sampling_number; }
static int nx_touchCount(int i)
{
  int n = nx_touchStates[i].count;
  return n < 0 ? 0 : n > 16 ? 16 : n;
}
static int nx_touchField(int i, int j, int field)
{
  const HidTouchState& t = nx_touchStates[i].touches[j];
  return field == 0 ? (int)t.finger_id : field == 1 ? (int)t.x : field == 2 ? (int)t.y : (int)t.attributes;
}
')
class NXTouchReader
{
  static inline final WIDTH:Int = 1280;
  static inline final HEIGHT:Int = 720;

  // HidTouchAttribute.
  static inline final START:Int = 1;
  static inline final END:Int = 2;

  /** Without updates for this long (seconds) what was on the screen no longer counts. */
  static inline final MAX_GAP:Float = 1;

  static var contacts:Array<Contact> = [];

  /** Ended in the update they started in: the game hears it in the next one. */
  static var pending:Array<Contact> = [];

  /** Fingers that were already down when the reading started: they do nothing until they are lifted. */
  static var ignored:Array<Int> = [];

  /** Ids in use, and the ones set free in this update, which are not given again until the next. */
  static var usedIds:Int = 0;

  static var freedIds:Int = 0;

  static var lastNumber:Float = -1;
  static var lastTime:Float = 0;
  static var updates:Int = 0;

  /** Totals for the log of the test builds. */
  public static var started(default, null):Int = 0;

  public static var ended(default, null):Int = 0;
  public static var lostSamples(default, null):Int = 0;

  /** From now on SDL does not send fingers, neither as touches nor as a mouse. */
  public static function init():Void
  {
    untyped __cpp__('nx_touchTakeOver()');
  }

  /** Fingers down right now. */
  public static inline function count():Int
    return contacts.length;

  /** Once per update of the game, before flixel's. With `active` off every finger is lifted and nothing is read. */
  public static function update(active:Bool):Void
  {
    if (!active)
    {
      if (contacts.length > 0 || pending.length > 0) releaseAll();
      lastNumber = -1;
      return;
    }

    updates++;
    freedIds = 0;
    var now:Float = haxe.Timer.stamp();
    if (now - lastTime > MAX_GAP) lastNumber = -1;
    lastTime = now;

    if (pending.length > 0)
    {
      var held = pending;
      pending = [];
      for (contact in held) end(contact);
    }

    #if NX_DEV_TOOLS
    if (testFingers != null)
    {
      readTestFingers();
      sendMoves();
      return;
    }
    #end

    var total:Int = untyped __cpp__('nx_touchRead()');
    if (total <= 0) return;
    process(total);
    sendMoves();
  }

  // What the buffer of samples holds; the tests put their own in its place.
  static inline function numberOf(i:Int):Float
    return #if NX_DEV_TOOLS testSamples != null ? testSamples[i].number : #end untyped __cpp__('nx_touchNumber({0})', i);

  static inline function countOf(i:Int):Int
    return #if NX_DEV_TOOLS testSamples != null ? Std.int(testSamples[i].touches.length / 4) : #end untyped __cpp__('nx_touchCount({0})', i);

  static inline function fieldOf(i:Int, j:Int, field:Int):Int
    return #if NX_DEV_TOOLS testSamples != null ? testSamples[i].touches[j * 4 + field] : #end untyped __cpp__('nx_touchField({0}, {1}, {2})', i, j, field);

  static function process(total:Int):Void
  {
    var newest:Float = numberOf(0);
    if (lastNumber >= 0 && newest < lastNumber) lastNumber = -1;

    if (lastNumber < 0)
    {
      for (contact in contacts.copy()) finish(contact);
      ignored = [];
      for (j in 0...countOf(0)) if (fieldOf(0, j, 3) & END == 0) ignored.push(fieldOf(0, j, 0));
      lastNumber = newest;
      return;
    }

    var lost:Bool = newest - lastNumber > total;
    if (lost) lostSamples += Std.int(newest - lastNumber) - total;
    var i:Int = total;
    var first:Bool = true;
    while (i-- > 0)
    {
      if (numberOf(i) <= lastNumber) continue;
      sample(i, lost && first);
      first = false;
    }
    lastNumber = newest;
  }

  static function sample(i:Int, resync:Bool):Void
  {
    var fingers:Int = countOf(i);
    inline function present(finger:Int):Bool
    {
      var found:Bool = false;
      for (j in 0...fingers) if (fieldOf(i, j, 0) == finger) found = true;
      return found;
    }

    var c:Int = contacts.length;
    while (c-- > 0) if (!present(contacts[c].finger)) finish(contacts[c]);
    c = ignored.length;
    while (c-- > 0) if (!present(ignored[c])) ignored.splice(c, 1);

    for (j in 0...fingers)
    {
      var finger:Int = fieldOf(i, j, 0);
      var x:Int = fieldOf(i, j, 1);
      var y:Int = fieldOf(i, j, 2);
      var marks:Int = fieldOf(i, j, 3);

      if (ignored.length > 0 && ignored.contains(finger))
      {
        // "Just started" again: it was lifted in between, this is another finger with the same id.
        if (marks & (START | END) != 0) ignored.remove(finger);
        if (marks & START == 0) continue;
      }

      var contact:Null<Contact> = null;
      for (other in contacts) if (other.finger == finger) contact = other;

      if (contact != null && marks & START != 0 && contact.settled)
      {
        finish(contact);
        contact = null;
      }
      if (contact == null)
      {
        // The last sample of a finger already lifted.
        if (marks & END != 0 && marks & START == 0 && !resync) continue;
        contact = start(finger, x, y);
        if (contact == null) continue;
      }
      else
      {
        contact.x = x;
        contact.y = y;
      }
      if (marks & START == 0) contact.settled = true;
      if (marks & END != 0) finish(contact);
    }
  }

  static function start(finger:Int, x:Int, y:Int):Null<Contact>
  {
    var id:Int = 0;
    while (id < 16 && (usedIds | freedIds) & (1 << id) != 0) id++;
    if (id == 16) return null;
    usedIds |= 1 << id;

    var contact = new Contact(finger, x, y, updates);
    contact.touch = new Touch(x / WIDTH, y / HEIGHT, id, 0, 0, 1, 1);
    contacts.push(contact);
    started++;
    send(Touch.onStart, contact.touch);
    return contact;
  }

  static function move(contact:Contact):Void
  {
    if (contact.x == contact.sentX && contact.y == contact.sentY) return;
    var touch = contact.touch;
    touch.dx = (contact.x - contact.sentX) / WIDTH;
    touch.dy = (contact.y - contact.sentY) / HEIGHT;
    touch.x = contact.x / WIDTH;
    touch.y = contact.y / HEIGHT;
    contact.sentX = contact.x;
    contact.sentY = contact.y;
    send(Touch.onMove, touch);
  }

  /** One move per finger and update, to where it is now. */
  static function sendMoves():Void
  {
    for (contact in contacts) move(contact);
  }

  static function finish(contact:Contact):Void
  {
    contacts.remove(contact);
    move(contact);
    if (contact.update == updates) pending.push(contact);
    else
      end(contact);
  }

  static function end(contact:Contact):Void
  {
    var bit:Int = 1 << contact.touch.id;
    usedIds &= ~bit;
    freedIds |= bit;
    ended++;
    send(Touch.onEnd, contact.touch);
  }

  static function releaseAll():Void
  {
    var all = contacts.concat(pending);
    contacts = [];
    pending = [];
    for (contact in all) end(contact);
    freedIds = 0;
  }

  /** An error in who listens must not leave the reader with a finger half registered. */
  static function send(event:lime.app.Event<Touch->Void>, touch:Touch):Void
  {
    try
    {
      event.dispatch(touch);
    }
    catch (e:haxe.Exception)
    {
      trace('[TOUCH] error in a touch handler: ${e.details()}');
    }
  }

  #if NX_DEV_TOOLS
  /** Tests: the fingers that are down ([id, x, y] of each), in place of the panel's; null = read the panel. */
  public static var testFingers:Null<Array<Array<Int>>> = null;

  /** Tests: samples in place of the console's, newest first; `touches` has finger, x, y and marks of each one. */
  static var testSamples:Null<Array<{number:Float, touches:Array<Int>}>> = null;

  static function readTestFingers():Void
  {
    var touches:Array<Int> = [];
    for (finger in testFingers) for (value in [finger[0], finger[1], finger[2], 0]) touches.push(value);
    testSamples = [{number: lastNumber < 0 ? 1 : lastNumber + 1, touches: touches}];
    process(1);
    testSamples = null;
  }

  /**
   * Plays lists of samples through the reader and compares what comes out ("+" start, "-" end, "m" move, with the id).
   * Returns the lines of the ones that differ.
   */
  public static function selfTest():Array<String>
  {
    var wrong:Array<String> = [];
    var got:Array<String> = [];
    var onStart = (t:Touch) -> got.push('+${t.id}');
    var onMove = (t:Touch) -> got.push('m${t.id}');
    var onEnd = (t:Touch) -> got.push('-${t.id}');

    // Each case: updates, each with its samples (oldest first), each with finger, x, y, marks.
    function play(name:String, steps:Array<Array<Array<Int>>>, expected:String):Void
    {
      releaseAll();
      got = [];
      var number:Float = 1;
      var buffer:Array<{number:Float, touches:Array<Int>}> = [{number: number, touches: []}];
      lastNumber = 1;
      ignored = [];
      var out:Array<String> = [];
      for (step in steps)
      {
        for (touches in step)
        {
          buffer.unshift({number: ++number, touches: touches});
          if (buffer.length > 17) buffer.pop();
        }
        got = [];
        updates++;
        freedIds = 0;
        var held = pending;
        pending = [];
        for (contact in held) end(contact);
        testSamples = buffer;
        process(buffer.length);
        sendMoves();
        testSamples = null;
        out.push(got.join(''));
      }
      var result:String = out.join(' ');
      if (result != expected) wrong.push('$name: "$result", expected "$expected"');
      releaseAll();
    }

    // Only this test hears these touches, not the game.
    var saved = [Touch.onStart, Touch.onMove, Touch.onEnd];
    Touch.onStart = new lime.app.Event<Touch->Void>();
    Touch.onMove = new lime.app.Event<Touch->Void>();
    Touch.onEnd = new lime.app.Event<Touch->Void>();
    Touch.onStart.add(onStart);
    Touch.onMove.add(onMove);
    Touch.onEnd.add(onEnd);

    play('one finger', [[[0, 10, 10, 1]], [[0, 10, 10, 0]], [[0, 20, 10, 0]], [[]], [[]]], '+0  m0 -0 ');
    play('first of two lifted', [[[0, 10, 10, 1]], [[0, 10, 10, 0, 1, 90, 90, 1]], [[1, 90, 90, 0]], [[1, 95, 90, 0]], [[]]], '+0 +1 -0 m1 -1');
    play('lift and land in one sample', [[[1, 10, 10, 0]], [[2, 50, 50, 0]], [[]]], '+0 -0+1 -1');
    play('tap of one sample', [[[], [0, 10, 10, 1], [], []], [[]], [[]]], '+0 -0 ');
    play('tap with its end mark', [[[0, 10, 10, 1], [0, 10, 10, 2], []], [[]]], '+0 -0');
    play('same id, another finger', [[[0, 10, 10, 1]], [[0, 10, 10, 0]], [[0, 80, 80, 1]], [[0, 80, 80, 0]], [[]]], '+0  -0+1  -1');
    play('long hitch', [[[0, 10, 10, 1]], [for (i in 0...30) i < 5 ? [] : [1, 70, 70, 0]], [[]]], '+0 -0+1 -1');
    play('two taps in one update', [[[0, 10, 10, 1], [], [0, 10, 10, 1], []], [[]], [[]]], '+0+1 -0-1 ');
    play('four fingers', [
      [[0, 1, 1, 1, 1, 2, 2, 1, 2, 3, 3, 1, 3, 4, 4, 1]],
      [[1, 2, 2, 0, 3, 4, 4, 0]],
      [[3, 4, 4, 0]],
      [[]]
    ], '+0+1+2+3 -2-0 -1 -3');

    Touch.onStart = saved[0];
    Touch.onMove = saved[1];
    Touch.onEnd = saved[2];
    lastNumber = -1;
    ignored = [];
    return wrong;
  }
  #end
}
#end
