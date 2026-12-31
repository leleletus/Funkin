package nx.installer;

import lime.ui.Gamepad;
import lime.ui.GamepadButton;
import openfl.display.Stage;
import openfl.events.Event;
import openfl.events.KeyboardEvent;

/**
 * Asset installer of the asset-less Switch build (-DNX_SD_ASSETS), run by ApplicationMain before lime loads any
 * asset library:
 *
 * 1. prepare(): copies the lime manifests (and the code licence files) from RomFS to the SD card, where lime reads
 *    them with the SD card as root.
 * 2. run(): if the install state matches the manifest of this build, the game starts at once. Otherwise a quick
 *    check by file sizes; if something is missing, a screen offers to download it from The Funkin' Crew's official
 *    GitHub repository (raw.githubusercontent.com, the exact commit of this version), or to copy it from a computer.
 *    Every downloaded file is checked against the SHA-256 of the manifest before it takes its final name.
 * 3. When everything is in place, it asks to close and reopen the game, which then starts clean with the files of the
 *    SD card (relaunching through hbloader in the same process is not reliable on the console, see NXUpdater).
 *
 * Without internet, the same screen explains how to copy the files from a computer (a QR code opens docs/GAME_FILES.md).
 *
 * Native part: nx_install_core.h (manifest, checks, state) and nx_install_download.h (libcurl). Screens: NXScreens.
 */
