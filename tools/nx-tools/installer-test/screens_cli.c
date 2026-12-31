/*
 * Draws every installer and update screen on a PC, in English and Spanish, as PPM pictures.
 *   cc -O2 -Isource/nx/installer -o /tmp/screens tools/nx-tools/installer-test/screens_cli.c -lm
 *   /tmp/screens <font.ttf> <output folder>
 */
#include <stdlib.h>

#define LNX_UI_IMPLEMENTATION
#include "nx_screens.h"

static const char *out_dir;

static void save(const char *name)
{
  char path[512];
  FILE *f;
  int i;
  snprintf(path, sizeof(path), "%s/%s_%s.ppm", out_dir, name, nxs_es ? "es" : "en");
  f = fopen(path, "wb");
  if (!f) exit(1);
  fprintf(f, "P6\n%d %d\n255\n", LNX_SCREEN_W, LNX_SCREEN_H);
  for (i = 0; i < LNX_SCREEN_W * LNX_SCREEN_H; i++) fwrite(&nxs_px[i], 1, 3, f);
  fclose(f);
}

int main(int argc, char **argv)
{
  static unsigned char font[4 << 20];
  static const char *results[] = {"files_ready", "files_failed", "files_limited", "files_clock", "files_stopped", "updated", "update_failed", "update_cancelled", "update_not_installed"};
  const char *notes = "What's new\n\xE2\x80\xA2 Mods with many scripts run much faster: songs that dropped to 23-30 fps on a Switch 1 now hold about 60 fps.\n"
                      "\xE2\x80\xA2 Freeplay opens up to 3 times faster and the game starts about 4 seconds sooner with a mod installed.\n"
                      "\xE2\x80\xA2 Fixed the vocals of songs where everyone shares one voice track.\n\xE2\x80\xA2 Fixed vocals that could start slightly out of step with the music.\n"
                      "\xE2\x80\xA2 Clearer update and first-launch screens.\n\nThe same changes are in the Switch 1 and Switch 2 builds.\nLine\nLine\nLine\nLine\nLine\nLine";
  FILE *f;
  int es, i;
  if (argc < 3 || !(f = fopen(argv[1], "rb")) || !fread(font, 1, sizeof(font), f)) return 1;
  fclose(f);
  out_dir = argv[2];
  for (es = 0; es < 2; es++)
  {
    if (nxs_init(font, es, "1.3.1", 0) != 0) return 1;
    nxs_files_needed("1.02 GB", "1.17 GB", 4213, 4213, 1); save("files");
    nxs_files_needed("312.4 MB", "400 MB", 903, 4213, 0); save("files_offline");
    nxs_pc_steps("0.8.7"); save("pc");
    nxs_files_progress("734.2 MB", "1.02 GB", 3120, 4213, "10.4 MB/s", "2 min", "preload/images/freeplay/albumRoll/volume1-text.png", 0, 0, 0.7, 0); save("files_progress");
    nxs_files_progress("734.2 MB", "1.02 GB", 3120, 4213, "", "", "", 12, 1, 0.7, 0); save("files_waiting");
    nxs_update_offer("1.3.2", "1.3.1", "Funkin.nro", "80.3 MB", notes, 0); save("offer");
    nxs_update_progress("1.3.2", "26.8 MB", "80.3 MB", "1.9 MB/s", 0, 0.33, 0); save("update_progress");
    for (i = 0; i <= NXS_UPDATE_NOT_INSTALLED; i++)
    {
      nxs_result(i, i == NXS_UPDATED ? "1.3.2" : "Could not resolve host: raw.githubusercontent.com");
      save(results[i]);
    }
    nxs_init(font, es, "1.3.1", 1);
    nxs_update_offer("1.3.2", "1.3.1", "Funkin.nro", "80.3 MB", notes, 1); save("offer_test");
  }
  return 0;
}
