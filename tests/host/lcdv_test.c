/* SPDX-License-Identifier: GPL-3.0-only */
/* Le LCD virtuel (app/lcdv.c), les polices (app/fonts.h) et les noms courts (app/gm_short.h). Le journal montre aussi
 * quelques textes en "art ASCII" pour juger les glyphes a l'oeil. */
#include <stdio.h>
#include <string.h>
#include "lcdv.h"
#include "gm_short.h"

static int checks, fails;
#define CHECK(c, m) do { checks++; if (!(c)) { fails++; printf("FAIL %s\n", m); } } while (0)

static int count_on(int x0, int y0, int w, int h)
{
    int n = 0;
    for (int y = y0; y < y0 + h; y++)
        for (int x = x0; x < x0 + w; x++)
            n += lcdv_get(x, y) != 0;
    return n;
}

/* les points d'une zone en '#' et '.', pour l'oeil */
static void dump(const char *title, int x0, int y0, int w, int h)
{
    printf("--- %s\n", title);
    for (int y = y0; y < y0 + h; y++) {
        for (int x = x0; x < x0 + w; x++)
            putchar(lcdv_get(x, y) ? '#' : '.');
        putchar('\n');
    }
}

static void test_px_and_clear(void)
{
    lcdv_clear();
    CHECK(count_on(0, 0, LCDV_W, LCDV_H) == 0, "clear : tout eteint");
    lcdv_px(3, 4, 1);
    CHECK(lcdv_get(3, 4) == 15, "px : un point dessine vaut 15");
    lcdv_px(-1, 0, 1); lcdv_px(LCDV_W, 0, 1); lcdv_px(0, LCDV_H, 1); lcdv_px(0, -5, 1);
    CHECK(count_on(0, 0, LCDV_W, LCDV_H) == 1, "px hors grille : rien");
    lcdv_px(3, 4, 0);
    CHECK(lcdv_get(3, 4) == 0, "px on = 0 : eteint tout de suite");
    lcdv_rect(10, 10, 5, 3, 1);
    CHECK(count_on(0, 0, LCDV_W, LCDV_H) == 15, "rect plein 5 x 3");
    lcdv_rect(118, 118, 10, 10, 1);
    CHECK(count_on(118, 118, 2, 2) == 4, "rect coupe au bord");
    lcdv_clear();
    lcdv_frame(20, 20, 6, 4);
    CHECK(count_on(0, 0, LCDV_W, LCDV_H) == 16 && lcdv_get(21, 21) == 0, "frame : contour seulement");
    lcdv_clear();
    CHECK(count_on(0, 0, LCDV_W, LCDV_H) == 0, "clear apres dessins");
}

static void test_text5_width(void)
{
    lcdv_clear();
    int x = lcdv_text5(10, 20, "GM-1", 0);
    CHECK(x == 10 + 4 * 6, "text5 : avance 6 par caractere");
    CHECK(count_on(0, 0, LCDV_W, LCDV_H) == count_on(10, 20, 24, 7), "text5 : rien hors des cellules");
    CHECK(count_on(10, 20, 5, 7) > 0 && count_on(28, 20, 5, 7) > 0, "text5 : G et 1 dessines");
    CHECK(count_on(15, 20, 1, 7) == 0, "text5 : colonne d'espacement vide");
    dump("text5 GM-1", 9, 19, 26, 9);
    lcdv_clear();
    x = lcdv_text5(10, 20, "AB", 1);
    CHECK(x == 22, "text5 inverse : meme avance");
    CHECK(lcdv_get(9, 19) == 15 && lcdv_get(21, 27) == 15 && lcdv_get(22, 27) == 0, "text5 inverse : pave avec marge d'un point");
    CHECK(lcdv_get(11, 20) == 0 && lcdv_get(10, 20) == 15, "text5 inverse : lettre eteinte (haut du A), fond allume");
    CHECK(count_on(0, 0, LCDV_W, LCDV_H) == count_on(9, 19, 13, 9), "text5 inverse : rien hors du pave");
    /* art ASCII pour l'oeil */
    lcdv_clear();
    lcdv_text5(0, 0, "03 GRAND PIANO", 0);
    lcdv_text5(0, 9, "GM-1 VOICES 24", 0);
    lcdv_text5(0, 18, "gjpqy Bright!", 0);
    lcdv_text5(0, 27, "0123456789", 0);
    lcdv_text5(0, 36, "TINT:", 1);
    dump("text5", 0, 0, 86, 45);
}

