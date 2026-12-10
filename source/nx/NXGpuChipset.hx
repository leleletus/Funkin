package nx;

/**
 * Native ASTC textures on Switch (INC-69).
 *
 * The Switch GPU is a GM20B (Tegra X1), which samples ETC2 and ASTC textures in hardware. devkitPro's libdrm_nouveau
 * reports it as chipset 0x120 (the desktop GM200 family) and Mesa's nvc0 driver only enables the ETC2/ASTC formats for
 * chipset 0x12B, so it exposed GL_KHR_texture_compression_astc_ldr through the state tracker's fallback: every ASTC
 * texture was decompressed to RGBA8 on the CPU and used as much memory as a PNG.
 *
 * The build links with --wrap=nouveau_device_new (project.hxp, configureSwitchGpuChipset) and this wrapper
 * corrects the chipset of the device Mesa opens, before the screen is created, so the whole driver sees the real chip.
 * Only 0x120 is changed (nothing else ships in a Switch). Builds with -Dnx_no_gpu_chipset_fix keep the reported value
 * (A/B tests).
 *
 * probe() uploads a 4096x4096 ASTC 4x4 texture once at boot and measures the memory it takes: 16 MiB when the GPU
 * samples ASTC natively, 64 MiB or more when Mesa decompresses it. It also runs in -Dnx_no_gpu_chipset_fix builds, so the
 * two can be compared; test builds log the result.
 */
