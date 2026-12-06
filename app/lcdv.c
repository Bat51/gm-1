/* SPDX-License-Identifier: GPL-3.0-only */
/* Le LCD virtuel (lcdv.h) : pur C, sans plat.h, compile sur l'hote comme sur l'appareil. */
#include "lcdv.h"
#include "fonts.h"
#define GM_SHORT_DEFINE
#include "gm_short.h"

#define LCDV_LEVEL 0x0F         /* intensite 0-15 */
#define LCDV_DRAWN 0x10         /* dessine depuis lcdv_begin : pas de decroissance a lcdv_end */
#define LCDV_FADE 4             /* perte d'intensite par image d'un point non redessine */

static uint8_t lcdv_dot[LCDV_W * LCDV_H];
static uint8_t lcdv_clean[LCDV_H];  /* 1 = ligne de points inchangee depuis son dernier rendu ; 0 au demarrage */

/* couleurs de reference (fond, encre) en RGB 8 bits, dans l'ordre de enum lcdv_tint */
static const uint32_t LCDV_BG[TINT_N] = {0xc4c8b2, 0x9bbc0f, 0xf0a000, 0x1f55d6};
static const uint32_t LCDV_INK[TINT_N] = {0x20241c, 0x0f380f, 0x2b1400, 0xe8f0ff};

static void lcdv_set(int x, int y, uint8_t v)
{
    uint8_t *d = &lcdv_dot[y * LCDV_W + x];
    if ((*d & LCDV_LEVEL) != (v & LCDV_LEVEL)) lcdv_clean[y] = 0;
    *d = v;
}

void lcdv_clear(void)
{
    for (int y = 0; y < LCDV_H; y++)
        for (int x = 0; x < LCDV_W; x++)
            lcdv_set(x, y, 0);
}

void lcdv_px(int x, int y, int on)
{
    if (x < 0 || y < 0 || x >= LCDV_W || y >= LCDV_H) return;
    lcdv_set(x, y, on ? (uint8_t)(LCDV_LEVEL | LCDV_DRAWN) : (uint8_t)LCDV_DRAWN);
}

void lcdv_rect(int x, int y, int w, int h, int on)
{
    for (int j = y; j < y + h; j++)
        for (int i = x; i < x + w; i++)
            lcdv_px(i, j, on);
}

void lcdv_frame(int x, int y, int w, int h)
{
    if (w <= 0 || h <= 0) return;
    lcdv_rect(x, y, w, 1, 1);
    lcdv_rect(x, y + h - 1, w, 1, 1);
    lcdv_rect(x, y, 1, h, 1);
    lcdv_rect(x + w - 1, y, 1, h, 1);
}

/* un glyphe de w x h points (une ligne par octet, bit w - 1 = colonne de gauche), allume */
static void lcdv_glyph(int x, int y, const uint8_t *rows, int w, int h)
{
    for (int j = 0; j < h; j++)
        for (int i = 0; i < w; i++)
            if (rows[j] & (1u << (w - 1 - i))) lcdv_px(x + i, y + j, 1);
}

/* un texte en inverse : chaque point du pave (x - 1, y - 1) .. (x - 1 + adv * n, y + h) une seule fois, allume hors
 * des lettres, eteint dessous (sans passer par 15 : une ligne redessinee a l'identique ne change pas) */
static void lcdv_text_inv(int x, int y, const char *s, int n, int w, int h, int adv, const uint8_t *font, int first,
                          int last, int fold)
{
    for (int j = y - 1; j <= y + h; j++)
        for (int i = x - 1; i < x + adv * n; i++) {
            int on = 1;
            if (i >= x && j >= y && j < y + h) {
                int k = (i - x) / adv, c = (i - x) % adv;
                unsigned char ch = (unsigned char)s[k];
                if (fold && ch >= 'a' && ch <= 'z') ch = (unsigned char)(ch - 'a' + 'A');
                if (c < w && ch >= first && ch <= last && (font[(ch - first) * h + (j - y)] & (1u << (w - 1 - c))))
                    on = 0;
            }
            lcdv_px(i, j, on);
        }
}

int lcdv_text5(int x, int y, const char *s, int inverse)
{
    int n = 0;
    for (const char *p = s; *p; p++) n++;
    if (inverse) {
        lcdv_text_inv(x, y, s, n, 5, 7, 6, &FONT5[0][0], FONT5_FIRST, FONT5_LAST, 0);
        return x + 6 * n;
    }
    for (; *s; s++, x += 6) {
        unsigned char c = (unsigned char)*s;
        if (c >= FONT5_FIRST && c <= FONT5_LAST) lcdv_glyph(x, y, FONT5[c - FONT5_FIRST], 5, 7);
    }
    return x;
}