static void test_text3_all_glyphs(void)
{
    const char *set = "ABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789 .-+";
    for (const char *p = set; *p; p++) {
        char s[2] = {*p, 0};
        lcdv_clear();
        int x = lcdv_text3(50, 50, s, 0);
        char m[64];
        snprintf(m, sizeof m, "text3 '%c' : avance 4", *p);
        CHECK(x == 54, m);
        snprintf(m, sizeof m, "text3 '%c' : rien hors de 3 x 5", *p);
        CHECK(count_on(0, 0, LCDV_W, LCDV_H) == count_on(50, 50, 3, 5), m);
        snprintf(m, sizeof m, "text3 '%c' : dessine", *p);
        CHECK(*p == ' ' ? count_on(50, 50, 3, 5) == 0 : count_on(50, 50, 3, 5) > 0, m);
    }
    /* deux glyphes differents ne se ressemblent pas */
    uint8_t g[40][15];
    for (int i = 0; set[i]; i++) {
        char s[2] = {set[i], 0};
        lcdv_clear();
        lcdv_text3(0, 0, s, 0);
        for (int k = 0; k < 15; k++) g[i][k] = (uint8_t)lcdv_get(k % 3, k / 3);
    }
    int same = 0;
    for (int i = 0; set[i]; i++)
        for (int j = i + 1; set[j]; j++)
            same += memcmp(g[i], g[j], 15) == 0;
    CHECK(same == 0, "text3 : glyphes tous differents");
    lcdv_clear();
    lcdv_text3(0, 0, "abc", 0);
    int lower = count_on(0, 0, 12, 5);
    lcdv_clear();
    lcdv_text3(0, 0, "ABC", 0);
    CHECK(lower == count_on(0, 0, 12, 5) && lower > 0, "text3 : minuscules en majuscules");
    lcdv_clear();
    lcdv_text3(0, 0, "ABCDEFGHIJKLMNOPQRSTUVWXYZ", 0);
    lcdv_text3(0, 7, "0123456789 .-+", 0);
    lcdv_text3(0, 14, "01 PIANO 1  10 DRUMS", 0);
    lcdv_text3(0, 21, "02 E.PNO 2", 1);
    dump("text3", 0, 0, 104, 28);
}

static void test_decay_persistence(void)
{
    lcdv_clear();
    lcdv_begin();
    lcdv_px(5, 5, 1);
    lcdv_px(6, 6, 1);
    lcdv_end();
    CHECK(lcdv_get(5, 5) == 15, "image 1 : dessine, 15");
    const int want[] = {11, 7, 3, 0, 0};
    for (int i = 0; i < 5; i++) {
        lcdv_begin();
        lcdv_px(6, 6, 1);           /* lui est redessine a chaque image */
        lcdv_end();
        char m[64];
        snprintf(m, sizeof m, "remanence image %d : %d", i + 2, want[i]);
        CHECK(lcdv_get(5, 5) == want[i], m);
        CHECK(lcdv_get(6, 6) == 15, "point redessine : reste a 15");
    }
    lcdv_begin();
    lcdv_px(5, 5, 1);
    lcdv_end();
    CHECK(lcdv_get(5, 5) == 15, "redessine pendant la decroissance : 15");
    lcdv_clear();
    lcdv_px(1, 1, 1);
    lcdv_begin();
    lcdv_decay();
    CHECK(lcdv_get(1, 1) == 11, "lcdv_decay seul : - 4");
}

static uint16_t rgb(uint32_t c)
{
    return (uint16_t)((((c >> 16) & 0xF8) << 8) | (((c >> 8) & 0xFC) << 3) | ((c & 0xFF) >> 3));
}

