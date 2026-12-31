package nx.installer;

import openfl.display.Stage;
import openfl.events.Event;

/**
 * Self-update of the Switch port, run at boot right after the asset installer (NXInstaller) and before the game:
 *
 * 1. The build knows its own version and repository (romfs:/nx/release.txt, written by package_sd_build.py). Test
 *    builds carry the version of the last tag, so they also hear about newer releases; the offer warns that the update
 *    is the public build, without the test options. Automated tests (autotest.cfg) skip the check.
 * 2. If the console is online (nifm), it asks GitHub's API for the latest release (at most 6 s; no internet or no
 *    answer: the game starts as usual).
 * 3. When that release is newer, a screen shows its version and notes: [A] update now, [B] later, [X] skip this
 *    version (remembered in update.cfg).
 * 4. Funkin.nro is downloaded to "<nro>.new" and checked against the SHA-256 GitHub publishes for it (the asset's
 *    "digest", or a Funkin.nro.sha256 asset); only then it replaces the running .nro (kept as "<nro>.old" until the
 *    next launch) and the player closes the game; the next launch runs the new one. Saves, settings, mods and the
 *    game files are not touched.
 *
 * Native part: nx_update.h (on top of the installer's downloader).
 */
@:buildXml("<files id='haxe'><compilerflag value='-I${NX_INSTALLER_DIR}'/></files>")
@:cppFileCode('
#include <switch.h>
#include "nx_update.h"

/* The release asset of this build: the Switch 2 build (tools/nx-tools/switch2) updates from its own .nro, so a Switch 1
   console never downloads the Switch 2 build or the other way round. A release without that asset offers nothing. */
#if defined(__SWITCH2__)
static const char *nxupd_asset = "Funkin-Switch2.nro";
#else
static const char *nxupd_asset = "Funkin.nro";
#endif

static nxd_progress nxupd_progress;
static char nxupd_reply[524288];
static char nxupd_sha[256];
static volatile int nxupd_check = 0; /* 0 idle, 1 running, 2 answered, 3 failed */
static volatile long nxupd_status = 0;
static char nxupd_url[1024];
static char nxupd_sha_url[1024];
static char nxupd_dest[1024];
static char nxupd_user_agent[96];
static char nxupd_hex[65];
static uint64_t nxupd_size = 0;
static int nxupd_curl = 0;

static void nxupd_curl_init(void)
{
  if (!nxupd_curl)
  {
    curl_global_init(CURL_GLOBAL_DEFAULT);
    nxupd_curl = 1;
  }
}

static void nxupd_check_run(void)
{
  long status = 0;
  long n;
  nxupd_curl_init();
  n = nxu_get(nxupd_url, nxupd_user_agent, 6, nxupd_reply, sizeof(nxupd_reply), &status);
  nxupd_status = status;
  nxupd_check = (n > 0 && status == 200) ? 2 : 3;
}

static void nxupd_download_run(void)
{
  nxupd_curl_init();
  appletSetAutoSleepDisabled(true);
  if (nxupd_hex[0] == 0 && nxupd_sha_url[0])
  {
    /* No digest in the API answer: the release carries Funkin.nro.sha256 ("<hex>  Funkin.nro"). */
    long status = 0;
    if (nxu_get(nxupd_sha_url, nxupd_user_agent, 20, nxupd_sha, sizeof(nxupd_sha), &status) >= 64 && status == 200)
    {
      memcpy(nxupd_hex, nxupd_sha, 64);
      nxupd_hex[64] = 0;
    }
  }
  if (strlen(nxupd_hex) != 64)
  {
    snprintf(nxupd_progress.error, sizeof(nxupd_progress.error), "The release has no SHA-256 to check the download against");
    nxupd_progress.state = NXD_FAILED;
  }
  else
    nxu_download(nxupd_url, nxupd_dest, nxupd_size, nxupd_hex, nxupd_user_agent, &nxupd_progress);
  appletSetAutoSleepDisabled(false);
}

static int nxupd_online(void)
{
  NifmInternetConnectionType type;
  u32 strength = 0;
  NifmInternetConnectionStatus status;
  int result = -1;
  if (R_FAILED(nifmInitialize(NifmServiceType_User))) return -1;
  if (R_SUCCEEDED(nifmGetInternetConnectionStatus(&type, &strength, &status)))
    result = status == NifmInternetConnectionStatus_Connected ? 1 : 0;
  else
    result = 0;
  nifmExit();
  return result;
}

extern "C" void SDL_Quit(void);

/*
 * Closes the game after an update: SDL_Quit releases the window, the EGL context and the audio device, then exit().
 * onExit listeners are not run (they would draw with a context that no longer exists). There is no relaunch: started
 * by hbloader in this same process (envSetNextLoad), the new .nro crashed during its start on the console
 * (2026-12-10, also with SDL_Quit first), so the player opens it again, as with other homebrew updaters.
 */
static void nxupd_quit(void)
{
  SDL_Quit();
  exit(0);
}


static const char *nxupd_nro_path(void)
{
  extern char **__system_argv;
  extern int __system_argc;
  return (__system_argc >= 1 && __system_argv[0]) ? __system_argv[0] : "";
}
')
class NXUpdater
{
  static inline final RELEASE_FILE:String = 'romfs:/nx/release.txt';
  static inline final CHECK_SECONDS:Float = 7.0;
  /** Height of the offer text (from y = 120) that keeps it clear of the footer at y = 640. */
  static inline final NOTES_HEIGHT:Float = 500;

  /** True while the update screen is up: NXInstaller routes the buttons here. */
  public static var active(default, null):Bool = false;

  static var stage:Stage;
  static var next:Void->Void;
  static var mode:String = '';
  static var current:String = '';
  static var repo:String = '';
  static var latest:String = '';
  static var checkStarted:Float = 0;
  static var downloadStarted:Float = 0;
  static var lastLoggedPercent:Int = -1;
  static var autostart:Bool = false;
  static var nroOverride:String = '';
  static var captureScreens:Bool = false;

  /** Test builds with update_screens=true: saves what the screen shows now to logs/screens/update_<name>.png. */
  static function shot(name:String):Void
  {
    #if NX_DEV_TOOLS
    if (captureScreens)
      haxe.Timer.delay(() -> nx.NXScreenshot.capture(nx.NXAssetRoot.ROOT + 'logs/screens/update_$name.png', _ -> {}), 300);
    #end
  }

  /** The running .nro (hbloader passes it as argv[0]); test builds can name another one in nx_devtools.cfg. */
  static function nroPath():String
  {
    if (nroOverride != '') return nroOverride;
    return untyped __cpp__('::String(nxupd_nro_path())');
  }

  public static function run(stage:Stage, next:Void->Void):Void
  {
    NXUpdater.stage = stage;
    NXUpdater.next = next;
    cleanupPrevious();
    if (!readRelease())
    {
      NXInstaller.log('update: no release version in this build, no check');
      next();
      return;
    }
    #if NX_DEV_TOOLS
    if (!autostart && sys.FileSystem.exists(nx.NXAssetRoot.ROOT + 'autotest.cfg'))
    {
      NXInstaller.log('update: automated test, no check');
      next();
      return;
    }
    #end
    if (untyped __cpp__('nxupd_online()') == 0)
    {
      NXInstaller.log('update: offline (nifm), no check');
      next();
      return;
    }
    var userAgent:String = 'FunkinNX-updater/$current';
    var url:String = 'https://api.github.com/repos/$repo/releases/latest';
    untyped __cpp__('snprintf(nxupd_url, sizeof(nxupd_url), "%s", {0}.utf8_str())', url);
    untyped __cpp__('snprintf(nxupd_user_agent, sizeof(nxupd_user_agent), "%s", {0}.utf8_str())', userAgent);
    untyped __cpp__('nxupd_check = 1');
    checkStarted = haxe.Timer.stamp();
    mode = 'checking';
    sys.thread.Thread.create(function()
    {
      untyped __cpp__('hx::EnterGCFreeZone(); nxupd_check_run(); hx::ExitGCFreeZone()');
    });
    stage.addEventListener(Event.ENTER_FRAME, onFrame);
  }

  /** The version and repository of this build; false when it has none (test builds). */
  static function readRelease():Bool
  {
    var fields:Map<String, String> = [];
    try
    {
      if (sys.FileSystem.exists(RELEASE_FILE))
        for (line in sys.io.File.getContent(RELEASE_FILE).split('\n'))
        {
          var parts:Array<String> = StringTools.trim(line).split(' ');
          if (parts.length >= 2) fields.set(parts[0], parts[1]);
        }
    }
    catch (e:Dynamic) {}
    #if NX_DEV_TOOLS
    // Test builds: nx_devtools.cfg "update_version=<x.y.z>" and "update_repo=<owner/name>" make this build act as
    // that release of that repository, to test the whole update.
    var cfg:String = nx.NXAssetRoot.ROOT + 'nx_devtools.cfg';
    if (sys.FileSystem.exists(cfg))
    {
      var text:String = sys.io.File.getContent(cfg);
      var v = ~/^update_version\s*=\s*([0-9][0-9.]*)\s*$/m;
      if (v.match(text)) fields.set('version', v.matched(1));
      var r = ~/^update_repo\s*=\s*([A-Za-z0-9_.-]+\/[A-Za-z0-9_.-]+)\s*$/m;
      if (r.match(text)) fields.set('repo', r.matched(1));
      // update_autostart=true accepts the offer without input (Citron runs).
      autostart = ~/^update_autostart\s*=\s*true\s*$/m.match(text);
      // update_nro_path=sdmc:/.../x.nro: the file to update when argv[0] is empty (Citron starts the .nro directly).
      var n = ~/^update_nro_path\s*=\s*(sdmc:\/\S+\.nro)\s*$/m;
      if (n.match(text)) nroOverride = n.matched(1);
      // update_screens=true saves a picture of each update screen (offer, download, result) in logs/screens/.
      captureScreens = ~/^update_screens\s*=\s*true\s*$/m.match(text);
    }
    #end
    current = fields.get('version') ?? '';
    repo = fields.get('repo') ?? '';
    return current != '' && repo != '';
  }

  static function onFrame(_:Event):Void
  {
    switch (mode)
    {
      case 'checking':
        var state:Int = untyped __cpp__('nxupd_check');
        if (state == 2) answered();
        else if (state == 3 || haxe.Timer.stamp() - checkStarted > CHECK_SECONDS)
        {
          var status:Int = untyped __cpp__('(int)nxupd_status');
          NXInstaller.log('update: no answer from GitHub (HTTP $status, ${Math.round((haxe.Timer.stamp() - checkStarted) * 1000)} ms), starting');
          done();
        }
      case 'downloading':
        progress();
      default:
    }
  }

  static function answered():Void
  {
    var reply:String = untyped __cpp__('::String(nxupd_reply)');
    try
    {
      var data:Dynamic = haxe.Json.parse(reply);
      var tag:String = Std.string(data.tag_name);
      latest = StringTools.startsWith(tag, 'v') ? tag.substr(1) : tag;
      NXInstaller.log('update: this build $current, latest release $latest (${Math.round((haxe.Timer.stamp() - checkStarted) * 1000)} ms)');
      if (compare(latest, current) <= 0 || skipped(latest))
      {
        done();
        return;
      }
      var nroUrl:String = '';
      var shaUrl:String = '';
      var size:Float = 0;
      var digest:String = '';
      var assets:Array<Dynamic> = data.assets ?? [];
      var assetName:String = untyped __cpp__('::String(nxupd_asset)');
      for (asset in assets)
      {
        if (asset.name == assetName)
        {
          nroUrl = Std.string(asset.browser_download_url);
          size = asset.size;
          var d:Null<String> = asset.digest;
          if (d != null && StringTools.startsWith(d, 'sha256:')) digest = d.substr(7).toLowerCase();
        }
        else if (asset.name == assetName + '.sha256') shaUrl = Std.string(asset.browser_download_url);
      }
      if (nroUrl == '' || size <= 0)
      {
        NXInstaller.log('update: release $latest has no $assetName, starting');
        done();
        return;
      }
      var nro:String = nroPath();
      if (nro == '' || !StringTools.endsWith(nro.toLowerCase(), '.nro'))
      {
        NXInstaller.log('update: the running .nro path is unknown ("$nro"), starting');
        done();
        return;
      }
      untyped __cpp__('snprintf(nxupd_url, sizeof(nxupd_url), "%s", {0}.utf8_str())', nroUrl);
      untyped __cpp__('snprintf(nxupd_sha_url, sizeof(nxupd_sha_url), "%s", {0}.utf8_str())', shaUrl);
      untyped __cpp__('snprintf(nxupd_hex, sizeof(nxupd_hex), "%s", {0}.utf8_str())', digest);
      untyped __cpp__('snprintf(nxupd_dest, sizeof(nxupd_dest), "%s.new", {0}.utf8_str())', nro);
      untyped __cpp__('nxupd_size = (uint64_t){0}', size);
      showOffer(Std.string(data.body ?? ''), size);
    }
    catch (e:Dynamic)
    {
      NXInstaller.log('update: unreadable answer from GitHub ($e), starting');
      done();
    }
  }

  static function showOffer(notes:String, size:Float):Void
  {
    if (NXInstaller.screen == null) NXInstaller.showScreen();
    active = true;
    mode = 'offer';
    NXInstaller.title.text = 'Update available: $latest';
    var assetName:String = untyped __cpp__('::String(nxupd_asset)');
    var intro:String = 'You have $current. The update downloads $assetName (${NXInstaller.formatBytes(size)}) from the port\'s '
      + 'GitHub releases ($repo), checks its SHA-256 and replaces the game. Your saves, settings, mods and game files are kept.\n\n';
    #if NX_DEV_TOOLS
    intro += 'This is a test build: the update replaces it with the public one, without botplay and the other test options.\n\n';
    #end
    var lines:Array<String> = summary(notes);
    NXInstaller.body.text = intro + lines.join('\n');
    // Whole lines are dropped from the end until the notes fit above the footer.
    while (lines.length > 0 && NXInstaller.body.textHeight > NOTES_HEIGHT)
    {
      lines.pop();
      NXInstaller.body.text = intro + StringTools.trim(lines.join('\n')) + '\n\nMore in the release notes on GitHub.';
    }
    NXInstaller.footer.text = '[A] Update now     [B] Later     [X] Skip this version';
    NXInstaller.bar.graphics.clear();
    NXInstaller.syncLabels();
    NXInstaller.log('update: offering $latest (${NXInstaller.formatBytes(size)})');
    shot('offer');
    if (autostart) startDownload();
  }

  /** The lines of the release notes as plain text: no Markdown headings, code or bold marks. */
  static function summary(notes:String):Array<String>
  {
    var lines:Array<String> = [];
    for (line in notes.split('\n'))
    {
      var l:String = StringTools.trim(StringTools.replace(StringTools.replace(line, '`', ''), '**', ''));
      if (StringTools.startsWith(l, '#')) l = StringTools.trim(l.substr(l.lastIndexOf('#') + 1));
      if (StringTools.startsWith(l, '- ')) l = '• ' + l.substr(2);
      lines.push(l);
    }
    while (lines.length > 0 && lines[0] == '') lines.shift();
    while (lines.length > 0 && lines[lines.length - 1] == '') lines.pop();
    return lines;
  }

  public static function onConfirm():Void
  {
    if (mode == 'offer' || mode == 'failed') startDownload();
    // The new .nro is in place and the RomFS of this one is gone: the game can't go on.
    else if (mode == 'restart') untyped __cpp__('nxupd_quit()');
  }

  public static function onLater():Void
  {
    if (mode == 'downloading')
    {
      untyped __cpp__('nxupd_progress.cancel = 1');
      NXInstaller.footer.text = 'Stopping...';
      return;
    }
    if (mode == 'offer' || mode == 'failed') done();
  }

  public static function onSkip():Void
  {
    if (mode != 'offer') return;
    try
    {
      sys.io.File.saveContent(nx.NXAssetRoot.ROOT + 'update.cfg', 'skip=$latest\n');
    }
    catch (e:Dynamic) {}
    NXInstaller.log('update: $latest skipped by the player');
    done();
  }

  static function startDownload():Void
  {
    mode = 'downloading';
    downloadStarted = haxe.Timer.stamp();
    lastLoggedPercent = -1;
    NXInstaller.title.text = 'Downloading the update ($latest)';
    NXInstaller.percentText.visible = true;
    NXInstaller.percentText.text = '0 %';
    NXInstaller.footer.text = 'Keep the console on and connected.     [B] Cancel';
    untyped __cpp__('memset((void *)&nxupd_progress, 0, sizeof(nxupd_progress))');
    NXInstaller.log('update: downloading $latest');
    sys.thread.Thread.create(function()
    {
      untyped __cpp__('hx::EnterGCFreeZone(); nxupd_download_run(); hx::ExitGCFreeZone()');
    });
  }

  static function progress():Void
  {
    var state:Int = untyped __cpp__('nxupd_progress.state');
    var done_:Float = untyped __cpp__('(double)nxupd_progress.bytes_done');
    var total:Float = untyped __cpp__('(double)nxupd_progress.bytes_total');
    // The C side only measures the speed when a transfer ends; this is the average since the download started.
    var elapsed:Float = haxe.Timer.stamp() - downloadStarted;
    var rate:Float = elapsed > 1 ? done_ / elapsed : 0;
    var waiting:Int = untyped __cpp__('nxupd_progress.waiting_seconds');
    var line:String = '${NXInstaller.formatBytes(done_)} of ${NXInstaller.formatBytes(total)}';
    if (rate > 0) line += '  ·  ${NXInstaller.formatBytes(rate)}/s';
    if (waiting > 0) line += '\n\nConnection lost. Retrying in $waiting s...';
    NXInstaller.body.text = line;
    var fraction:Float = total > 0 ? done_ / total : 0;
    NXInstaller.percentText.text = '${Std.int(fraction * 100)} %';
    NXInstaller.drawBar(fraction);
    var percent:Int = Std.int(fraction * 100);
    if (percent >= lastLoggedPercent + 10)
    {
      lastLoggedPercent = percent - percent % 10;
      NXInstaller.log('update: $percent% (${NXInstaller.formatBytes(done_)}, ${NXInstaller.formatBytes(rate)}/s)');
      if (lastLoggedPercent == 50) shot('download');
    }
    if (state == 2) install();
    else if (state == 3 || state == 4) failed(state == 4);
  }

  static function install():Void
  {
    var nro:String = nroPath();
    NXInstaller.log('update: $latest downloaded and verified in ${Math.round(haxe.Timer.stamp() - downloadStarted)} s, installing');
    if (untyped __cpp__('nxu_install({0}.utf8_str(), nxupd_dest)', nro) != 0)
    {
      untyped __cpp__('remove(nxupd_dest)');
      mode = 'failed';
      NXInstaller.title.text = 'The update could not be installed';
      NXInstaller.body.text = 'The game could not replace its own file on the SD card. Nothing was changed.';
      NXInstaller.footer.text = '[A] Try again     [B] Later';
      NXInstaller.log('update: install failed (rename), nothing changed');
      return;
    }
    NXInstaller.drawBar(1);
    NXInstaller.percentText.text = '100 %';
    NXInstaller.title.text = 'Updated to $latest';
    NXInstaller.log('update: installed, asking to reopen the game');
    mode = 'restart';
    NXInstaller.body.text = 'Version $latest is installed. Close the game and open it again to play it.';
    NXInstaller.footer.text = '[A] Close the game';
    shot('installed');
  }

  static function failed(cancelled:Bool):Void
  {
    mode = 'failed';
    var error:String = untyped __cpp__('::String(nxupd_progress.error)');
    NXInstaller.log('update: ${cancelled ? "cancelled" : "FAILED"}: $error');
    NXInstaller.percentText.visible = false;
    NXInstaller.title.text = cancelled ? 'Update cancelled' : 'The update stopped';
    NXInstaller.body.text = (cancelled ? 'Nothing was changed.' : 'Nothing was changed. Check the internet connection and try again.\n\n($error)');
    NXInstaller.footer.text = '[A] Try again     [B] Play without updating';
    shot('failed');
  }

  /** Leaves the update screen (if it was shown) and starts the game. */
  static function done():Void
  {
    mode = '';
    active = false;
    stage.removeEventListener(Event.ENTER_FRAME, onFrame);
    if (NXInstaller.screen != null) NXInstaller.hideScreen();
    var go = next;
    next = null;
    if (go != null) go();
  }

  /** "1.10.0" > "1.9.2": numeric parts compared in order; missing parts are 0. */
  static function compare(a:String, b:String):Int
  {
    var x:Array<String> = a.split('.');
    var y:Array<String> = b.split('.');
    for (i in 0...Std.int(Math.max(x.length, y.length)))
    {
      var p:Int = i < x.length ? (Std.parseInt(x[i]) ?? 0) : 0;
      var q:Int = i < y.length ? (Std.parseInt(y[i]) ?? 0) : 0;
      if (p != q) return p > q ? 1 : -1;
    }
    return 0;
  }

  static function skipped(version:String):Bool
  {
    try
    {
      var file:String = nx.NXAssetRoot.ROOT + 'update.cfg';
      if (!sys.FileSystem.exists(file)) return false;
      var r = ~/^skip=(.+)$/m;
      return r.match(sys.io.File.getContent(file)) && StringTools.trim(r.matched(1)) == version;
    }
    catch (e:Dynamic)
    {
      return false;
    }
  }

  /** The .nro replaced by the last update, kept until now in case the new one could not start. */
  static function cleanupPrevious():Void
  {
    try
    {
      var nro:String = nroPath();
      if (nro != '' && sys.FileSystem.exists(nro + '.old')) sys.FileSystem.deleteFile(nro + '.old');
      if (nro != '' && sys.FileSystem.exists(nro + '.new')) sys.FileSystem.deleteFile(nro + '.new');
    }
    catch (e:Dynamic) {}
  }
}
