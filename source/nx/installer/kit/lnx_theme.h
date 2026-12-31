/*
 * lnx_theme.h — Shared visual identity presets for leleletus Switch 1 / Switch 2 ports.
 * Matches the INC-77 Funkin layout (dark background, top title band, crisp accent rules,
 * bottom button bar) with per-port accent colors so every port feels like the same family.
 */
#ifndef LNX_THEME_H
#define LNX_THEME_H

#include <stdint.h>

typedef struct {
    const char *port_name;
    uint32_t bg;          /* 0xRRGGBB main background */
    uint32_t card_bg;     /* 0xRRGGBB panel/card surface */
    uint32_t header_bg;   /* 0xRRGGBB top band */
    uint32_t footer_bg;   /* 0xRRGGBB bottom band */
    uint32_t accent_top;  /* 0xRRGGBB 4px rule under header + progress bar */
    uint32_t accent_bot;  /* 0xRRGGBB 2px rule above footer + secondary highlight */
    uint32_t text_main;   /* 0xRRGGBB titles / footer */
    uint32_t text_body;   /* 0xRRGGBB body copy */
    uint32_t text_muted;  /* 0xRRGGBB secondary notes */
    uint32_t warn_bg;     /* 0xRRGGBB warning callout (e.g. dev build) */
    uint32_t warn_text;   /* 0xRRGGBB warning text */
} lnx_theme;

/* Official leleletus family theme — Funkin V-Slice (magenta + electric blue on deep indigo) */
static inline lnx_theme lnx_theme_funkin(void) {
    lnx_theme t = {
        "Friday Night Funkin' V-Slice",
        0x140C22, 0x1D1133, 0x2B1450, 0x1F1238,
        0xF2388F, 0x31A2FD,
        0xFFFFFF, 0xE0E0E8, 0x9FD3FF,
        0x3B2314, 0xFFCC80
    };
    return t;
}

/* NSMBWnx (classic Mario red + coin gold on deep navy slate) */
static inline lnx_theme lnx_theme_nsmbw(void) {
    lnx_theme t = {
        "New Super Mario Bros. Wii",
        0x0E1624, 0x162238, 0x1E2E4A, 0x131D30,
        0xE52521, 0xFBD000,
        0xFFFFFF, 0xE2E8F0, 0x93C5FD,
        0x3B2314, 0xFFCC80
    };
    return t;
}

/* Let's Sing (stage violet + warm neon cyan) */
static inline lnx_theme lnx_theme_letssing(void) {
    lnx_theme t = {
        "Let's Sing",
        0x110E22, 0x1A1533, 0x261B4D, 0x18132E,
        0x8B5CF6, 0x22D3EE,
        0xFFFFFF, 0xE4E2F0, 0xA5F3FC,
        0x3B2314, 0xFFCC80
    };
    return t;
}

/* Flappy Monster (fresh arcade emerald + sky) */
static inline lnx_theme lnx_theme_flappy(void) {
    lnx_theme t = {
        "Flappy Monster",
        0x0B1F1C, 0x112E2A, 0x163D37, 0x0F2623,
        0x22C55E, 0x38BDF8,
        0xFFFFFF, 0xDCFCE7, 0xBAE6FD,
        0x3B2314, 0xFFCC80
    };
    return t;
}

/* Layout constants for 1280x720 (shared across every port) */
#define LNX_SCREEN_W      1280
#define LNX_SCREEN_H      720
#define LNX_HEADER_H      96
#define LNX_FOOTER_Y      626
#define LNX_FOOTER_H      94
#define LNX_MARGIN_X      60
#define LNX_CONTENT_W     1160
#define LNX_BAR_Y         566
#define LNX_BAR_H         22

#endif /* LNX_THEME_H */
