/*
 * lnx_hud.h - Performance panel for development: fps, frame times, resolution, clocks, load of each core and RAM.
 * Hidden by default; holding - and + together for 1.5 seconds shows or hides it.
 *
 * It only draws a small RGBA picture in memory: each port copies it onto its screen its own way (GL, Vulkan, deko3d) and
 * measures the figures itself. No libraries, no allocations. C and C++.
 *
 *     static lnx_hud hud;            // all zero = hidden
 *     static lnx_hud_keys keys[4];   // one for each controller
 *
 *     // where the port reads the controllers, once per frame; afterwards plus/minus are what the game should see
 *     lnx_hud_buttons(&hud, &keys[i], &plus, &minus, now_ns);
 *
 *     // just before each present, always, hidden or not
 *     lnx_hud_frame(&hud, now_ns);
 *     if (lnx_hud_visible(&hud)) {
 *         int w, h, changed;
 *         const uint32_t *px = lnx_hud_draw(&hud, &stats, &w, &h, &changed);
 *         if (changed) upload(px, w, h);     // rows are LNX_HUD_W pixels long, top first, bytes R G B A
 *         copy_to_screen(w, h, scale);       // without filtering, scale = max(1, height of the screen / 360)
 *     }
 *
 * lnx_hud_buttons and lnx_hud_visible may be called from any thread; the rest from the one that presents.
 */
#ifndef LNX_HUD_INCLUDED
#define LNX_HUD_INCLUDED

#include <stdint.h>
#include <stdio.h>
#include <string.h>

#define LNX_HUD_W 150
#define LNX_HUD_H 160
#define LNX_HUD_HISTORY 60
#define LNX_HUD_HOLD_NS 1500000000ull
#define LNX_HUD_KEY_WAIT_NS 150000000ull /* - or + alone waits this long for the other one, so that pressing both does nothing in the game */
#define LNX_HUD_KEY_TAP_NS 50000000ull   /* a press shorter than that wait reaches the game when it is released, for this long */

/* What the port knows. 0 (or less than 0 in the loads) = unknown: that line is not drawn. */
typedef struct {
    int res_w, res_h;     /* picture the game draws */
    int out_w, out_h;     /* picture sent to the screen */
    int cpu_mhz, gpu_mhz;
    int cores;            /* how many of core[] are used, up to 8 */
    float core[8];        /* 0..1; less than 0 = unknown */
    float render, game;   /* share of one core used by the render and the game thread; both 0 = unknown */
    int ram_used, ram_total; /* MB */
} lnx_hud_stats;

typedef struct {
    int on;               /* atomic */
    uint64_t last, window_start;
    float hist[LNX_HUD_HISTORY], window_max, avg, max;
    int pos, count, window_frames, fps, since, height;
    uint32_t px[LNX_HUD_W * LNX_HUD_H];
} lnx_hud;

typedef struct {
    uint64_t since;       /* when both went down; 0 = they are not */
    int done, wait;
    uint64_t down[2], tap[2]; /* +, -: when it went down, 0 = up; until when a short press is given to the game */
} lnx_hud_keys;

typedef struct { int x, y, w, h; } lnx_hud_rect;

static inline int lnx_hud_visible(const lnx_hud *s) { return __atomic_load_n(&s->on, __ATOMIC_RELAXED); }
static inline void lnx_hud_show(lnx_hud *s, int on) { __atomic_store_n(&s->on, on != 0, __ATOMIC_RELAXED); }

/*
 * *plus and *minus: in, the buttons as read; out, what the game should see (neither while both are held, and until both are
 * released). 1 = it has just shown or hidden the panel. A hold counts once. Do not call it for a single Joy-Con.
 * The wait is measured in time, not in calls: nobody presses both at once, and a port may read the buttons at any rate.
 */
static inline int lnx_hud_buttons(lnx_hud *s, lnx_hud_keys *k, int *plus, int *minus, uint64_t now_ns) {
    const int in[2] = {*plus != 0, *minus != 0};
    int out[2] = {0, 0}, changed = 0, i;
    if (!now_ns) now_ns = 1;
    if (in[0] && in[1]) {
        k->wait = 1;
        if (!k->since) k->since = now_ns;
        if (!k->done && now_ns - k->since >= LNX_HUD_HOLD_NS) {
            k->done = changed = 1;
            __atomic_fetch_xor(&s->on, 1, __ATOMIC_RELAXED);
        }
    } else {
        k->since = 0;
        k->done = 0;
    }
    for (i = 0; i < 2; i++) {
        if (k->wait) {
            k->down[i] = k->tap[i] = 0;
        } else if (in[i]) {
            if (!k->down[i]) k->down[i] = now_ns;
            out[i] = now_ns - k->down[i] >= LNX_HUD_KEY_WAIT_NS;
        } else {
            if (k->down[i] && now_ns - k->down[i] < LNX_HUD_KEY_WAIT_NS) k->tap[i] = now_ns + LNX_HUD_KEY_TAP_NS;
            k->down[i] = 0;
            out[i] = now_ns < k->tap[i];
        }
    }
    if (!in[0] && !in[1]) k->wait = 0;
    *plus = out[0];
    *minus = out[1];
    return changed;
}

