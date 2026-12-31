/*
 * nx_screens.h - The installer and update screens (NXInstaller, NXUpdater), 1280x720, drawn in software with the kit
 * the other leleletus ports use (kit/lnx_ui.h), with its Funkin theme.
 *
 * No console code here: tools/nx-tools/installer-test/screens_cli.c draws the same screens on a PC.
 * One source file defines LNX_UI_IMPLEMENTATION before including this header.
 */
#ifndef NX_SCREENS_H
#define NX_SCREENS_H

#include <stdint.h>
#include <stdio.h>
#include <string.h>

#include "kit/lnx_ui.h"

/* The guide with the link to the official files: docs/GAME_FILES.md. */
#define NXS_GUIDE_URL "https://github.com/leleletus/Funkin/blob/nx-develop/docs/GAME_FILES.md"
#define NXS_GUIDE_SHORT "github.com/leleletus/\nFunkin"
#define NXS_ASSETS_DIR "/switch/Friday-Night-Funkin/assets/"

static uint32_t nxs_px[LNX_SCREEN_W * LNX_SCREEN_H];
static lnx_theme nxs_theme;
static int nxs_es = 0;
static char nxs_build[96] = ""; /* right side of the title band: port version, and whether it is a test build */

#define NXS_T(en, es) (nxs_es ? (es) : (en))

/* 0 = ok. `font` must stay in memory. */
static int nxs_init(const void *font, int spanish, const char *version, int test_build)
{
  nxs_theme = lnx_theme_funkin();
  nxs_es = spanish;
  nxs_build[0] = 0;
  if (version && version[0])
    snprintf(nxs_build, sizeof(nxs_build), "Funkin' %s%s", version, test_build ? NXS_T("  \xC2\xB7  test build", "  \xC2\xB7  versi\xC3\xB3n de prueba") : "");
  else if (test_build)
    snprintf(nxs_build, sizeof(nxs_build), "%s", NXS_T("Funkin'  \xC2\xB7  test build", "Funkin'  \xC2\xB7  versi\xC3\xB3n de prueba"));
  lnx_ui_target(nxs_px, LNX_SCREEN_W);
  return lnx_ui_font(font);
}

/* The keys, and at the right end of their band who made the port. */
static void nxs_buttons(const char *spec)
{
  static const char *by = "Port: djvemo  \xC2\xB7  Idea: mtvemo";
  lnx_ui_buttons(&nxs_theme, spec);
  lnx_ui_text(LNX_SCREEN_W - LNX_MARGIN_X - lnx_ui_width(by, 17), 663, 400, 17, nxs_theme.text_muted, by, 1, 1);
}

static void nxs_row(int y, int mark, const char *title, const char *text)
{
  lnx_ui_round(60, y, 740, 146, 14, nxs_theme.card_bg);
  y += (146 - 38 - lnx_ui_text(0, 0, 630, 20, 0, text, 3, 0)) / 2;
  lnx_ui_mark(84, y, 40, mark, &nxs_theme);
  lnx_ui_text(146, y, 630, 25, nxs_theme.text_main, title, 1, 1);
  lnx_ui_text(146, y + 38, 630, 20, nxs_theme.text_body, text, 3, 1);
}

static void nxs_qr_card(const char *caption)
{
  int h = lnx_ui_text(0, 0, 356, 19, 0, caption, 0, 0);
  lnx_ui_round(824, 124, 396, 470, 14, nxs_theme.card_bg);
  lnx_ui_qr(872, 148, 300, NXS_GUIDE_URL);
  lnx_ui_text(844, 464 + (110 - h) / 2, 356, 19, nxs_theme.text_body, caption, 0, 1);
}

