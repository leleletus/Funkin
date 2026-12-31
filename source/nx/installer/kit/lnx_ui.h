/*
 * lnx_ui.h - The shared 1280x720 screens of the leleletus ports, drawn in software into an RGBA buffer.
 * The same code draws on Switch 1, Switch 2 (libnx/libounce framebuffer) and PC (tests), so a PC picture is what the
 * console shows, apart from the font: the console uses its own shared font.
 * One .c file defines LNX_UI_IMPLEMENTATION before including this header.
 */
#ifndef LNX_UI_H
#define LNX_UI_H

#include <stddef.h>
#include <stdint.h>

#include "lnx_qr.h"
#include "lnx_theme.h"

#ifdef __cplusplus
extern "C" {
#endif

enum { LNX_MARK_NONE, LNX_MARK_OK, LNX_MARK_BAD, LNX_MARK_WARN, LNX_MARK_WAIT };

void lnx_ui_target(uint32_t *px, int stride_px);  /* RGBA8888, R in the lowest byte, LNX_SCREEN_W x LNX_SCREEN_H */
int lnx_ui_font(const void *ttf);                 /* 0 = ok; the data must stay in memory */
void lnx_ui_rect(int x, int y, int w, int h, uint32_t rgb);
void lnx_ui_round(int x, int y, int w, int h, int r, uint32_t rgb);
int lnx_ui_width(const char *utf8, int size);
/* Wraps at `w` pixels and at '\n'. Draws at most `max_lines` lines (0 = no limit); draw = 0 only measures.
   Returns the height used. */
int lnx_ui_text(int x, int y, int w, int size, uint32_t rgb, const char *utf8, int max_lines, int draw);
void lnx_ui_frame(const lnx_theme *t, const char *title, const char *right);  /* background, title band, button band */
void lnx_ui_buttons(const lnx_theme *t, const char *spec);  /* "[A] Update now  [B] Later": badges in the button band */
void lnx_ui_mark(int x, int y, int size, int mark, const lnx_theme *t);
void lnx_ui_bar(const lnx_theme *t, int x, int y, int w, int h, double fraction);
int lnx_ui_qr(int x, int y, int size, const char *text);  /* white card with the code; 0 = ok */

#ifdef __cplusplus
}
#endif
#endif /* LNX_UI_H */

#ifdef LNX_UI_IMPLEMENTATION
#ifndef LNX_UI_IMPLEMENTATION_DONE
#define LNX_UI_IMPLEMENTATION_DONE

#include <math.h>
#include <stdlib.h>
#include <string.h>

#if defined(__GNUC__)
#pragma GCC diagnostic push
#pragma GCC diagnostic ignored "-Wunused-function"
#pragma GCC diagnostic ignored "-Wsign-compare"
#endif
#define STBTT_STATIC
#define STB_TRUETYPE_IMPLEMENTATION
#include "stb_truetype.h"
#if defined(__GNUC__)
#pragma GCC diagnostic pop
#endif

static uint32_t *lnx_px;
static int lnx_stride;
static stbtt_fontinfo lnx_font;
static int lnx_font_ok;

void lnx_ui_target(uint32_t *px, int stride_px) {
    lnx_px = px;
    lnx_stride = stride_px;
}

int lnx_ui_font(const void *ttf) {
    int off = ttf ? stbtt_GetFontOffsetForIndex((const unsigned char *)ttf, 0) : -1;
    lnx_font_ok = off >= 0 && stbtt_InitFont(&lnx_font, (const unsigned char *)ttf, off);
    return lnx_font_ok ? 0 : -1;
}

static void lnx_blend(int x, int y, uint32_t rgb, int a) {
    if (x < 0 || y < 0 || x >= LNX_SCREEN_W || y >= LNX_SCREEN_H || a <= 0) return;
    uint32_t *d = &lnx_px[y * lnx_stride + x];
    int r = (int)(rgb >> 16 & 255), g = (int)(rgb >> 8 & 255), b = (int)(rgb & 255);
    int dr = (int)(*d & 255), dg = (int)(*d >> 8 & 255), db = (int)(*d >> 16 & 255);
    if (a > 255) a = 255;
    dr += (r - dr) * a / 255;
    dg += (g - dg) * a / 255;
    db += (b - db) * a / 255;
    *d = 0xFF000000u | (uint32_t)db << 16 | (uint32_t)dg << 8 | (uint32_t)dr;
}

void lnx_ui_rect(int x, int y, int w, int h, uint32_t rgb) {
    for (int j = y; j < y + h; j++)
        for (int i = x; i < x + w; i++) lnx_blend(i, j, rgb, 255);
}