/* Once per present. Hidden, it only forgets what it had measured. */
static inline void lnx_hud_frame(lnx_hud *s, uint64_t now_ns) {
    if (!lnx_hud_visible(s)) {
        s->last = 0;
        return;
    }
    if (s->last) {
        const float ms = (float)(now_ns - s->last) * 1e-6f;
        s->hist[s->pos] = ms;
        s->pos = (s->pos + 1) % LNX_HUD_HISTORY;
        if (s->count < LNX_HUD_HISTORY) s->count++;
        if (ms > s->window_max) s->window_max = ms;
        s->window_frames++;
    } else {
        s->window_start = now_ns;
        s->window_frames = s->count = s->fps = s->since = 0;
        s->window_max = s->avg = s->max = 0.f;
    }
    s->last = now_ns ? now_ns : 1;
    if (s->window_frames && now_ns - s->window_start >= 500000000ull) {
        const float total = (float)(now_ns - s->window_start) * 1e-6f;
        s->fps = (int)((float)s->window_frames * 1000.f / total + 0.5f);
        s->avg = total / (float)s->window_frames;
        s->max = s->window_max;
        s->window_max = 0.f;
        s->window_frames = 0;
        s->window_start = now_ns;
    }
}

#define LNX_HUD_RGB(r, g, b) (0xFF000000u | (uint32_t)(b) << 16 | (uint32_t)(g) << 8 | (uint32_t)(r))

static inline void lnx_hud_fill(lnx_hud *s, int x, int y, int w, int h, uint32_t c) {
    int i, j;
    for (j = y < 0 ? 0 : y; j < y + h && j < LNX_HUD_H; j++)
        for (i = x < 0 ? 0 : x; i < x + w && i < LNX_HUD_W; i++) s->px[j * LNX_HUD_W + i] = c;
}

/* 5x7 letters, one byte per row, bit 4 = left column. Capitals, digits and % . / > - */
static inline const uint8_t *lnx_hud_glyph(char ch) {
    static const uint8_t digit[10][7] = {
        {14, 17, 19, 21, 25, 17, 14}, {4, 12, 4, 4, 4, 4, 14}, {14, 17, 1, 2, 4, 8, 31}, {31, 2, 4, 2, 1, 17, 14},
        {2, 6, 10, 18, 31, 2, 2}, {31, 16, 30, 1, 1, 17, 14}, {6, 8, 16, 30, 17, 17, 14}, {31, 1, 2, 4, 8, 8, 8},
        {14, 17, 17, 14, 17, 17, 14}, {14, 17, 17, 15, 1, 2, 12},
    };
    static const uint8_t alpha[26][7] = {
        {14, 17, 17, 31, 17, 17, 17}, {30, 17, 17, 30, 17, 17, 30}, {14, 17, 16, 16, 16, 17, 14}, {28, 18, 17, 17, 17, 18, 28},
        {31, 16, 16, 30, 16, 16, 31}, {31, 16, 16, 30, 16, 16, 16}, {14, 17, 16, 23, 17, 17, 15}, {17, 17, 17, 31, 17, 17, 17},
        {14, 4, 4, 4, 4, 4, 14}, {7, 2, 2, 2, 2, 18, 12}, {17, 18, 20, 24, 20, 18, 17}, {16, 16, 16, 16, 16, 16, 31},
        {17, 27, 21, 21, 17, 17, 17}, {17, 17, 25, 21, 19, 17, 17}, {14, 17, 17, 17, 17, 17, 14}, {30, 17, 17, 30, 16, 16, 16},
        {14, 17, 17, 17, 21, 18, 13}, {30, 17, 17, 30, 20, 18, 17}, {15, 16, 16, 14, 1, 1, 30}, {31, 4, 4, 4, 4, 4, 4},
        {17, 17, 17, 17, 17, 17, 14}, {17, 17, 17, 17, 17, 10, 4}, {17, 17, 17, 21, 21, 21, 10}, {17, 17, 10, 4, 10, 17, 17},
        {17, 17, 17, 10, 4, 4, 4}, {31, 1, 2, 4, 8, 16, 31},
    };
    static const uint8_t pct[7] = {24, 25, 2, 4, 8, 19, 3}, dot[7] = {0, 0, 0, 0, 0, 12, 12}, slash[7] = {0, 1, 2, 4, 8, 16, 0},
                         gt[7] = {8, 4, 2, 1, 2, 4, 8}, dash[7] = {0, 0, 0, 31, 0, 0, 0}, none[7] = {0, 0, 0, 0, 0, 0, 0};
    if (ch >= '0' && ch <= '9') return digit[ch - '0'];
    if (ch >= 'A' && ch <= 'Z') return alpha[ch - 'A'];
    return ch == '%' ? pct : ch == '.' ? dot : ch == '/' ? slash : ch == '>' ? gt : ch == '-' ? dash : none;
}