int lcdv_text3(int x, int y, const char *s, int inverse)
{
    int n = 0;
    for (const char *p = s; *p; p++) n++;
    if (inverse) {
        lcdv_text_inv(x, y, s, n, 3, 5, 4, &FONT3[0][0], FONT3_FIRST, FONT3_LAST, 1);
        return x + 4 * n;
    }
    for (; *s; s++, x += 4) {
        unsigned char c = (unsigned char)*s;
        if (c >= 'a' && c <= 'z') c = (unsigned char)(c - 'a' + 'A');
        if (c >= FONT3_FIRST && c <= FONT3_LAST) lcdv_glyph(x, y, FONT3[c - FONT3_FIRST], 3, 5);
    }
    return x;
}

void lcdv_begin(void)
{
    for (int k = 0; k < LCDV_W * LCDV_H; k++) lcdv_dot[k] &= LCDV_LEVEL;
}

void lcdv_decay(void)
{
    for (int y = 0; y < LCDV_H; y++) {
        uint8_t *d = &lcdv_dot[y * LCDV_W];
        for (int x = 0; x < LCDV_W; x++)
            if (!(d[x] & LCDV_DRAWN) && d[x]) {
                d[x] = d[x] > LCDV_FADE ? (uint8_t)(d[x] - LCDV_FADE) : 0;
                lcdv_clean[y] = 0;
            }
    }
}

void lcdv_end(void)
{
    lcdv_decay();
}

int lcdv_get(int x, int y)
{
    if (x < 0 || y < 0 || x >= LCDV_W || y >= LCDV_H) return 0;
    return lcdv_dot[y * LCDV_W + x] & LCDV_LEVEL;
}

uint32_t lcdv_dirty_rows(uint8_t *rows120)
{
    uint32_t n = 0;
    for (int y = 0; y < LCDV_H; y++) {
        uint8_t d = (uint8_t)!lcdv_clean[y];
        if (rows120) rows120[y] = d;
        n += d;
    }
    return n;
}

void lcdv_invalidate(void)
{
    for (int y = 0; y < LCDV_H; y++) lcdv_clean[y] = 0;
}

/* RGB 8 bits -> RGB565 natif */
static uint16_t lcdv_565(int r, int g, int b)
{
    return (uint16_t)(((r & 0xF8) << 8) | ((g & 0xFC) << 3) | (b >> 3));
}

/* a + (b - a) * num / den, par composante 8 bits */
static int lcdv_mix(uint32_t a, uint32_t b, int shift, int num, int den)
{
    int ca = (int)((a >> shift) & 0xFF), cb = (int)((b >> shift) & 0xFF);
    return ca + (cb - ca) * num / den;
}

uint16_t lcdv_color(enum lcdv_tint t, int intensity)
{
    if ((unsigned)t >= TINT_N) t = TINT_GRIS;
    if (intensity < 0) intensity = 0;
    if (intensity > 15) intensity = 15;
    uint32_t bg = LCDV_BG[t], ink = LCDV_INK[t];
    return lcdv_565(lcdv_mix(bg, ink, 16, intensity, 15), lcdv_mix(bg, ink, 8, intensity, 15),
                    lcdv_mix(bg, ink, 0, intensity, 15));
}

/* le pixel en bas a droite du bloc : la couleur du point ramenee d'un quart vers le fond */
static uint16_t lcdv_dim(enum lcdv_tint t, int intensity)
{
    uint32_t bg = LCDV_BG[t], ink = LCDV_INK[t];
    int c[3];
    for (int k = 0; k < 3; k++) {
        int shift = 16 - 8 * k;
        int full = lcdv_mix(bg, ink, shift, intensity, 15);
        int b = (int)((bg >> shift) & 0xFF);
        c[k] = full + (b - full) / 4;
    }
    return lcdv_565(c[0], c[1], c[2]);
}

void lcdv_render_band(int y_px, int h_px, uint16_t *out, enum lcdv_tint t)
{
    uint16_t pal[16], dim[16];
    if ((unsigned)t >= TINT_N) t = TINT_GRIS;
    if (y_px < 0) { out -= y_px * 2 * LCDV_W; h_px += y_px; y_px = 0; }
    if (y_px + h_px > 2 * LCDV_H) h_px = 2 * LCDV_H - y_px;
    if (h_px <= 0) return;
    for (int i = 0; i < 16; i++) {
        pal[i] = lcdv_color(t, i);
        dim[i] = lcdv_dim(t, i);
    }
    for (int py = y_px; py < y_px + h_px; py++) {
        int y = py >> 1;
        const uint8_t *d = &lcdv_dot[y * LCDV_W];
        uint16_t *o = out + (py - y_px) * 2 * LCDV_W;
        if (py & 1) {
            for (int x = 0; x < LCDV_W; x++) {
                int v = d[x] & LCDV_LEVEL;
                o[2 * x] = pal[v];
                o[2 * x + 1] = dim[v];
            }
            if (py - 1 >= y_px) lcdv_clean[y] = 1;      /* les deux lignes de pixels du point sont rendues */
        } else {
            for (int x = 0; x < LCDV_W; x++) {
                uint16_t c = pal[d[x] & LCDV_LEVEL];
                o[2 * x] = c;
                o[2 * x + 1] = c;
            }
        }
    }
}

uint32_t lcdv_ram_bytes(void)
{
    return (uint32_t)(sizeof lcdv_dot + sizeof lcdv_clean);
}