@:buildXml("<files id='haxe'><compilerflag value='-I${NX_INSTALLER_DIR}'/></files>")
@:cppFileCode('
#include <switch.h>
#include "nx_install_download.h"

static nxi_manifest nxinst_manifest;
static nxi_check nxinst_check;
static nxd_progress nxinst_progress;
static int nxinst_loaded = 0;
static int nxinst_curl = 0;

static int nxinst_load(const char *file)
{
  if (nxinst_loaded) nxi_manifest_free(&nxinst_manifest);
  nxinst_loaded = nxi_manifest_load(file, &nxinst_manifest) == 0;
  return nxinst_loaded;
}

static int nxinst_state_ok(const char *root)
{
  nxi_state s;
  if (!nxinst_loaded || nxi_state_read(root, &s) != 0) return 0;
  return nxi_state_matches(&s, &nxinst_manifest);
}

static int nxinst_write_state(const char *root)
{
  nxi_state s;
  memset(&s, 0, sizeof(s));
  snprintf(s.commit, sizeof(s.commit), "%s", nxinst_manifest.commit);
  snprintf(s.manifest_sha256, sizeof(s.manifest_sha256), "%s", nxinst_manifest.manifest_sha256);
  s.complete = 1;
  s.files = nxinst_manifest.count;
  s.bytes = nxinst_manifest.total_bytes;
  return nxi_state_write(root, &s) == 0;
}

static void nxinst_download(const char *root)
{
  if (!nxinst_curl)
  {
    curl_global_init(CURL_GLOBAL_DEFAULT);
    nxinst_curl = 1;
  }
  appletSetAutoSleepDisabled(true);
  nxd_download(&nxinst_manifest, &nxinst_check, root, &nxinst_progress);
  appletSetAutoSleepDisabled(false);
}

/* 1 when the console says it is connected to the internet (nifm), 0 if not, -1 if it cannot tell. */
static int nxinst_online(void)
{
  NifmInternetConnectionType type;
  u32 strength = 0;
  NifmInternetConnectionStatus status;
  int result = -1;
  if (R_FAILED(nifmInitialize(NifmServiceType_User))) return -1;
  if (R_SUCCEEDED(nifmGetInternetConnectionStatus(&type, &strength, &status)))
    result = status == NifmInternetConnectionStatus_Connected ? 1 : 0;
  else
    result = 0; /* nifm answers with an error when there is no network at all (airplane mode) */
  nifmExit();
  return result;
}

')
@:allow(nx.installer)
class NXInstaller
{
  static inline final MANIFEST:String = 'romfs:/nx/assets-manifest.tsv';

  /**
   * Files the game needs next to "assets/" on the SD card: lime reads its manifests from ROOT + "manifest/", and
   * the "art" library points at the code licence and changelog.
   */
  public static function prepare():Void
  {
    var started:Float = haxe.Timer.stamp();
    var root:String = nx.NXAssetRoot.ROOT;
    mkdirs(root + 'manifest');
    for (name in sys.FileSystem.readDirectory('romfs:/manifest'))
    {
      copyIfChanged('romfs:/manifest/' + name, root + 'manifest/' + name);
    }
    for (name in ['LICENSE.md', 'CHANGELOG.md'])
    {
      if (sys.FileSystem.exists('romfs:/' + name)) copyIfChanged('romfs:/' + name, root + name);
    }
    log('boot: manifests ready on the SD card in ${ms(started)}');
  }

  static var stage:Stage;
  static var onReady:Void->Void;
  static var screenOpen:Bool = false;
  static var mode:String = '';
  static var neededFiles:Int = 0;
  static var neededBytes:Float = 0;

  /**
   * Calls `ready` at once if the game files are complete; otherwise shows the installer first.
   */
  public static function run(stage:Stage, start:Void->Void):Void
  {
    NXInstaller.stage = stage;
    // With the game files in place, the self-update check runs next (NXUpdater), then the game starts.
    var ready:Void->Void = () -> NXUpdater.run(stage, start);
    onReady = ready;
    registerRomfsFonts();
    var assets:String = assetsDir();
    var started:Float = haxe.Timer.stamp();
    var loaded:Bool = untyped __cpp__('nxinst_load({0}.utf8_str()) != 0', MANIFEST);
    if (!loaded)
    {
      // No manifest in this build: nothing to check (should not happen in a build packaged by package_sd_build.py).
      log('boot: no $MANIFEST in this build, starting without checks');
      ready();
      return;
    }
    var version:String = untyped __cpp__('::String(nxinst_manifest.version)');
    var commit:String = untyped __cpp__('::String(nxinst_manifest.commit)');
    var total:Int = untyped __cpp__('(int)nxinst_manifest.count');
    var totalBytes:Float = untyped __cpp__('(double)nxinst_manifest.total_bytes');
    log('boot: manifest v$version ${commit.substr(0, 9)}, $total files, ${formatBytes(totalBytes)} (loaded in ${ms(started)})');
    started = haxe.Timer.stamp();
    if (untyped __cpp__('nxinst_state_ok({0}.utf8_str()) != 0', assets))
    {
      log('boot: install state matches this version (${ms(started)}), starting the game');
      ready();
      return;
    }
    neededFiles = untyped __cpp__('(int)nxi_quick_check(&nxinst_manifest, {0}.utf8_str(), &nxinst_check)', assets);
    neededBytes = untyped __cpp__('(double)nxinst_check.bytes_needed');
    var missing:Int = untyped __cpp__('(int)nxinst_check.missing');
    log('boot: quick check by sizes in ${ms(started)}: $neededFiles files to fetch ($missing missing, ${neededFiles - missing} with another size), ${formatBytes(neededBytes)}');
    if (neededFiles == 0)
    {
      // Everything is there (copied from a computer, or a previous install): remember it and start.
      untyped __cpp__('nxinst_write_state({0}.utf8_str())', assets);
      log('boot: all files present, install state written, starting the game');
      ready();
      return;
    }
    showScreen();
    showOffer();
    #if NX_DEV_TOOLS
    // Test builds: installer_autostart=true in nx_devtools.cfg starts the download without input (Citron runs).
    var cfg:String = nx.NXAssetRoot.ROOT + 'nx_devtools.cfg';
    if (sys.FileSystem.exists(cfg) && ~/^installer_autostart\s*=\s*true\s*$/m.match(sys.io.File.getContent(cfg))) startDownload();
    #end
  }

  static function assetsDir():String
  {
    return nx.NXAssetRoot.ROOT + 'assets';
  }

  // ------------------------------------------------------------------ screen

  static function showScreen():Void
  {
    if (screenOpen) return;
    screenOpen = true;
    NXScreens.open(stage, NXUpdater.version());
    stage.addEventListener(Event.ENTER_FRAME, onFrame);
    stage.addEventListener(KeyboardEvent.KEY_DOWN, onKey);
    for (gamepad in Gamepad.devices)
      watchGamepad(gamepad);
    Gamepad.onConnect.add(watchGamepad);
  }

  /**
   * OpenFL's Noto fonts (SIL OFL) ship in the .nro's RomFS. lime registers them with a path under the asset root (the
   * SD card), where they don't exist; OpenFL skips a registered font that fails to load and takes the next one with the
   * same name, so these copies are used by the game (Switch has no system fonts), and the SD card gets no extra files.
   */
  static function registerRomfsFonts():Void
  {
    if (!sys.FileSystem.exists('romfs:/assets/fonts')) return;
    for (name in sys.FileSystem.readDirectory('romfs:/assets/fonts'))
    {
      try
      {
        // From memory: with a path, FreeType keeps the file open for the whole run, and NXUpdater unmounts the
        // RomFS before replacing the .nro; exit() would then close a file of a filesystem that no longer exists.
        var bytes:haxe.io.Bytes = sys.io.File.getBytes('romfs:/assets/fonts/' + name);
        var font:Null<openfl.text.Font> = openfl.text.Font.fromBytes(openfl.utils.ByteArray.fromBytes(bytes));
        if (font == null || font.fontName == null) continue;
        openfl.text.Font.registerFont(font);
      }
      catch (e:Dynamic)
      {
        log('fonts: could not load romfs:/assets/fonts/$name: $e');
      }
    }
  }

  /** False once the screen is gone (NXUpdater leaving it): the game then gets the buttons alone. */
  static var inputEnabled:Bool = true;

  /**
   * Removes the screen and stops listening to the buttons (when the game starts in the same run, after NXUpdater).
   */
  static function hideScreen():Void
  {
    if (!screenOpen) return;
    screenOpen = false;
    inputEnabled = false;
    stage.removeEventListener(Event.ENTER_FRAME, onFrame);
    stage.removeEventListener(KeyboardEvent.KEY_DOWN, onKey);
    Gamepad.onConnect.remove(watchGamepad);
    NXScreens.close();
  }

  static function watchGamepad(gamepad:Gamepad):Void
  {
    gamepad.onButtonDown.add(function(button:GamepadButton)
    {
      if (!inputEnabled) return;
      // SDL reports the Switch's right face button (A) as B, the bottom one (B) as A, the top one (X) as Y and
      // the left one (Y) as X.
      if (NXUpdater.active)
      {
        switch (button)
        {
          case GamepadButton.B: NXUpdater.onConfirm();
          case GamepadButton.A: NXUpdater.onLater();
          case GamepadButton.Y: NXUpdater.onSkip();
          default:
        }
        return;
      }
      switch (button)
      {
        case GamepadButton.B: onConfirm();
        case GamepadButton.A: onBack();
        case GamepadButton.X: onSteps();
        case GamepadButton.START: onExit();
        default:
      }
    });
  }

  static function onKey(event:KeyboardEvent):Void
  {
    if (!inputEnabled) return;
    if (NXUpdater.active)
    {
      if (event.keyCode == 13) NXUpdater.onConfirm(); // Enter
      else if (event.keyCode == 27) NXUpdater.onLater(); // Escape
      return;
    }
    if (event.keyCode == 13) onConfirm(); // Enter
    else if (event.keyCode == 27) onExit(); // Escape
    else if (event.keyCode == 89) onSteps(); // Y
    else if (event.keyCode == 66) onBack(); // B
  }

  static function isOnline():Bool
  {
    // -1 (the console cannot tell) counts as connected: the download itself will say.
    return untyped __cpp__('nxinst_online() != 0');
  }

  static function showOffer():Void
  {
    mode = 'offer';
    NXScreens.filesNeeded(formatBytes(neededBytes), formatBytes(neededBytes * 1.1 + 50 * 1024 * 1024), neededFiles,
      untyped __cpp__('(int)nxinst_manifest.count'), isOnline());
    NXUpdater.shot('files');
  }

  static function onConfirm():Void
  {
    if (mode == 'offer' || mode == 'failed') startDownload();
    else if (mode == 'restart') onExit();
  }

  /** The steps to copy the files from a computer. */
  static function onSteps():Void
  {
    if (mode != 'offer' && mode != 'failed') return;
    mode = 'steps';
    NXScreens.pcSteps(untyped __cpp__('::String(nxinst_manifest.version)'));
    NXUpdater.shot('steps');
  }

  static function onBack():Void
  {
    if (mode == 'steps') showOffer();
  }

  static function onExit():Void
  {
    if (mode == 'downloading')
    {
      untyped __cpp__('nxinst_progress.cancel = 1');
      return;
    }
    lime.system.System.exit(0);
  }

  static var downloadStarted:Float = 0;
  static var lastLoggedPercent:Int = -1;
  static var lastLoggedWait:Int = 0;
  /** When the progress was last drawn; drawing it every frame would take time from the download. */
  static var lastDrawn:Float = -1;

  static function startDownload():Void
  {
    if (!isOnline())
    {
      log('download: not started, the console is not connected to the internet (nifm)');
      showOffer();
      return;
    }
    mode = 'downloading';
    downloadStarted = haxe.Timer.stamp();
    lastLoggedPercent = -1;
    log('download: start, ${formatBytes(neededBytes)} in $neededFiles files from raw.githubusercontent.com');
    lastDrawn = -1;
    untyped __cpp__('memset((void *)&nxinst_progress, 0, sizeof(nxinst_progress))');
    var version:String = lime.app.Application.current.meta.get('version') ?? '?';
    untyped __cpp__('snprintf(nxinst_progress.user_agent, sizeof(nxinst_progress.user_agent), "FunkinNX-installer/%s", {0}.utf8_str())', version);
    var assets:String = assetsDir();
    sys.thread.Thread.create(function()
    {
      untyped __cpp__('hx::EnterGCFreeZone(); nxinst_download({0}.utf8_str()); hx::ExitGCFreeZone()', assets);
    });
  }

  static function onFrame(_:Event):Void
  {
    if (mode != 'downloading') return;
    var state:Int = untyped __cpp__('nxinst_progress.state');
    var done:Float = untyped __cpp__('(double)nxinst_progress.bytes_done');
    var total:Float = untyped __cpp__('(double)nxinst_progress.bytes_total');
    var filesDone:Int = untyped __cpp__('(int)nxinst_progress.files_done');
    var filesTotal:Int = untyped __cpp__('(int)nxinst_progress.files_total');
    var rate:Float = untyped __cpp__('nxinst_progress.bytes_per_second');
    var waiting:Int = untyped __cpp__('nxinst_progress.waiting_seconds');
    var current:String = untyped __cpp__('::String(nxinst_progress.current)');
    // Many small files come first, so neither bytes nor files alone give a fair estimate; average both fractions.
    var fraction:Float = total > 0 && filesTotal > 0 ? (done / total + filesDone / filesTotal) / 2 : 0;
    var now:Float = haxe.Timer.stamp();
    var elapsed:Float = now - downloadStarted;
    if (lastDrawn < 0 || now - lastDrawn >= 0.5)
    {
      lastDrawn = now;
      var status:Int = untyped __cpp__('(int)nxinst_progress.http_status');
      var stopping:Bool = untyped __cpp__('nxinst_progress.cancel != 0');
      var left:String = fraction > 0.02 && fraction < 1 ? formatTime(elapsed * (1 - fraction) / fraction) : '';
      NXScreens.filesProgress(formatBytes(done), formatBytes(total), filesDone, filesTotal, rate > 0 ? '${formatBytes(rate)}/s' : '', left, current, waiting,
        status == 429 || status == 403, total > 0 ? done / total : 0, stopping);
    }
    var percent:Int = total > 0 ? Std.int(done / total * 100) : 0;
    if (percent >= lastLoggedPercent + 5)
    {
      lastLoggedPercent = percent - percent % 5;
      log('download: $percent% ${formatBytes(done)}, $filesDone/$filesTotal files, ${formatBytes(rate)}/s, ${Math.round(haxe.Timer.stamp() - downloadStarted)} s');
    }
    if (waiting > 0 && lastLoggedWait == 0)
    {
      var error:String = untyped __cpp__('::String(nxinst_progress.error)');
      log('download: waiting ${waiting}s before retrying ($current): $error');
    }
    lastLoggedWait = waiting;

    if (state == 2) finish();
    else if (state == 3) failed();
    else if (state == 4) onStopped();
  }

  static function finish():Void
  {
    untyped __cpp__('nxinst_write_state({0}.utf8_str())', assetsDir());
    var rate:Float = untyped __cpp__('nxinst_progress.bytes_per_second');
    log('download: done in ${Math.round(haxe.Timer.stamp() - downloadStarted)} s (${formatBytes(rate)}/s average), install state written');
    // No relaunch through hbloader (envSetNextLoad): a .nro started that way in this same process crashed during its
    // start on the console (NXUpdater, 2026-12-10). The player opens the game again.
    log('install: asking to reopen the game');
    mode = 'restart';
    NXScreens.result(NXScreens.FILES_READY);
  }

  static function failed():Void
  {
    mode = 'failed';
    var error:String = untyped __cpp__('::String(nxinst_progress.error)');
    var status:Int = untyped __cpp__('(int)nxinst_progress.http_status');
    log('download: FAILED after ${Math.round(haxe.Timer.stamp() - downloadStarted)} s, HTTP $status: $error');
    var kind:Int = NXScreens.FILES_FAILED;
    if (status == 429 || status == 403) kind = NXScreens.FILES_LIMITED;
    else if (error.indexOf('SSL') != -1 || error.indexOf('certificate') != -1) kind = NXScreens.FILES_CLOCK;
    NXScreens.result(kind, error);
  }

  static function onStopped():Void
  {
    log('download: stopped by the player after ${Math.round(haxe.Timer.stamp() - downloadStarted)} s');
    mode = 'failed';
    NXScreens.result(NXScreens.FILES_STOPPED);
  }

  // ------------------------------------------------------------------ helpers

  /**
   * Test builds (NX_DEV_TOOLS) write every installer step to logs/installer.log with its time; public builds write
   * nothing (the installer runs before the game's own log exists).
   */
  static function log(message:String):Void
  {
    #if NX_DEV_TOOLS
    try
    {
      var dir:String = nx.NXAssetRoot.ROOT + 'logs';
      if (!sys.FileSystem.exists(dir)) sys.FileSystem.createDirectory(dir);
      var out = sys.io.File.append(dir + '/installer.log', false);
      out.writeString('[${DateTools.format(Date.now(), '%Y-%m-%d %H:%M:%S')}] $message\n');
      out.close();
    }
    catch (e:Dynamic) {}
    #end
  }

  static function ms(since:Float):String
  {
    return '${Math.round((haxe.Timer.stamp() - since) * 1000)} ms';
  }

  static function formatBytes(bytes:Float):String
  {
    if (bytes >= 1024 * 1024 * 1024) return '${Math.round(bytes / (1024 * 1024 * 1024) * 100) / 100} GB';
    if (bytes >= 1024 * 1024) return '${Math.round(bytes / (1024 * 1024) * 10) / 10} MB';
    return '${Math.round(bytes / 1024)} KB';
  }

  static function formatTime(seconds:Float):String
  {
    if (seconds >= 60) return '${Math.ceil(seconds / 60)} min';
    return '${Math.ceil(seconds)} s';
  }

  static function mkdirs(dir:String):Void
  {
    if (!sys.FileSystem.exists(dir)) sys.FileSystem.createDirectory(dir);
  }

  static function copyIfChanged(from:String, to:String):Void
  {
    var bytes:haxe.io.Bytes = sys.io.File.getBytes(from);
    if (sys.FileSystem.exists(to))
    {
      var current:haxe.io.Bytes = sys.io.File.getBytes(to);
      if (current.length == bytes.length && current.compare(bytes) == 0) return;
    }
    sys.io.File.saveBytes(to, bytes);
  }
}