/* Game files missing: what it is, how to get them, and whose they are. `online` 0 = no internet connection. */
static void nxs_files_needed(const char *size, const char *space, int files, int total, int online)
{
  char s[400];
  int resume = files < total;
  lnx_ui_frame(&nxs_theme, resume ? NXS_T("Some game files are missing", "Faltan algunos archivos del juego") : NXS_T("Game files needed", "Faltan los archivos del juego"), nxs_build);
  snprintf(s, sizeof(s), NXS_T("The art, music, songs and videos are not included. Missing: %d of %d files (%s). Free space needed: %s.",
                               "El port no los incluye. Faltan %d de %d archivos (%s). Espacio libre necesario: %s."),
           files, total, size, space);
  nxs_row(124, LNX_MARK_BAD, NXS_T("Game files", "Archivos del juego"), s);
  nxs_row(286, online ? LNX_MARK_OK : LNX_MARK_WARN, online ? NXS_T("Download here", "Descargar aqu\xC3\xAD") : NXS_T("No internet connection", "Sin conexi\xC3\xB3n a internet"),
          online ? NXS_T("Press A. They come from the official GitHub of The Funkin' Crew and each one is checked. You can stop and continue later.",
                         "Pulsa A. Vienen del GitHub oficial de The Funkin' Crew y se comprueba cada uno. Puedes parar y seguir otro d\xC3\xAD" "a.")
                 : NXS_T("Connect the console in System Settings > Internet and press A, or copy the files from a PC.",
                         "Conecta la consola en Configuraci\xC3\xB3n > Internet y pulsa A, o copia los archivos desde un PC."));
  nxs_row(448, LNX_MARK_WARN, NXS_T("For your own use", "Solo para tu uso"),
          NXS_T("These files belong to The Funkin' Crew Inc. and are protected by copyright. Don't share them.",
                "Estos archivos son de The Funkin' Crew Inc. y tienen derechos de autor. No los compartas."));
  nxs_qr_card(NXS_T("To copy them from a PC: scan it with your phone, or press Y to see the steps.",
                    "Para copiarlos desde un PC: escan\xC3\xA9" "alo con el m\xC3\xB3vil o pulsa Y para ver los pasos."));
  nxs_buttons(online ? NXS_T("[A] Download [Y] Copy from a PC [+] Exit", "[A] Descargar [Y] Copiar desde un PC [+] Salir")
                                    : NXS_T("[A] Try again [Y] Copy from a PC [+] Exit", "[A] Reintentar [Y] Copiar desde un PC [+] Salir"));
}

static void nxs_pc_steps(const char *game_version)
{
  char first[256];
  const char *steps[4];
  int i;
  snprintf(first, sizeof(first), NXS_T("On your PC, open the address of the code. It has the link to the official files (ZIP, version %s).",
                                       "En tu PC, abre la direcci\xC3\xB3n del c\xC3\xB3" "digo. Ah\xC3\xAD est\xC3\xA1 el enlace a los archivos oficiales (ZIP, versi\xC3\xB3n %s)."), game_version);
  steps[0] = first;
  steps[1] = NXS_T("Extract the ZIP and open the folder that comes out.", "Descomprime el ZIP y abre la carpeta que sale.");
  steps[2] = NXS_T("Copy everything inside that folder to this one on the SD card:\n" NXS_ASSETS_DIR,
                   "Copia todo lo que hay dentro a esta carpeta de la SD:\n" NXS_ASSETS_DIR);
  steps[3] = NXS_T("Check that assets/preload/ exists, and open the game again.",
                   "Comprueba que existe assets/preload/ y abre otra vez el juego.");
  lnx_ui_frame(&nxs_theme, NXS_T("Copy the files from a PC", "Copiar los archivos desde un PC"), nxs_build);
  for (i = 0; i < 4; i++)
  {
    char n[2] = {(char)('1' + i), 0};
    int y = 124 + i * 120;
    int h = lnx_ui_text(0, 0, 620, 21, 0, steps[i], 3, 0);
    lnx_ui_round(60, y, 740, 106, 14, nxs_theme.card_bg);
    lnx_ui_round(84, y + 31, 44, 44, 22, nxs_theme.accent_top);
    lnx_ui_text(106 - lnx_ui_width(n, 24) / 2, y + 36, 40, 24, nxs_theme.text_main, n, 1, 1);
    lnx_ui_text(152, y + (106 - h) / 2, 620, 21, nxs_theme.text_body, steps[i], 3, 1);
  }
  nxs_qr_card(NXS_GUIDE_SHORT);
  nxs_buttons(NXS_T("[B] Back [+] Exit", "[B] Volver [+] Salir"));
}

static void nxs_progress(const char *title, const char *line, const char *below, double fraction, const char *buttons)
{
  char percent[16];
  lnx_ui_frame(&nxs_theme, title, nxs_build);
  lnx_ui_text(60, 250, 1160, 24, nxs_theme.text_body, line, 1, 1);
  snprintf(percent, sizeof(percent), "%d %%", (int)(fraction * 100));
  lnx_ui_text(60, 300, 1160, 64, nxs_theme.text_main, percent, 1, 1);
  lnx_ui_bar(&nxs_theme, 60, 410, 1160, 22, fraction);
  lnx_ui_text(60, 452, 1160, 20, nxs_theme.text_muted, below, 2, 1);
  nxs_buttons(buttons);
}

