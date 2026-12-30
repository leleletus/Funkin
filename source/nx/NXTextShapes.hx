package nx;

#if switch
import haxe.ds.ObjectMap;
import haxe.ds.StringMap;
import lime.text.Font;
import openfl.text._internal.GlyphPosition;

/**
 * Remembers the glyph positions HarfBuzz gives for a text (INC-76).
 *
 * Every TextField has its own OpenFL TextLayout, which opens the font in HarfBuzz again and shapes the text from
 * scratch, 3-4 ms each time on Switch 1. Freeplay makes four per song (two copies of a placeholder and two of the
 * title): 0.65 s of the 3 s it took to open. The result only depends on the font, the size and the text, so the
 * second TextLayout that asks for the same gets a copy (OpenFL removes elements from the array it receives).
 * Used by nx.macro.NXLibraryPatches.textShapes.
 */
class NXTextShapes
{
  /** Test builds: `text_shapes=false` in nx_devtools.cfg, to compare. */
  public static var enabled:Bool = true;

  static inline final MAX_TEXTS:Int = 600;
  // Scores and timers change every frame: long texts and endless new ones are not worth keeping.
  static inline final MAX_LENGTH:Int = 64;

  static var fonts:ObjectMap<Font, StringMap<Array<GlyphPosition>>> = new ObjectMap();
  static var count:Int = 0;

  public static function get(font:Font, key:String):Null<Array<GlyphPosition>>
  {
    var texts = fonts.get(font);
    if (texts == null) return null;
    var positions = texts.get(key);
    return positions == null ? null : positions.copy();
  }

  public static function put(font:Font, key:String, text:String, positions:Array<GlyphPosition>):Void
  {
    if (text.length > MAX_LENGTH || positions.length == 0) return;
    if (count >= MAX_TEXTS)
    {
      fonts = new ObjectMap();
      count = 0;
    }
    var texts = fonts.get(font);
    if (texts == null)
    {
      texts = new StringMap();
      fonts.set(font, texts);
    }
    if (!texts.exists(key)) count++;
    texts.set(key, positions.copy());
  }
}
#end
