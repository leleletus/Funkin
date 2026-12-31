/*
 * lnx_qr.h — Tiny, zero-dependency QR Code generator (Byte mode, ECC Level L, Versions 1..5).
 * Generates up to 37x37 module matrices (holds up to 106 bytes — plenty for any GitHub URL!).
 * Pure C99, ~160 lines, MIT-compatible clean-room implementation.
 */
#ifndef LNX_QR_H
#define LNX_QR_H

#include <stdint.h>
#include <string.h>

#define LNX_QR_MAX_SIZE 37

typedef struct {
    int size; /* modules per side: 21, 25, 29, 33, 37 */
    uint8_t modules[LNX_QR_MAX_SIZE * LNX_QR_MAX_SIZE]; /* 1 = dark, 0 = light */
} lnx_qr;

static inline int lnx_qr_get(const lnx_qr *qr, int x, int y) {
    if (x < 0 || y < 0 || x >= qr->size || y >= qr->size) return 0;
    return qr->modules[y * qr->size + x];
}

/* GF(256) with primitive poly 0x11D */
static inline uint8_t lnx_qr_gf_mul(uint8_t x, uint8_t y) {
    uint8_t r = 0;
    for (int i = 7; i >= 0; i--) {
        r = (uint8_t)((r << 1) ^ ((r >> 7) * 0x11D));
        r ^= (uint8_t)(((y >> i) & 1) * x);
    }
    return r;
}

static inline void lnx_qr_rs_gen(int degree, uint8_t *out) {
    memset(out, 0, (size_t)degree);
    out[degree - 1] = 1;
    uint8_t root = 1;
    for (int i = 0; i < degree; i++) {
        for (int j = 0; j < degree; j++) {
            out[j] = lnx_qr_gf_mul(out[j], root);
            if (j + 1 < degree) out[j] ^= out[j + 1];
        }
        root = lnx_qr_gf_mul(root, 0x02);
    }
}

static inline void lnx_qr_rs_rem(const uint8_t *data, int data_len, int ec_len, const uint8_t *gen, uint8_t *out) {
    memset(out, 0, (size_t)ec_len);
    for (int i = 0; i < data_len; i++) {
        uint8_t factor = (uint8_t)(data[i] ^ out[0]);
        memmove(out, out + 1, (size_t)(ec_len - 1));
        out[ec_len - 1] = 0;
        for (int j = 0; j < ec_len; j++)
            out[j] ^= lnx_qr_gf_mul(gen[j], factor);
    }
}

static inline void lnx_qr_put_bits(uint8_t *buf, int *bit_pos, uint32_t val, int nbits) {
    for (int i = nbits - 1; i >= 0; i--) {
        int b = (int)((val >> i) & 1);
        if (b) buf[*bit_pos >> 3] |= (uint8_t)(1 << (7 - (*bit_pos & 7)));
        (*bit_pos)++;
    }
}

static inline void lnx_qr_set_func(lnx_qr *qr, uint8_t *is_func, int x, int y, int dark) {
    if (x < 0 || y < 0 || x >= qr->size || y >= qr->size) return;
    qr->modules[y * qr->size + x] = (uint8_t)(dark ? 1 : 0);
    is_func[y * qr->size + x] = 1;
}

static inline void lnx_qr_finder(lnx_qr *qr, uint8_t *is_func, int cx, int cy) {
    for (int dy = -4; dy <= 4; dy++) {
        for (int dx = -4; dx <= 4; dx++) {
            int adx = dx < 0 ? -dx : dx;
            int ady = dy < 0 ? -dy : dy;
            int dist = adx > ady ? adx : ady;
            int dark = (dist != 2 && dist != 4);
            lnx_qr_set_func(qr, is_func, cx + dx, cy + dy, dark);
        }
    }
}

static inline void lnx_qr_align(lnx_qr *qr, uint8_t *is_func, int cx, int cy) {
    for (int dy = -2; dy <= 2; dy++) {
        for (int dx = -2; dx <= 2; dx++) {
            int adx = dx < 0 ? -dx : dx;
            int ady = dy < 0 ? -dy : dy;
            int dist = adx > ady ? adx : ady;
            lnx_qr_set_func(qr, is_func, cx + dx, cy + dy, dist != 1);
        }
    }
}

static inline void lnx_qr_format(lnx_qr *qr, uint8_t *is_func, int mask) {
    /* ECC Level L = 01 */
    int data = (1 << 3) | mask;
    int rem = data;
    for (int i = 0; i < 10; i++) rem = (rem << 1) ^ ((rem >> 9) * 0x537);
    int bits = ((data << 10) | rem) ^ 0x5412;
    int sz = qr->size;
    for (int i = 0; i <= 5; i++) lnx_qr_set_func(qr, is_func, 8, i, (bits >> i) & 1);
    lnx_qr_set_func(qr, is_func, 8, 7, (bits >> 6) & 1);
    lnx_qr_set_func(qr, is_func, 8, 8, (bits >> 7) & 1);
    lnx_qr_set_func(qr, is_func, 7, 8, (bits >> 8) & 1);
    for (int i = 9; i < 15; i++) lnx_qr_set_func(qr, is_func, 14 - i, 8, (bits >> i) & 1);
    for (int i = 0; i < 8; i++) lnx_qr_set_func(qr, is_func, sz - 1 - i, 8, (bits >> i) & 1);
    for (int i = 8; i < 15; i++) lnx_qr_set_func(qr, is_func, 8, sz - 15 + i, (bits >> i) & 1);
    lnx_qr_set_func(qr, is_func, 8, sz - 8, 1);
}

