package nx.installer;

import openfl.display.Bitmap;
import openfl.display.BitmapData;
import openfl.display.Stage;

/**
 * The installer and update screens on the console: nx_screens.h draws them in software (same look as the other leleletus
 * ports, see kit/lnx_ui.h) and this class shows the picture on the stage. English, or Spanish when the console is in
 * Spanish; the font is the console's own, or the Noto Sans of the RomFS if the console doesn't give it.
 */
@:buildXml("<files id='haxe'><compilerflag value='-I${NX_INSTALLER_DIR}'/></files>")
@:cppFileCode('
#include <switch.h>
#include <stdlib.h>
#define LNX_UI_IMPLEMENTATION
#include "nx_screens.h"

static int nxscr_pl = 0;
static void *nxscr_file = NULL;

static int nxscr_spanish(void)
{
  u64 code = 0;
  SetLanguage language = SetLanguage_ENUS;
  if (R_FAILED(setInitialize())) return 0;
  if (R_SUCCEEDED(setGetSystemLanguage(&code))) setMakeLanguage(code, &language);
  setExit();
  return language == SetLanguage_ES || language == SetLanguage_ES419;
}

/* 0 = no font, 1 = the console\'s, 2 = Noto Sans. Loaded in memory: NXUpdater unmounts the RomFS. */
static int nxscr_open(const char *version, int test_build)
{
  int spanish = nxscr_spanish();
  PlFontData font;
  if (!nxscr_pl) nxscr_pl = R_SUCCEEDED(plInitialize(PlServiceType_User));
  if (nxscr_pl && R_SUCCEEDED(plGetSharedFontByType(&font, PlSharedFontType_Standard)) && nxs_init(font.address, spanish, version, test_build) == 0) return 1;
  FILE *f = fopen("romfs:/assets/fonts/NotoSans-Regular.ttf", "rb");
  if (!f) return 0;
  fseek(f, 0, SEEK_END);
  long size = ftell(f);
  fseek(f, 0, SEEK_SET);
  free(nxscr_file);
  nxscr_file = size > 0 ? malloc((size_t)size) : NULL;
  int ok = nxscr_file && fread(nxscr_file, 1, (size_t)size, f) == (size_t)size;
  fclose(f);
  return ok && nxs_init(nxscr_file, spanish, version, test_build) == 0 ? 2 : 0;
}

static void nxscr_close(void)
{
  if (nxscr_pl) plExit();
  nxscr_pl = 0;
  free(nxscr_file);
  nxscr_file = NULL;
}
')
class NXScreens
{
  static inline final WIDTH:Int = 1280;
  static inline final HEIGHT:Int = 720;

  // The order of the enum in nx_screens.h.
  public static inline final FILES_READY:Int = 0;
  public static inline final FILES_FAILED:Int = 1;
  public static inline final FILES_LIMITED:Int = 2;
  public static inline final FILES_CLOCK:Int = 3;
  public static inline final FILES_STOPPED:Int = 4;
  public static inline final UPDATED:Int = 5;
  public static inline final UPDATE_FAILED:Int = 6;
  public static inline final UPDATE_CANCELLED:Int = 7;
  public static inline final UPDATE_NOT_INSTALLED:Int = 8;

  static var image:Null<Bitmap> = null;
  static var pixels:Null<haxe.io.Bytes> = null;

  /** `version`: the port version shown in the title band ('' = unknown). */
  public static function open(stage:Stage, version:String):Void
  {
    if (image != null) return;
    var test:Int = #if NX_DEV_TOOLS 1 #else 0 #end;
    var font:Int = untyped __cpp__('nxscr_open({0}.utf8_str(), {1})', version, test);
    NXInstaller.log('screen: font ${font == 1 ? "of the console" : font == 2 ? "Noto Sans" : "NONE"}');
    pixels = haxe.io.Bytes.alloc(WIDTH * HEIGHT * 4);
    image = new Bitmap(new BitmapData(WIDTH, HEIGHT, false, 0));
    stage.addChild(image);
  }

  public static function close():Void
  {
    if (image == null) return;
    if (image.parent != null) image.parent.removeChild(image);
    image.bitmapData.dispose();
    image = null;
    pixels = null;
    untyped __cpp__('nxscr_close()');
  }

  /** Puts what nx_screens.h just drew on the stage. */
  static function present():Void
  {
    if (image == null) return;
    var data:haxe.io.BytesData = pixels.getData();
    untyped __cpp__('memcpy(&{0}[0], nxs_px, sizeof(nxs_px))', data);
    var bitmap:BitmapData = image.bitmapData;
    bitmap.image.setPixels(new lime.math.Rectangle(0, 0, WIDTH, HEIGHT), pixels, lime.graphics.PixelFormat.RGBA32);
    image.bitmapData = bitmap; // marks the stage to be drawn again
  }

  public static function filesNeeded(size:String, space:String, files:Int, total:Int, online:Bool):Void
  {
    untyped __cpp__('nxs_files_needed({0}.utf8_str(), {1}.utf8_str(), {2}, {3}, {4})', size, space, files, total, online);
    present();
  }

  public static function pcSteps(gameVersion:String):Void
  {
    untyped __cpp__('nxs_pc_steps({0}.utf8_str())', gameVersion);
    present();
  }

  public static function filesProgress(done:String, all:String, files:Int, total:Int, speed:String, left:String, current:String, waiting:Int, limited:Bool,
      fraction:Float, stopping:Bool):Void
  {
    untyped __cpp__('nxs_files_progress({0}.utf8_str(), {1}.utf8_str(), {2}, {3}, {4}.utf8_str(), {5}.utf8_str(), {6}.utf8_str(), {7}, {8}, {9}, {10})', done,
      all, files, total, speed, left, current, waiting, limited, fraction, stopping);
    present();
  }

  public static function updateOffer(version:String, current:String, asset:String, size:String, notes:String):Void
  {
    var test:Int = #if NX_DEV_TOOLS 1 #else 0 #end;
    untyped __cpp__('nxs_update_offer({0}.utf8_str(), {1}.utf8_str(), {2}.utf8_str(), {3}.utf8_str(), {4}.utf8_str(), {5})', version, current, asset, size, notes, test);
    present();
  }

  public static function updateProgress(version:String, done:String, all:String, speed:String, waiting:Int, fraction:Float, stopping:Bool):Void
  {
    untyped __cpp__('nxs_update_progress({0}.utf8_str(), {1}.utf8_str(), {2}.utf8_str(), {3}.utf8_str(), {4}, {5}, {6})', version, done, all, speed, waiting,
      fraction, stopping);
    present();
  }

  /** `kind`: one of the constants above; `detail`: the installed version, or the error. */
  public static function result(kind:Int, detail:String = ''):Void
  {
    untyped __cpp__('nxs_result({0}, {1}.utf8_str())', kind, detail);
    present();
  }
}
