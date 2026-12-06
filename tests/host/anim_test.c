/* SPDX-License-Identifier: GPL-3.0-only */
/* Le demarrage pixel-art et la veille (app/anim.h) : le logo qui se dessine point par point en 1 500 ms, la regle
 * de veille (60 s sans activite), ce qui reveille (MIDI de canal, SysEx ; ni horloge F8 ni Active Sensing FE) et le
 * cout de l'animation de veille en bandes de 16 lignes de pixels (8 lignes de points). */
#include <stdio.h>
#include "anim.h"
#include "lcdv.h"

static int checks, fails;
#define CHECK(c, m) do { checks++; if (!(c)) { fails++; printf("FAIL %s\n", m); } } while (0)

static int lit(void)                     /* les points allumes (a fond) */
{
    int n = 0;
    for (int y = 0; y < LCDV_H; y++)
        for (int x = 0; x < LCDV_W; x++)
            n += lcdv_get(x, y) == 15;
    return n;
}

static int boot_at(uint32_t t)           /* une image du demarrage a l'instant t, sur un ecran vide */
{
    lcdv_clear();
    lcdv_begin();
    anim_boot_draw(t);
    lcdv_end();
    return lit();
}

static void test_boot_progresses_and_ends(void)
{
    int n0 = boot_at(0), n1 = boot_at(400), n2 = boot_at(800), n3 = boot_at(1200), n4 = boot_at(1500),
        n5 = boot_at(3000);
    printf("  demarrage : %d %d %d %d %d %d points\n", n0, n1, n2, n3, n4, n5);
    CHECK(n0 < 20, "t = 0 : presque rien");
    CHECK(n0 < n1 && n1 < n2 && n2 < n3 && n3 < n4, "le logo se dessine peu a peu");
    CHECK(n4 > 400, "a la fin : le logo entier (des centaines de points)");
    CHECK(n4 == n5, "apres la fin : l'image ne change plus");
    CHECK(!anim_boot_done(0) && !anim_boot_done(1499) && anim_boot_done(1500) && anim_boot_done(60000),
          "fini a 1 500 ms");
    {
        int prev = 0, mono = 1;
        for (uint32_t t = 0; t <= 1500; t += 25) {   /* jamais de recul : un point allume le reste */
            int n = boot_at(t);
            if (n < prev)
                mono = 0;
            prev = n;
        }
        CHECK(mono, "le nombre de points ne recule jamais");
    }
}

static void test_sleep_threshold(void)
{
    CHECK(VEILLE_MS == 60000u, "seuil : 60 s");
    CHECK(!veille_active(0, 0) && !veille_active(59999, 0), "avant 60 s : eveille");
    CHECK(veille_active(60000, 0) && veille_active(600000, 0), "a 60 s : veille");
    CHECK(!veille_active(100000, 50000) && veille_active(110000, 50000), "depuis la derniere activite");
    CHECK(!veille_active(10000, 0xFFFFF000u) && veille_active(70000, 0xFFFFF000u), "passage de plat_ms par zero");
}

static void test_activity_in_future_not_asleep(void)
{
    /* now lu avant une activite posee dans la meme passe (wake : plat_ms une milliseconde plus tard) */
    CHECK(!veille_active(1000, 1001) && !veille_active(0, 1) && !veille_active(0xFFFFFFFFu, 0),
          "derniere activite dans le futur : eveille");
    CHECK(veille_active(61001, 1001), "mais la veille vient bien 60 s apres");
}

static uint32_t pk(uint32_t cin, uint32_t st, uint32_t d1, uint32_t d2)
{
    return cin | st << 8 | d1 << 16 | d2 << 24;
}

static void test_what_wakes(void)
{
    CHECK(veille_pkt_wakes(pk(0x9, 0x90, 60, 100)), "Note On");
    CHECK(veille_pkt_wakes(pk(0x8, 0x83, 60, 0)), "Note Off");
    CHECK(veille_pkt_wakes(pk(0xB, 0xB0, 7, 100)) && veille_pkt_wakes(pk(0xC, 0xC9, 5, 0)) &&
          veille_pkt_wakes(pk(0xE, 0xE1, 0, 64)), "CC, Program Change, Pitch Bend");
    CHECK(veille_pkt_wakes(pk(0x4, 0xF0, 0x7E, 0x7F)) && veille_pkt_wakes(pk(0x7, 0x09, 0x01, 0xF7)) &&
          veille_pkt_wakes(pk(0x5, 0xF7, 0, 0)), "SysEx");
    CHECK(!veille_pkt_wakes(pk(0xF, 0xF8, 0, 0)), "horloge F8 : non");
    CHECK(!veille_pkt_wakes(pk(0xF, 0xFE, 0, 0)), "Active Sensing FE : non");
    CHECK(!veille_pkt_wakes(pk(0xF, 0xFA, 0, 0)) && !veille_pkt_wakes(pk(0xF, 0xFC, 0, 0)),
          "Start / Stop (temps reel) : non");
    CHECK(!veille_pkt_wakes(0), "paquet vide : non");
    CHECK(!veille_pkt_wakes(pk(0x5, 0xF6, 0, 0)), "Tune Request (CIN 5) : non");
    CHECK(!veille_pkt_wakes(pk(0x5, 0xF1, 0, 0)), "statut seul F1 (CIN 5) : non");
    CHECK(!veille_pkt_wakes(pk(0x2, 0xF3, 1, 0)) && !veille_pkt_wakes(pk(0x3, 0xF2, 0, 0)),
          "systeme commun 2 et 3 octets : non");
}

static void test_sleep_is_cheap(void)
{
    static uint16_t band[240 * 16];
    uint8_t rows[LCDV_H];
    uint32_t t, total = 0, worst = 0, frames = 0, moving = 0;
    int all_in = 1;
    lcdv_clear();
    for (t = 0; t < 120000u; t += 100u) {    /* deux minutes de veille a 10 images/s */
        uint32_t bands = 0;
        lcdv_begin();
        anim_sleep_draw(t);
        lcdv_end();
        lcdv_dirty_rows(rows);
        for (int b = 0; b < 15; b++) {
            int d = 0;
            for (int r = 0; r < 8; r++)
                d |= rows[b * 8 + r];
            if (d) {
                bands++;
                lcdv_render_band(b * 16, 16, band, TINT_GRIS);
            }
        }
        if (t >= 1000u) {                    /* (la premiere image dessine tout) */
            total += bands;
            frames++;
            if (bands > worst)
                worst = bands;
            moving += bands > 0;
        }
        if (lit() < 200)
            all_in = 0;
    }
    printf("  veille : %u bandes par image en moyenne (x100), %u au pire\n", total * 100u / frames, worst);
    CHECK(moving == frames, "la veille bouge a chaque image (animation)");
    CHECK(worst <= 8u, "au pire 8 bandes par image (deux passages de boucle)");
    CHECK(total <= 5u * frames, "en moyenne 5 bandes par image au plus");
    CHECK(all_in, "le logo reste visible tout du long");
}

int main(void)
{
    test_boot_progresses_and_ends();
    test_sleep_threshold();
    test_activity_in_future_not_asleep();
    test_what_wakes();
    test_sleep_is_cheap();
    printf("%d checks, %d fails\n", checks, fails);
    return fails != 0;
}