static void test_color_interpolation(void)
{
    const uint32_t bg[TINT_N] = {0xc4c8b2, 0x9bbc0f, 0xf0a000, 0x1f55d6};
    const uint32_t ink[TINT_N] = {0x20241c, 0x0f380f, 0x2b1400, 0xe8f0ff};
    for (int t = 0; t < TINT_N; t++) {
        char m[64];
        snprintf(m, sizeof m, "teinte %d : intensite 0 = fond", t);
        CHECK(lcdv_color((enum lcdv_tint)t, 0) == rgb(bg[t]), m);
        snprintf(m, sizeof m, "teinte %d : intensite 15 = encre", t);
        CHECK(lcdv_color((enum lcdv_tint)t, 15) == rgb(ink[t]), m);
    }
    /* au milieu : rouge du gris entre c4 et 20 */
    uint16_t c = lcdv_color(TINT_GRIS, 8);
    int r = (c >> 11) << 3;
    CHECK(r > 0x20 && r < 0xc4, "teinte grise, intensite 8 : entre fond et encre");
    CHECK(lcdv_color(TINT_GRIS, -3) == rgb(bg[0]) && lcdv_color(TINT_GRIS, 99) == rgb(ink[0]), "intensite bornee");
}

static void test_render_band_visible_dot(void)
{
    static uint16_t out[240 * 4];
    lcdv_clear();
    lcdv_px(0, 0, 1);
    lcdv_px(119, 1, 1);
    lcdv_render_band(0, 4, out, TINT_GRIS);
    uint16_t ink = lcdv_color(TINT_GRIS, 15), bg = lcdv_color(TINT_GRIS, 0);
    CHECK(out[0] == ink && out[1] == ink && out[240] == ink, "bloc 2 x 2 : trois pixels a l'encre");
    CHECK(out[241] != ink && out[241] != bg, "bloc 2 x 2 : bas droite attenue");
    /* attenue d'un quart vers le fond : rouge = encre + (fond - encre) / 4 */
    int r = (out[241] >> 11) << 3;
    CHECK(r >= 0x20 + (0xc4 - 0x20) / 4 - 9 && r <= 0x20 + (0xc4 - 0x20) / 4 + 9, "attenuation d'un quart");
    CHECK(out[2] == bg && out[243] == bg, "point eteint : fond, meme en bas a droite");
    CHECK(out[2 * 240 + 238] == ink && out[3 * 240 + 239] != ink, "point (119, 1) : pixels 238..239 des lignes 2..3");
    /* une bande qui ne commence pas a 0 */
    lcdv_render_band(2, 2, out, TINT_GRIS);
    CHECK(out[238] == ink && out[0] == bg, "bande decalee : ligne 2 en tete");
}

static void test_dirty_rows(void)
{
    static uint16_t out[240 * 240];
    uint8_t rows[LCDV_H];
    lcdv_clear();
    lcdv_invalidate();
    CHECK(lcdv_dirty_rows(rows) == LCDV_H, "invalidate : tout a renvoyer");
    lcdv_render_band(0, 240, out, TINT_GRIS);
    CHECK(lcdv_dirty_rows(rows) == 0, "apres rendu complet : rien");
    lcdv_px(7, 30, 1);
    lcdv_px(8, 30, 1);
    lcdv_px(9, 100, 1);
    CHECK(lcdv_dirty_rows(rows) == 2 && rows[30] && rows[100] && !rows[29], "deux lignes changees");
    lcdv_px(7, 50, 0);              /* deja eteint : pas un changement */
    CHECK(lcdv_dirty_rows(0) == 2, "eteindre un point eteint : rien");
    lcdv_render_band(60, 2, out + 60 * 240, TINT_GRIS);     /* ligne de points 30 */
    CHECK(lcdv_dirty_rows(rows) == 1 && !rows[30] && rows[100], "bande rendue : sa ligne nettoyee");
    lcdv_render_band(199, 2, out, TINT_GRIS);               /* 199..200 : la ligne 100 a moitie */
    CHECK(rows[100] && lcdv_dirty_rows(rows) == 1, "ligne a moitie rendue : encore a renvoyer");
    lcdv_render_band(0, 240, out, TINT_GRIS);
    lcdv_begin();
    lcdv_end();                     /* les trois points decroissent : lignes 30 et 100 changent */
    CHECK(lcdv_dirty_rows(rows) == 2 && rows[30] && rows[100], "decroissance : lignes changees");
    lcdv_render_band(0, 240, out, TINT_GRIS);
    lcdv_begin();
    lcdv_px(9, 100, 1);
    lcdv_end();
    CHECK(rows[100] && lcdv_dirty_rows(rows) == 2, "redessine (11 -> 15) et decroissance");
}