/* `speed` and `left` may be empty. `waiting` > 0: seconds until the next try; `limited`: GitHub asked to slow down. */
static void nxs_files_progress(const char *done, const char *all, int files, int total, const char *speed, const char *left, const char *current, int waiting, int limited, double fraction, int stopping)
{
  char line[256], below[400];
  snprintf(line, sizeof(line), NXS_T("%s of %s  \xC2\xB7  %d of %d files%s%s%s%s", "%s de %s  \xC2\xB7  %d de %d archivos%s%s%s%s"), done, all, files, total,
           speed[0] ? "  \xC2\xB7  " : "", speed, left[0] ? NXS_T("  \xC2\xB7  about ", "  \xC2\xB7  quedan unos ") : "", left);
  if (waiting > 0)
    snprintf(below, sizeof(below), limited ? NXS_T("GitHub asks to wait a moment. What is downloaded is kept. Continuing in %d s...", "GitHub pide esperar un momento. Lo descargado se conserva. Sigue en %d s...")
                                           : NXS_T("Connection lost. What is downloaded is kept. Trying again in %d s...", "Se perdi\xC3\xB3 la conexi\xC3\xB3n. Lo descargado se conserva. Reintento en %d s..."), waiting);
  else snprintf(below, sizeof(below), "%.380s", current);
  nxs_progress(NXS_T("Downloading the game files", "Descargando los archivos del juego"), line, below, fraction,
               stopping ? NXS_T("[+] Stopping...", "[+] Deteniendo...") : NXS_T("[+] Stop and continue later", "[+] Parar y seguir luego"));
}

static void nxs_update_progress(const char *version, const char *done, const char *all, const char *speed, int waiting, double fraction, int stopping)
{
  char title[128], line[200], below[200] = "";
  snprintf(title, sizeof(title), NXS_T("Downloading the update (%s)", "Descargando la actualizaci\xC3\xB3n (%s)"), version);
  snprintf(line, sizeof(line), NXS_T("%s of %s%s%s", "%s de %s%s%s"), done, all, speed[0] ? "  \xC2\xB7  " : "", speed);
  if (waiting > 0) snprintf(below, sizeof(below), NXS_T("Connection lost. Trying again in %d s...", "Se perdi\xC3\xB3 la conexi\xC3\xB3n. Reintento en %d s..."), waiting);
  nxs_progress(title, line, below, fraction, stopping ? NXS_T("[B] Stopping...", "[B] Deteniendo...") : NXS_T("[B] Cancel", "[B] Cancelar"));
}

static void nxs_update_offer(const char *version, const char *current, const char *asset, const char *size, const char *notes, int test_build)
{
  char s[600];
  int y, lines;
  snprintf(s, sizeof(s), NXS_T("Update available: %s", "Actualizaci\xC3\xB3n disponible: %s"), version);
  lnx_ui_frame(&nxs_theme, s, nxs_build);
  snprintf(s, sizeof(s), NXS_T("You have %s. This downloads %s (%s) from the port's GitHub releases, checks its SHA-256 and replaces the game. Your saves, settings, mods and game files are kept.",
                               "Tienes la %s. Se descarga %s (%s) de las versiones publicadas en GitHub, se comprueba su SHA-256 y se reemplaza el juego. Se conservan tus partidas, ajustes, mods y archivos del juego."),
           current, asset, size);
  y = 120 + lnx_ui_text(60, 120, 1160, 21, nxs_theme.text_body, s, 0, 1) + 18;
  if (test_build)
  {
    const char *warning = NXS_T("This is a test build. The update installs the public one, without the test options.",
                                "Esta es una versi\xC3\xB3n de prueba. Se instala la p\xC3\xBA" "blica, sin las opciones de prueba.");
    lnx_ui_round(60, y, 1160, 52, 12, nxs_theme.warn_bg);
    lnx_ui_text(84, y + 12, 1112, 20, nxs_theme.warn_text, warning, 1, 1);
    y += 52 + 18;
  }
  lines = (LNX_FOOTER_Y - 24 - y) / 28;
  if (lnx_ui_text(0, 0, 1160, 20, 0, notes, 0, 0) > lines * 28)
  {
    lines -= 1;
    lnx_ui_text(60, y + lines * 28, 1160, 20, nxs_theme.text_muted, NXS_T("More in the release notes on GitHub.", "El resto est\xC3\xA1 en las notas de la versi\xC3\xB3n en GitHub."), 1, 1);
  }
  lnx_ui_text(60, y, 1160, 20, nxs_theme.text_muted, notes, lines, 1);
  nxs_buttons(NXS_T("[A] Update now [B] Later [X] Skip this version", "[A] Actualizar [B] M\xC3\xA1s tarde [X] Saltar esta versi\xC3\xB3n"));
}

static void nxs_message(const char *title, int mark, const char *text, const char *buttons)
{
  int h = lnx_ui_text(0, 0, 940, 24, 0, text, 6, 0);
  lnx_ui_frame(&nxs_theme, title, nxs_build);
  lnx_ui_round(60, 210, 1160, 260, 14, nxs_theme.card_bg);
  lnx_ui_mark(110, 300, 80, mark, &nxs_theme);
  lnx_ui_text(240, 340 - h / 2, 940, 24, nxs_theme.text_body, text, 6, 1);
  nxs_buttons(buttons);
}