void lnx_ui_round(int x, int y, int w, int h, int r, uint32_t rgb) {
    for (int j = 0; j < h; j++)
        for (int i = 0; i < w; i++) {
            float dx = i < r ? (float)r - (float)i - 0.5f : i >= w - r ? (float)i - (float)(w - r) + 0.5f : 0.0f;
            float dy = j < r ? (float)r - (float)j - 0.5f : j >= h - r ? (float)j - (float)(h - r) + 0.5f : 0.0f;
            float a = dx > 0 && dy > 0 ? (float)r - sqrtf(dx * dx + dy * dy) + 0.5f : 1.0f;
            lnx_blend(x + i, y + j, rgb, a >= 1 ? 255 : (int)(a * 255));
        }
}

static const char *lnx_utf8_next(const char *s, int *cp) {
    const unsigned char *p = (const unsigned char *)s;
    int n = *p < 0x80 ? 0 : (*p & 0xE0) == 0xC0 ? 1 : (*p & 0xF0) == 0xE0 ? 2 : (*p & 0xF8) == 0xF0 ? 3 : -1;
    int c = n <= 0 ? *p : *p & (0x3F >> n);
    if (n < 0) { *cp = '?'; return s + 1; }
    for (int i = 1; i <= n; i++) {
        if ((p[i] & 0xC0) != 0x80) { *cp = '?'; return s + i; }
        c = c << 6 | (p[i] & 0x3F);
    }
    *cp = c;
    return s + n + 1;
}

/* Draws (or measures) the bytes [s, end) on one line; returns the width. */
static float lnx_run(float x, int base, float scale, uint32_t rgb, const char *s, const char *end, int draw) {
    float x0 = x;
    int prev = 0;
    while (s < end) {
        int cp, adv, lsb;
        s = lnx_utf8_next(s, &cp);
        int g = stbtt_FindGlyphIndex(&lnx_font, cp);
        if (prev) x += scale * (float)stbtt_GetGlyphKernAdvance(&lnx_font, prev, g);
        if (draw) {
            int w, h, ox, oy;
            float ix = floorf(x);
            unsigned char *bmp = stbtt_GetGlyphBitmapSubpixel(&lnx_font, scale, scale, x - ix, 0, g, &w, &h, &ox, &oy);
            for (int j = 0; bmp && j < h; j++)
                for (int i = 0; i < w; i++) lnx_blend((int)ix + ox + i, base + oy + j, rgb, bmp[j * w + i]);
            if (bmp) stbtt_FreeBitmap(bmp, NULL);
        }
        stbtt_GetGlyphHMetrics(&lnx_font, g, &adv, &lsb);
        x += scale * (float)adv;
        prev = g;
    }
    return x - x0;
}

static float lnx_scale(int size) { return stbtt_ScaleForMappingEmToPixels(&lnx_font, (float)size); }

int lnx_ui_width(const char *s, int size) {
    return lnx_font_ok ? (int)ceilf(lnx_run(0, 0, lnx_scale(size), 0, s, s + strlen(s), 0)) : 0;
}

int lnx_ui_text(int x, int y, int w, int size, uint32_t rgb, const char *s, int max_lines, int draw) {
    int lines = 0, step = size * 14 / 10;
    if (!lnx_font_ok) return 0;
    float scale = lnx_scale(size);
    while (*s && (!max_lines || lines < max_lines)) {
        const char *p = s, *brk = NULL, *end;
        for (;;) {
            if (!*p || *p == '\n') { end = p; break; }
            if (*p == ' ') brk = p;
            int cp;
            const char *q = lnx_utf8_next(p, &cp);
            if (p > s && lnx_run(0, 0, scale, 0, s, q, 0) > (float)w) { end = brk && brk > s ? brk : p; break; }
            p = q;
        }
        if (draw) lnx_run((float)x, y + lines * step + size * 107 / 100 /* not the font's ascent: the console's would put the text higher */, scale, rgb, s, end, 1);
        lines++;
        s = *end == '\n' || *end == ' ' ? end + 1 : end;
    }
    return lines * step;
}

void lnx_ui_frame(const lnx_theme *t, const char *title, const char *right) {
    lnx_ui_rect(0, 0, LNX_SCREEN_W, LNX_SCREEN_H, t->bg);
    lnx_ui_rect(0, 0, LNX_SCREEN_W, LNX_HEADER_H, t->header_bg);
    lnx_ui_rect(0, LNX_HEADER_H, LNX_SCREEN_W, 4, t->accent_top);
    lnx_ui_rect(0, LNX_FOOTER_Y, LNX_SCREEN_W, LNX_FOOTER_H, t->footer_bg);
    lnx_ui_rect(0, LNX_FOOTER_Y - 2, LNX_SCREEN_W, 2, t->accent_bot);
    lnx_ui_text(LNX_MARGIN_X, 26, 860, 34, t->text_main, title, 1, 1);
    if (right) lnx_ui_text(LNX_SCREEN_W - LNX_MARGIN_X - lnx_ui_width(right, 20), 36, 400, 20, t->text_muted, right, 1, 1);
}