/* un texte en inverse redessine a l'identique d'une image a l'autre : aucune ligne a renvoyer (le pave puis les
 * lettres eteintes ne doivent pas faire "changer" les points des lettres en passant par 15) */
static void test_inverse_redraw_not_dirty(void)
{
    static uint16_t out[240 * 240];
    lcdv_clear();
    lcdv_begin();
    lcdv_text5(10, 10, "GM-1", 1);
    lcdv_text3(10, 30, "PIANO 1", 1);
    lcdv_end();
    lcdv_render_band(0, 240, out, TINT_GRIS);
    CHECK(lcdv_dirty_rows(0) == 0, "inverse : tout rendu");
    lcdv_begin();
    lcdv_text5(10, 10, "GM-1", 1);
    lcdv_text3(10, 30, "PIANO 1", 1);
    lcdv_end();
    CHECK(lcdv_dirty_rows(0) == 0, "inverse redessine a l'identique : rien a renvoyer");
    CHECK(lcdv_get(9, 9) == 15 && lcdv_get(10 + 6 * 4 - 1, 17) == 15, "inverse : coins du pave allumes");
    CHECK(lcdv_get(10, 10) == 15 && lcdv_get(12, 10) == 0, "inverse : G eteint dans le pave");
}

static void test_short_names(void)
{
    int bad = 0, empty = 0;
    for (int i = 0; i < 128; i++) {
        const char *s = GM_SHORT[i];
        if (!s || !*s) { empty++; continue; }
        if (strlen(s) > 7) { bad++; printf("trop long : %d %s\n", i, s); }
        for (const char *p = s; *p; p++)
            if (!((*p >= 'A' && *p <= 'Z') || (*p >= '0' && *p <= '9') || strchr(" .-+", *p))) {
                bad++;
                printf("caractere interdit : %d %s\n", i, s);
                break;
            }
    }
    CHECK(empty == 0, "noms courts : 128 non vides");
    CHECK(bad == 0, "noms courts : <= 7 caracteres, A-Z 0-9 espace . - +");
    CHECK(strcmp(GM_SHORT[0], "PIANO 1") == 0, "noms courts : 0 = PIANO 1");
    int dup = 0;
    for (int i = 0; i < 128; i++)
        for (int j = i + 1; j < 128; j++)
            dup += strcmp(GM_SHORT[i], GM_SHORT[j]) == 0;
    CHECK(dup == 0, "noms courts : tous differents");
    lcdv_clear();
    for (int i = 0; i < 16; i++)
        lcdv_text3((i / 8) * 60, (i % 8) * 7, GM_SHORT[i * 8], 0);
    dump("noms courts 3 x 5 (un sur huit)", 0, 0, 120, 56);
}

static void test_memory_budget(void)
{
    CHECK(lcdv_ram_bytes() <= 16384, "LCD virtuel : <= 16 Ko");
    CHECK(lcdv_ram_bytes() >= LCDV_W * LCDV_H, "LCD virtuel : au moins un octet par point");
    printf("LCD virtuel : %u octets\n", (unsigned)lcdv_ram_bytes());
}

int main(void)
{
    test_px_and_clear();
    test_text5_width();
    test_text3_all_glyphs();
    test_decay_persistence();
    test_color_interpolation();
    test_render_band_visible_dot();
    test_dirty_rows();
    test_inverse_redraw_not_dirty();
    test_short_names();
    test_memory_budget();
    printf("%d checks, %d failed\n", checks, fails);
    return fails ? 1 : 0;
}