enum { NXS_FILES_READY, NXS_FILES_FAILED, NXS_FILES_LIMITED, NXS_FILES_CLOCK, NXS_FILES_STOPPED, NXS_UPDATED, NXS_UPDATE_FAILED, NXS_UPDATE_CANCELLED, NXS_UPDATE_NOT_INSTALLED };

/* `detail`: the version for NXS_UPDATED, the error for the failures. */
static void nxs_result(int kind, const char *detail)
{
  const char *files_keys = NXS_T("[A] Try again [Y] Copy from a PC [+] Exit", "[A] Reintentar [Y] Copiar desde un PC [+] Salir");
  const char *update_keys = NXS_T("[A] Try again [B] Play without updating", "[A] Reintentar [B] Jugar sin actualizar");
  char s[700];
  switch (kind)
  {
    case NXS_FILES_READY:
      nxs_message(NXS_T("Everything is ready", "Todo listo"), LNX_MARK_OK, NXS_T("The game files are in place. Close the game and open it again to play.", "Los archivos del juego ya est\xC3\xA1n. Cierra el juego y \xC3\xA1" "brelo otra vez para jugar."),
                  NXS_T("[A] Close the game", "[A] Cerrar el juego"));
      break;
    case NXS_FILES_FAILED:
    case NXS_FILES_LIMITED:
    case NXS_FILES_CLOCK:
      snprintf(s, sizeof(s), "%s\n\n%.300s",
               kind == NXS_FILES_LIMITED ? NXS_T("GitHub is limiting the downloads from your network. Try again later: what is downloaded is kept.", "GitHub est\xC3\xA1 limitando las descargas de tu red. Prueba m\xC3\xA1s tarde: lo descargado se conserva.")
               : kind == NXS_FILES_CLOCK ? NXS_T("The secure connection failed. Check the date and time of the console (System Settings > System) and try again.", "Fall\xC3\xB3 la conexi\xC3\xB3n segura. Revisa la fecha y la hora de la consola (Configuraci\xC3\xB3n > Consola) y reintenta.")
                                         : NXS_T("Check the internet connection and try again. What is downloaded is kept.", "Revisa la conexi\xC3\xB3n a internet y reintenta. Lo descargado se conserva."),
               detail);
      nxs_message(NXS_T("The download stopped", "La descarga se detuvo"), LNX_MARK_BAD, s, files_keys);
      break;
    case NXS_FILES_STOPPED:
      nxs_message(NXS_T("Download paused", "Descarga en pausa"), LNX_MARK_WAIT, NXS_T("What is downloaded is kept. Next time it continues from there.", "Lo descargado se conserva. La pr\xC3\xB3xima vez sigue desde ah\xC3\xAD."),
                  NXS_T("[A] Continue [Y] Copy from a PC [+] Exit", "[A] Continuar [Y] Copiar desde un PC [+] Salir"));
      break;
    case NXS_UPDATED:
      snprintf(s, sizeof(s), NXS_T("Version %s is installed. Close the game and open it again to play.", "La versi\xC3\xB3n %s est\xC3\xA1 instalada. Cierra el juego y \xC3\xA1" "brelo otra vez para jugar."), detail);
      nxs_message(NXS_T("Updated", "Actualizado"), LNX_MARK_OK, s, NXS_T("[A] Close the game", "[A] Cerrar el juego"));
      break;
    case NXS_UPDATE_FAILED:
      snprintf(s, sizeof(s), "%s\n\n%.300s", NXS_T("Nothing was changed. Check the internet connection and try again.", "No se cambi\xC3\xB3 nada. Revisa la conexi\xC3\xB3n a internet y reintenta."), detail);
      nxs_message(NXS_T("The update stopped", "La actualizaci\xC3\xB3n se detuvo"), LNX_MARK_BAD, s, update_keys);
      break;
    case NXS_UPDATE_CANCELLED:
      nxs_message(NXS_T("Update cancelled", "Actualizaci\xC3\xB3n cancelada"), LNX_MARK_WAIT, NXS_T("Nothing was changed.", "No se cambi\xC3\xB3 nada."), update_keys);
      break;
    case NXS_UPDATE_NOT_INSTALLED:
      nxs_message(NXS_T("The update could not be installed", "No se pudo instalar la actualizaci\xC3\xB3n"), LNX_MARK_BAD, NXS_T("The game could not replace its own file on the SD card. Nothing was changed.", "El juego no pudo reemplazar su propio archivo en la SD. No se cambi\xC3\xB3 nada."), update_keys);
      break;
    default:
      break;
  }
}

#endif /* NX_SCREENS_H */
