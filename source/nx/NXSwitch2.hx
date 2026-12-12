package nx;

#if (switch && cpp)
/**
 * Switch 2 (kaiHEN homebrew) settings. Compiled into every Switch build, active only in the Switch 2 build
 * (`__SWITCH2__`, tools/nx-tools/switch2/build_switch2.sh); the Switch 1 build is unchanged.
 *
 * On Switch 2 OpenGL runs through Zink on top of Vulkan, which costs CPU on every GL call. Measured on the console with
 * NSMBW (2026-12-11): Mesa's glthread (that work on another core) plus the CPU boost mode took World 1-1 from 31-45 to
 * 60 FPS. The Switch 1 performance configurations Funkin sets (NXClocks) have no effect on Switch 2.
 *
 * - glthread: on, set before the GL context exists (a C++ constructor runs before main).
 * - CPU boost (1523 MHz instead of 1100; the GPU drops from 561 to 306 MHz): off by default, because some mods are
 *   GPU heavy (full-screen filters). `cpu_boost=true` in sdmc:/switch/Friday-Night-Funkin/switch2.cfg turns it on;
 *   `glthread=false` turns glthread off. Compare with the game's FPS counter.
 */
@:cppFileCode('
#include <switch.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
// newlib declares setenv only outside strict ISO mode, which hxcpp compiles in
extern "C" int setenv(const char *, const char *, int);
static int nxs2_boost = 0;
static int nxs2_glthread = 0;
#if defined(__SWITCH2__)
static int nxs2_flag(const char *text, const char *key, int fallback)
{
  const char *p = strstr(text, key);
  if (!p) return fallback;
  p += strlen(key);
  while (*p == \' \' || *p == \'=\') p++;
  return (strncmp(p, "true", 4) == 0 || *p == \'1\') ? 1 : 0;
}
__attribute__((constructor)) static void nxs2_setup(void)
{
  char text[512] = "";
  FILE *f = fopen("sdmc:/switch/Friday-Night-Funkin/switch2.cfg", "r");
  if (f)
  {
    size_t n = fread(text, 1, sizeof(text) - 1, f);
    text[n] = 0;
    fclose(f);
  }
  nxs2_glthread = nxs2_flag(text, "glthread", 1);
  nxs2_boost = nxs2_flag(text, "cpu_boost", 0);
  if (nxs2_glthread) setenv("mesa_glthread", "true", 1);
  if (nxs2_boost) appletSetCpuBoostMode(ApmCpuBoostMode_FastLoad);
}
#endif
')
#end
class NXSwitch2
{
  /** True on Switch 2 when switch2.cfg asked for the CPU boost all the time (NXClocks keeps it on after loads). */
  public static function boostAlwaysOn():Bool
  {
    #if (switch && cpp)
    var boost:Int = untyped __cpp__('nxs2_boost');
    return boost == 1;
    #else
    return false;
    #end
  }

  /**
   * Logs what the constructor applied. Called from NXPerformance next to NXClocks.init (it also keeps this class, and
   * with it the constructor, in the build).
   */
  public static function init():Void
  {
    #if (switch && cpp)
    var glthread:Int = untyped __cpp__('nxs2_glthread');
    var boost:Int = untyped __cpp__('nxs2_boost');
    #if NX_DEV_TOOLS
    trace('Switch 2: glthread=${glthread == 1} cpu_boost=${boost == 1}');
    #end
    #end
  }
}