static inline void lnx_hud_text(lnx_hud *s, int x, int y, const char *t, uint32_t c, int k) {
    int r, b;
    for (; *t; t++, x += 6 * k) {
        const uint8_t *g = lnx_hud_glyph(*t);
        for (r = 0; r < 7; r++)
            for (b = 0; b < 5; b++)
                if (g[r] >> (4 - b) & 1) lnx_hud_fill(s, x + b * k, y + r * k, k, k, c);
    }
}

static inline int lnx_hud_pct(float v) { return v < 0.f ? 0 : v > 9.99f ? 999 : (int)(v * 100.f + 0.5f); }

/*
 * The picture, or NULL when hidden. It is redrawn every 6th call (10 times a second): *changed says when to upload it again.
 *
 *   60  AVG 16.7 MS         fps and mean frame time of the last half second
 *       MAX 18.0 MS         its worst frame
 *   (bars)                  the last 60 frames, 0-50 ms, marks at 16.7 and 33.3
 *   RES 1516X1080>1920X1080
 *   CPU 1020 GPU 460 MHZ
 *   C0 (bar) 35%            each core
 *   DRAW 26% GAME 55%
 *   RAM 398/3189 MB
 */
static inline const uint32_t *lnx_hud_draw(lnx_hud *s, const lnx_hud_stats *st, int *w, int *h, int *changed) {
    const uint32_t green = LNX_HUD_RGB(51, 217, 76), yellow = LNX_HUD_RGB(242, 217, 51), orange = LNX_HUD_RGB(242, 140, 38),
                   red = LNX_HUD_RGB(242, 51, 46), track = LNX_HUD_RGB(46, 46, 51), text = LNX_HUD_RGB(225, 225, 230);
    enum { M = 3, L = 9, GH = 24, BW = (LNX_HUD_W - 2 * M) / LNX_HUD_HISTORY };
    char t[64];
    int i, y = M;
    *w = LNX_HUD_W;
    *h = s->height;
    *changed = 0;
    if (!lnx_hud_visible(s)) return NULL;
    if (s->since > 0) {
        s->since--;
        return s->px;
    }
    s->since = 5;
#define LNX_HUD_MS(ms) ((ms) <= 17.5f ? green : (ms) <= 25.f ? yellow : (ms) <= 34.f ? orange : red)
#define LNX_HUD_CAP(v) ((v) > 999.f ? 999.f : (v))
    lnx_hud_fill(s, 0, 0, LNX_HUD_W, LNX_HUD_H, LNX_HUD_RGB(10, 10, 13));
    i = s->fps > 999 ? 999 : s->fps;
    snprintf(t, sizeof(t), "%d", i);
    lnx_hud_text(s, M, y, t, i >= 58 ? green : i >= 45 ? yellow : i >= 28 ? orange : red, 2);
    snprintf(t, sizeof(t), "AVG %.1f MS", (double)LNX_HUD_CAP(s->avg));
    lnx_hud_text(s, M + 60, y, t, text, 1);
    snprintf(t, sizeof(t), "MAX %.1f MS", (double)LNX_HUD_CAP(s->max));
    lnx_hud_text(s, M + 60, y + 8, t, LNX_HUD_MS(s->max), 1);
    y += 18;
    lnx_hud_fill(s, M, y, LNX_HUD_W - 2 * M, GH, track);
    for (i = 0; i < s->count; i++) {
        const float ms = s->hist[(s->pos - s->count + i + LNX_HUD_HISTORY) % LNX_HUD_HISTORY];
        int bar = (int)((ms > 50.f ? 50.f : ms) / 50.f * (float)GH);
        if (bar < 1) bar = 1;
        lnx_hud_fill(s, M + 12 + (LNX_HUD_HISTORY - s->count + i) * BW, y + GH - bar, BW, bar, LNX_HUD_MS(ms));
    }
    lnx_hud_fill(s, M, y + GH - 1 - GH * 167 / 500, LNX_HUD_W - 2 * M, 1, LNX_HUD_RGB(140, 140, 148));
    lnx_hud_fill(s, M, y + GH - 1 - GH * 333 / 500, LNX_HUD_W - 2 * M, 1, LNX_HUD_RGB(140, 140, 148));
    y += GH + 3;
    if (st->res_w > 0 && st->out_w > 0) {
        snprintf(t, sizeof(t), "RES %dX%d>%dX%d", st->res_w, st->res_h, st->out_w, st->out_h);
        lnx_hud_text(s, M, y, t, text, 1);
        y += L;
    }
    if (st->cpu_mhz > 0 || st->gpu_mhz > 0) {
        snprintf(t, sizeof(t), "CPU %d GPU %d MHZ", st->cpu_mhz, st->gpu_mhz);
        lnx_hud_text(s, M, y, t, text, 1);
        y += L;
    }
    for (i = 0; i < st->cores && i < 8; i++, y += L) {
        enum { BX = M + 16, BL = 98 };
        const float v = st->core[i];
        snprintf(t, sizeof(t), "C%d", i);
        lnx_hud_text(s, M, y, t, text, 1);
        lnx_hud_fill(s, BX, y, BL, 7, track);
        if (v < 0.f) {
            lnx_hud_text(s, BX + BL + 4, y, "--", text, 1);
            continue;
        }
        lnx_hud_fill(s, BX, y, (int)((v > 1.f ? 1.f : v) * (float)BL + 0.5f), 7, v < 0.70f ? green : v < 0.90f ? yellow : red);
        snprintf(t, sizeof(t), "%3d%%", lnx_hud_pct(v));
        lnx_hud_text(s, BX + BL + 4, y, t, text, 1);
    }
    if (st->render >= 0.f && st->game >= 0.f && st->render + st->game > 0.f) {
        snprintf(t, sizeof(t), "DRAW %d%% GAME %d%%", lnx_hud_pct(st->render), lnx_hud_pct(st->game));
        lnx_hud_text(s, M, y, t, text, 1);
        y += L;
    }
    if (st->ram_used > 0) {
        snprintf(t, sizeof(t), "RAM %d/%d MB", st->ram_used, st->ram_total);
        lnx_hud_text(s, M, y, t, text, 1);
        y += L;
    }
#undef LNX_HUD_MS
#undef LNX_HUD_CAP
    s->height = *h = y + M - 2 < LNX_HUD_H ? y + M - 2 : LNX_HUD_H;
    *changed = 1;
    return s->px;
}

