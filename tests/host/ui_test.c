/* SPDX-License-Identifier: GPL-3.0-only */
/* Les regles pures de l'ecran de la phase 2 : les reglages versionnes (app/settings.h : lecture des reglages 0.1.1,
 * teinte grise) et les cretes des barres (app/peak.h : 500 ms tenue, puis un point toutes les 50 ms). */
#include <stdio.h>
#include <string.h>
#include "settings.h"
#include "peak.h"

static int checks, fails;
#define CHECK(c, m) do { checks++; if (!(c)) { fails++; printf("FAIL %s\n", m); } } while (0)

/* les reglages tels que GM-1 0.1.1 les enregistrait : { uint32_t magic "GM01"; ble_off; kbd_ch; rsv[2] } */
static int v1_bytes(uint8_t *b, uint8_t ble_off, uint8_t kbd_ch)
{
    uint32_t m = SET_MAGIC;
    memcpy(b, &m, 4);
    b[4] = ble_off;
    b[5] = kbd_ch;
    b[6] = b[7] = 0;
    return 8;
}

static void test_settings_v1_migrates(void)
{
    uint8_t b[16];
    settings_t s;
    int n = v1_bytes(b, 1, 6);
    memset(&s, 0x5A, sizeof s);
    CHECK(settings_decode(&s, b, n) == 1, "v1 : reconnu comme 0.1.1");
    CHECK(s.version == SET_VERSION && s.ble_off == 1 && s.kbd_ch == 6 && s.tint == 0, "v1 : repris, teinte grise");
    n = v1_bytes(b, 0, 15);
    CHECK(settings_decode(&s, b, n) == 1 && s.ble_off == 0 && s.kbd_ch == 15 && s.tint == 0, "v1 : autres valeurs");
    n = v1_bytes(b, 0, 16);                  /* canal hors plage : les defauts */
    CHECK(settings_decode(&s, b, n) == 0 && s.kbd_ch == 0 && s.ble_off == 0 && s.tint == 0, "v1 abime : defauts");
}

static void test_settings_v2_roundtrip(void)
{
    settings_t s, r;
    settings_defaults(&s);
    CHECK(s.magic == SET_MAGIC && s.version == SET_VERSION && s.tint == 0 && s.kbd_ch == 0 && !s.ble_off, "defauts");
    CHECK(sizeof s == 8u, "meme taille que les reglages 0.1.1");
    s.kbd_ch = 9;
    s.tint = 3;
    s.ble_off = 1;
    CHECK(settings_decode(&r, (const uint8_t *)&s, (int)sizeof s) == 2, "v2 : relu");
    CHECK(r.kbd_ch == 9 && r.tint == 3 && r.ble_off == 1 && r.version == SET_VERSION, "v2 : valeurs");
    s.tint = 4;                              /* teinte inconnue : les defauts */
    CHECK(settings_decode(&r, (const uint8_t *)&s, (int)sizeof s) == 0 && r.tint == 0 && r.kbd_ch == 0, "v2 abime");
}

static void test_settings_garbage(void)
{
    uint8_t b[8] = {1, 2, 3, 4, 5, 6, 7, 8};
    settings_t s;
    CHECK(settings_decode(&s, b, -1) == 0 && s.magic == SET_MAGIC && s.tint == 0, "rien d'enregistre : defauts");
    CHECK(settings_decode(&s, b, 8) == 0 && s.version == SET_VERSION, "autre magie : defauts");
    v1_bytes(b, 0, 2);
    CHECK(settings_decode(&s, b, 6) == 0, "trop court : defauts");
    b[4] = 3;                                /* ni 0.1.1 (ble_off 0/1) ni v2 */
    CHECK(settings_decode(&s, b, 8) == 0, "version inconnue : defauts");
}

static void test_peak_hold_and_fall(void)
{
    peak_t p = {0, 0};
    CHECK(peak_update(&p, 0, 100) == 0, "rien : pas de crete");
    CHECK(peak_update(&p, 10, 1000) == 10, "crete au niveau de la barre");
    CHECK(peak_update(&p, 4, 1300) == 10, "la barre retombe, la crete reste");
    CHECK(peak_update(&p, 0, 1500) == 10, "500 ms : encore la");
    CHECK(peak_update(&p, 0, 1549) == 10, "549 ms : encore la");
    CHECK(peak_update(&p, 0, 1550) == 9, "550 ms : un point plus bas");
    CHECK(peak_update(&p, 0, 1700) == 6, "700 ms : quatre points plus bas");
    CHECK(peak_update(&p, 6, 1710) == 6, "la barre a la hauteur de la crete : tenue a nouveau");
    CHECK(peak_update(&p, 0, 2209) == 6, "tenue 500 ms depuis");
    CHECK(peak_update(&p, 0, 2600) == 0, "tombee jusqu'en bas");
    CHECK(peak_update(&p, 0, 99000) == 0, "et y reste");
    CHECK(peak_update(&p, 3, 99010) == 3, "nouvelle crete");
}

int main(void)
{
    test_settings_v1_migrates();
    test_settings_v2_roundtrip();
    test_settings_garbage();
    test_peak_hold_and_fall();
    printf("%d checks, %d failed\n", checks, fails);
    return fails ? 1 : 0;
}
