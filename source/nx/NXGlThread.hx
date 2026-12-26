package nx;

#if (switch && cpp)
/**
 * Switch 1 test builds (INC-74): Mesa's glthread, measured with PERF_SONGS.
 *
 * With it on, the GL calls of the main thread are recorded and a Mesa worker thread runs them in the driver, so the
 * driver's CPU work per draw (validation, state, uploads: ~10 % of the main thread in the vs. Sonic.exe profile)
 * moves off the main thread. The Switch 2 build turns it on always (NXSwitch2). On Switch 1 it is an experiment:
 * `glthread=true` in nx_devtools.cfg. It has to be set before the GL context exists, so a C++ constructor reads the
 * file before main. Public builds never read it.
 */
@:buildXml("<files id='haxe'><compilerflag value='-DNXGLT_CFG' if='NX_DEV_TOOLS'/></files>")
@:cppFileCode('
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
// newlib declares setenv only outside strict ISO mode, which hxcpp compiles in
extern "C" int setenv(const char *, const char *, int);
static int nxglt_on = 0;
#if defined(NXGLT_CFG) && !defined(__SWITCH2__)
__attribute__((constructor)) static void nxglt_setup(void)
{
  // Line by line: the file is longer than any fixed buffer (comments).
  FILE *f = fopen("sdmc:/switch/Friday-Night-Funkin/nx_devtools.cfg", "r");
  if (!f) return;
  char line[256];
  while (fgets(line, sizeof(line), f))
  {
    if (strncmp(line, "glthread=", 9) != 0) continue;
    if (strncmp(line + 9, "true", 4) == 0 || line[9] == 0x31)
    {
      setenv("mesa_glthread", "true", 1);
      nxglt_on = 1;
    }
  }
  fclose(f);
}
#endif
')
#end
class NXGlThread
{
  /** Logs whether glthread was turned on (and keeps the class, with its constructor, in the build). */
  public static function init():Void
  {
    #if (switch && cpp && NX_DEV_TOOLS)
    var on:Int = untyped __cpp__('nxglt_on');
    NXDeepTrace.writeEntry('PERF', 'glthread=${on == 1} (nx_devtools.cfg)');
    #end
  }
}