#if (switch && cpp)
@:buildXml("<files id='haxe'><compilerflag value='-I${DEVKITPRO}/portlibs/switch/include'/><compilerflag value='-DNXGPU_WRAP' if='NX_GPU_CHIPSET_FIX'/></files>")
@:cppFileCode('
#include <stdint.h>
#include <stdlib.h>
#include <string.h>
#include <malloc.h>
#include <EGL/egl.h>
#include <GLES2/gl2.h>
extern "C" {
size_t nxl_usedBytes(void) __attribute__((weak));
static uint32_t nxgpu_reported = 0;
static uint32_t nxgpu_used = 0;
#ifdef NXGPU_WRAP
#include <nouveau.h>
int __real_nouveau_device_new(struct nouveau_object* parent, int32_t oclass, void* data, uint32_t size, struct nouveau_device** dev);

int __wrap_nouveau_device_new(struct nouveau_object* parent, int32_t oclass, void* data, uint32_t size, struct nouveau_device** dev)
{
  int ret = __real_nouveau_device_new(parent, oclass, data, size, dev);
  if (ret == 0 && dev != NULL && *dev != NULL)
  {
    nxgpu_reported = (*dev)->chipset;
    if ((*dev)->chipset == 0x120) (*dev)->chipset = 0x12B;
    nxgpu_used = (*dev)->chipset;
  }
  return ret;
}
#endif
}

static double nxgpu_heapUsed(void)
{
  struct mallinfo mi = mallinfo();
  return (double)mi.uordblks + (nxl_usedBytes ? (double)nxl_usedBytes() : 0.0);
}

// GL entry points looked up through EGL: lime loads its own table, so the GL symbols are not linked directly.
typedef const GLubyte* (*nxgpu_GetString)(GLenum);
typedef void (*nxgpu_GetIntegerv)(GLenum, GLint*);
typedef GLenum (*nxgpu_GetError)(void);
typedef void (*nxgpu_GenTextures)(GLsizei, GLuint*);
typedef void (*nxgpu_BindTexture)(GLenum, GLuint);
typedef void (*nxgpu_CompressedTexImage2D)(GLenum, GLint, GLenum, GLsizei, GLsizei, GLint, GLsizei, const void*);
typedef void (*nxgpu_Finish)(void);
typedef void (*nxgpu_DeleteTextures)(GLsizei, const GLuint*);

// 1 = uploaded, 0 = no ASTC extension, -1 = GL error or missing entry point. deltaBytes: heap taken by the texture.
static int nxgpu_probeAstc(double* deltaBytes)
{
  *deltaBytes = 0;
  nxgpu_GetString getString = (nxgpu_GetString)eglGetProcAddress("glGetString");
  nxgpu_GetIntegerv getIntegerv = (nxgpu_GetIntegerv)eglGetProcAddress("glGetIntegerv");
  nxgpu_GetError getError = (nxgpu_GetError)eglGetProcAddress("glGetError");
  nxgpu_GenTextures genTextures = (nxgpu_GenTextures)eglGetProcAddress("glGenTextures");
  nxgpu_BindTexture bindTexture = (nxgpu_BindTexture)eglGetProcAddress("glBindTexture");
  nxgpu_CompressedTexImage2D compressedTexImage2D = (nxgpu_CompressedTexImage2D)eglGetProcAddress("glCompressedTexImage2D");
  nxgpu_Finish finish = (nxgpu_Finish)eglGetProcAddress("glFinish");
  nxgpu_DeleteTextures deleteTextures = (nxgpu_DeleteTextures)eglGetProcAddress("glDeleteTextures");
  if (!getString || !getIntegerv || !getError || !genTextures || !bindTexture || !compressedTexImage2D || !finish || !deleteTextures) return -1;
  const char* ext = (const char*)getString(GL_EXTENSIONS);
  if (ext == NULL || strstr(ext, "GL_KHR_texture_compression_astc_ldr") == NULL) return 0;
  const int w = 4096, h = 4096;
  const size_t n = (size_t)(w / 4) * (h / 4) * 16;
  // Void-extent block: one constant colour (opaque grey) for the whole 4x4 block, valid in every ASTC decoder.
  static const unsigned char block[16] = {0xFC, 0xFD, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0xFF, 0x00, 0x80, 0x00, 0x80, 0x00, 0x80, 0xFF, 0xFF};
  unsigned char* bytes = (unsigned char*)malloc(n);
  if (bytes == NULL) return -1;
  for (size_t i = 0; i < n; i += 16) memcpy(bytes + i, block, 16);
  GLint previous = 0;
  getIntegerv(GL_TEXTURE_BINDING_2D, &previous);
  while (getError() != GL_NO_ERROR) {}
  GLuint texture = 0;
  genTextures(1, &texture);
  bindTexture(GL_TEXTURE_2D, texture);
  finish(); // frees the driver deferred until the GPU is idle, so they do not land inside the measurement
  double before = nxgpu_heapUsed();
  compressedTexImage2D(GL_TEXTURE_2D, 0, 0x93B0 /* GL_COMPRESSED_RGBA_ASTC_4x4_KHR */, w, h, 0, (GLsizei)n, bytes);
  finish();
  *deltaBytes = nxgpu_heapUsed() - before;
  GLenum error = getError();
  bindTexture(GL_TEXTURE_2D, (GLuint)previous);
  deleteTextures(1, &texture);
  free(bytes);
  return error == GL_NO_ERROR ? 1 : -1;
}
')
#end
class NXGpuChipset
{
  /**
   * Whether ASTC textures stay compressed in GPU memory (null until probe() runs).
   */
  public static var astcNative(default, null):Null<Bool> = null;

  /**
   * Run once with the GL context current (InitState, through NXPerformance.init).
   */
  public static function probe():Void
  {
    #if (switch && cpp)
    var reported:Int = untyped __cpp__('(int)nxgpu_reported');
    var used:Int = untyped __cpp__('(int)nxgpu_used');
    var delta:Float = 0;
    var result:Int = untyped __cpp__('nxgpu_probeAstc(&{0})', delta);
    // 16 MiB of blocks: native ASTC keeps ~16 MiB (plus tiling), the decompressing fallback needs 64 MiB.
    astcNative = result == 1 && delta < 40.0 * 1048576.0;
    #if NX_DEV_TOOLS
    var chipset:String = reported == 0 ? 'chipset as reported (no fix)' : 'chipset reported 0x${StringTools.hex(reported)}, used 0x${StringTools.hex(used)}';
    NXDeepTrace.writeEntry('GPU', '$chipset; ASTC probe '
      + (result == 0 ? 'no extension' : (result < 0 ? 'GL error' : 'uploaded'))
      + ', 4096x4096 4x4 took ${Math.round(delta / 1048576 * 10) / 10} MiB: ' + (astcNative ? 'native' : 'decompressed by Mesa'));
    #end
    #end
  }
}