/*
 * Frame counter for recordings: the low 12 bits of `n` as squares of 16 pixels at the top left of a 1280x720 screen, read by
 * switch-qa/tools/contador.py. It changes with every present, so it is not part of the picture above. `r` receives up to
 * LNX_HUD_STAMP rectangles, already multiplied by `scale` (2 for 2560x1440...): paint r[0] black and the others white. Returns
 * how many. While it is on, draw the panel from y = LNX_HUD_STAMP_BOTTOM * scale down.
 */
#define LNX_HUD_STAMP 15
#define LNX_HUD_STAMP_BOTTOM 40
static inline int lnx_hud_stamp(uint32_t n, float scale, lnx_hud_rect r[LNX_HUD_STAMP]) {
    enum { SQ = 16, BITS = 12, X = 8, Y = 8 };
    int i, k = 0, count = 0;
#define LNX_HUD_AT(v) ((int)((float)(v) * scale + 0.5f))
#define LNX_HUD_PUT(X0, Y0, X1, Y1) \
    (r[count].x = LNX_HUD_AT(X0), r[count].y = LNX_HUD_AT(Y0), r[count].w = LNX_HUD_AT(X1) - LNX_HUD_AT(X0), \
     r[count].h = LNX_HUD_AT(Y1) - LNX_HUD_AT(Y0), count++)
    LNX_HUD_PUT(X - 4, Y - 4, X + (BITS + 2) * SQ + 4, Y + SQ + 4);
    for (i = 0; i < BITS + 2; i++) { /* the first and the last are always white: the reference */
        k = X + i * SQ;
        if (i == 0 || i == BITS + 1 || (n >> (i - 1) & 1)) LNX_HUD_PUT(k, Y, k + SQ, Y + SQ);
    }
#undef LNX_HUD_PUT
#undef LNX_HUD_AT
    return count;
}

#endif