/*
 * Encodes a UTF-8 / ASCII text (up to 106 bytes) into `qr` using ECC Level L.
 * Returns 0 on success, -1 if text is too long or NULL.
 */
static inline int lnx_qr_encode(const char *text, lnx_qr *qr) {
    /* Version 1..5 ECC Level L: total_codewords, data_codewords, ec_codewords (1 block each!) */
    static const int data_cw[5] = { 19, 34, 55, 80, 108 };
    static const int ec_cw[5]   = {  7, 10, 15, 20,  26 };
    static const int align_pos[5] = { 0, 18, 22, 26, 30 };

    if (!text || !qr) return -1;
    size_t len = strlen(text);
    int ver = -1;
    for (int v = 0; v < 5; v++) {
        /* 4-bit mode + 8-bit length + 8*len data bits */
        int cap = data_cw[v] - 2;
        if ((int)len <= cap) { ver = v + 1; break; }
    }
    if (ver < 0) return -1;

    int dcw = data_cw[ver - 1];
    int ecw = ec_cw[ver - 1];
    int total_cw = dcw + ecw;
    int sz = 17 + 4 * ver;

    memset(qr, 0, sizeof(*qr));
    qr->size = sz;

    uint8_t codewords[140];
    memset(codewords, 0, sizeof(codewords));
    int bit_pos = 0;
    lnx_qr_put_bits(codewords, &bit_pos, 0x4, 4); /* Byte mode */
    lnx_qr_put_bits(codewords, &bit_pos, (uint32_t)len, 8);
    for (size_t i = 0; i < len; i++) lnx_qr_put_bits(codewords, &bit_pos, (uint8_t)text[i], 8);
    int rem_bits = dcw * 8 - bit_pos;
    int term = rem_bits < 4 ? rem_bits : 4;
    if (term > 0) lnx_qr_put_bits(codewords, &bit_pos, 0, term);
    while (bit_pos % 8 != 0) lnx_qr_put_bits(codewords, &bit_pos, 0, 1);
    int pad_idx = 0;
    while (bit_pos < dcw * 8) {
        lnx_qr_put_bits(codewords, &bit_pos, (pad_idx & 1) ? 0x11 : 0xEC, 8);
        pad_idx++;
    }

    uint8_t gen[32];
    lnx_qr_rs_gen(ecw, gen);
    lnx_qr_rs_rem(codewords, dcw, ecw, gen, codewords + dcw);

    uint8_t is_func[LNX_QR_MAX_SIZE * LNX_QR_MAX_SIZE];
    memset(is_func, 0, sizeof(is_func));

    /* Timing patterns */
    for (int i = 0; i < sz; i++) {
        lnx_qr_set_func(qr, is_func, 6, i, (i & 1) == 0);
        lnx_qr_set_func(qr, is_func, i, 6, (i & 1) == 0);
    }
    /* Finder patterns */
    lnx_qr_finder(qr, is_func, 3, 3);
    lnx_qr_finder(qr, is_func, sz - 4, 3);
    lnx_qr_finder(qr, is_func, 3, sz - 4);
    /* Alignment pattern (versions 2..5 have exactly 1 at bottom-right) */
    if (ver >= 2) lnx_qr_align(qr, is_func, align_pos[ver - 1], align_pos[ver - 1]);
    /* Reserve format info */
    lnx_qr_format(qr, is_func, 0);

    /* Place data bits in zig-zag */
    int bi = 0;
    for (int right = sz - 1; right >= 1; right -= 2) {
        if (right == 6) right = 5;
        for (int vert = 0; vert < sz; vert++) {
            for (int j = 0; j < 2; j++) {
                int x = right - j;
                int upward = ((right + 1) & 2) == 0;
                int y = upward ? sz - 1 - vert : vert;
                if (!is_func[y * sz + x] && bi < total_cw * 8) {
                    int bit = (codewords[bi >> 3] >> (7 - (bi & 7))) & 1;
                    qr->modules[y * sz + x] = (uint8_t)bit;
                    bi++;
                }
            }
        }
    }

    /* Simple mask 0 (i+j)%2==0 with proper format info — clean and valid for all readers */
    int mask = 0;
    for (int y = 0; y < sz; y++) {
        for (int x = 0; x < sz; x++) {
            if (!is_func[y * sz + x] && ((x + y) % 2 == 0))
                qr->modules[y * sz + x] ^= 1;
        }
    }
    lnx_qr_format(qr, is_func, mask);
    return 0;
}

#endif /* LNX_QR_H */