void lnx_ui_buttons(const lnx_theme *t, const char *spec) {
    int x = LNX_MARGIN_X;
    const char *p = spec;
    while ((p = strchr(p, '[')) != NULL) {
        char key[8] = {0}, label[96] = {0};
        const char *close = strchr(p, ']');
        if (!close) return;
        size_t n = (size_t)(close - p - 1);
        memcpy(key, p + 1, n < sizeof(key) ? n : sizeof(key) - 1);
        const char *next = strchr(close, '[');
        const char *from = close + 1, *to = next ? next : close + strlen(close);
        while (from < to && *from == ' ') from++;
        while (to > from && to[-1] == ' ') to--;
        n = (size_t)(to - from);
        memcpy(label, from, n < sizeof(label) ? n : sizeof(label) - 1);
        int kw = lnx_ui_width(key, 22), bw = kw + 20 > 38 ? kw + 20 : 38;
        lnx_ui_round(x, 654, bw, 38, 19, t->text_main);
        lnx_ui_text(x + (bw - kw) / 2, 659, bw, 22, t->footer_bg, key, 1, 1);
        lnx_ui_text(x + bw + 12, 659, 700, 22, t->text_main, label, 1, 1);
        x += bw + 12 + lnx_ui_width(label, 22) + 40;
        p = close + 1;
    }
}

static void lnx_line(float x0, float y0, float x1, float y1, float r, uint32_t rgb) {
    float dx = x1 - x0, dy = y1 - y0, len2 = dx * dx + dy * dy;
    for (int y = (int)(fminf(y0, y1) - r - 1); y <= (int)(fmaxf(y0, y1) + r + 1); y++)
        for (int x = (int)(fminf(x0, x1) - r - 1); x <= (int)(fmaxf(x0, x1) + r + 1); x++) {
            float px = (float)x + 0.5f - x0, py = (float)y + 0.5f - y0;
            float u = len2 > 0 ? (px * dx + py * dy) / len2 : 0;
            u = u < 0 ? 0 : u > 1 ? 1 : u;
            float d = r + 0.5f - sqrtf((px - u * dx) * (px - u * dx) + (py - u * dy) * (py - u * dy));
            if (d > 0) lnx_blend(x, y, rgb, d >= 1 ? 255 : (int)(d * 255));
        }
}

void lnx_ui_mark(int x, int y, int size, int mark, const lnx_theme *t) {
    static const uint32_t color[] = {0, 0x2EA043, 0xD9363E, 0xE09B13, 0x64748B};
    float s = (float)size, fx = (float)x, fy = (float)y, r = s * 0.055f;
    if (mark <= LNX_MARK_NONE || mark > LNX_MARK_WAIT) return;
    lnx_ui_round(x, y, size, size, size / 2, color[mark]);
    if (mark == LNX_MARK_OK) {
        lnx_line(fx + s * .28f, fy + s * .52f, fx + s * .44f, fy + s * .68f, r, t->text_main);
        lnx_line(fx + s * .44f, fy + s * .68f, fx + s * .73f, fy + s * .34f, r, t->text_main);
    } else if (mark == LNX_MARK_BAD) {
        lnx_line(fx + s * .33f, fy + s * .33f, fx + s * .67f, fy + s * .67f, r, t->text_main);
        lnx_line(fx + s * .67f, fy + s * .33f, fx + s * .33f, fy + s * .67f, r, t->text_main);
    } else if (mark == LNX_MARK_WARN) {
        lnx_line(fx + s * .5f, fy + s * .24f, fx + s * .5f, fy + s * .56f, r, t->text_main);
        lnx_line(fx + s * .5f, fy + s * .74f, fx + s * .5f, fy + s * .74f, r * 1.2f, t->text_main);
    } else {
        for (int i = 0; i < 3; i++) lnx_line(fx + s * (.3f + .2f * (float)i), fy + s * .5f, fx + s * (.3f + .2f * (float)i), fy + s * .5f, r * 1.1f, t->text_main);
    }
}

void lnx_ui_bar(const lnx_theme *t, int x, int y, int w, int h, double f) {
    f = f < 0 ? 0 : f > 1 ? 1 : f;
    int filled = (int)(f * w);
    lnx_ui_round(x, y, w, h, h / 2, t->header_bg);
    if (filled >= h) lnx_ui_round(x, y, filled, h, h / 2, t->accent_top);
}

int lnx_ui_qr(int x, int y, int size, const char *text) {
    lnx_qr qr;
    if (lnx_qr_encode(text, &qr) != 0) return -1;
    int m = size / (qr.size + 8), o = (size - m * qr.size) / 2; /* four white modules around, as the standard asks */
    lnx_ui_round(x, y, size, size, 12, 0xFFFFFF);
    for (int j = 0; j < qr.size; j++)
        for (int i = 0; i < qr.size; i++)
            if (lnx_qr_get(&qr, i, j)) lnx_ui_rect(x + o + i * m, y + o + j * m, m, m, 0x000000);
    return 0;
}

#endif /* LNX_UI_IMPLEMENTATION_DONE */
#endif /* LNX_UI_IMPLEMENTATION */
