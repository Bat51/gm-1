/* SPDX-License-Identifier: GPL-3.0-only */
/* La prise d'echantillons de l'oscilloscope (app/scope.c) : decimation, rebouclage, dernieres valeurs, silence. */
#include <stdio.h>
#include "scope.h"

static int checks, fails;
#define CHECK(c, m) do { checks++; if (!(c)) { fails++; printf("FAIL %s\n", m); } } while (0)

/* n trames dont la valeur (G = D) croit de 256 en 256 a partir de *v : une valeur 16 bits = le numero de trame */
static void feed_ramp(int32_t *v, uint32_t n)
{
    int32_t buf[64];
    while (n) {
        uint32_t k = n > 32 ? 32 : n, i;
        for (i = 0; i < k; i++)
            buf[2 * i] = buf[2 * i + 1] = (*v)++ * 256;
        scope_feed(buf, k);
        n -= k;
    }
}

static void test_decimation(void)
{
    int32_t v = 1;                       /* trames 1.. : on garde les trames 4, 8, 12... */
    int16_t o[8];
    feed_ramp(&v, 8 * SCOPE_DECIM);
    CHECK(scope_read(o, 8) == 8, "decim: 8 valeurs");
    CHECK(o[0] == 4 && o[1] == 8 && o[7] == 32, "decim: une valeur toutes les SCOPE_DECIM trames");
}

static void test_mean_and_scale(void)
{
    int32_t b[2 * SCOPE_DECIM] = {0};
    int16_t o[1];
    b[2 * (SCOPE_DECIM - 1)] = 0x7FFFFF;        /* G max, D = 0 : (G + D) / 2 puis 24 -> 16 bits */
    scope_feed(b, SCOPE_DECIM);
    CHECK(scope_read(o, 1) == 1 && o[0] == 0x3FFFFF >> 8, "echelle: (G+D)/2 en 16 bits");
}

static void test_wraparound(void)
{
    int32_t v = 1;
    int16_t o[SCOPE_N];
    feed_ramp(&v, 3 * SCOPE_N * SCOPE_DECIM / 2);     /* 1,5 tour d'anneau */
    CHECK(scope_read(o, SCOPE_N) == SCOPE_N, "wrap: anneau plein");
    CHECK(o[SCOPE_N - 1] - o[0] == (int)(SCOPE_N - 1) * (int)SCOPE_DECIM, "wrap: ordre chronologique apres rebouclage");
    CHECK(scope_read(o, 10 * SCOPE_N) == SCOPE_N, "wrap: n borne a SCOPE_N");
}

static void test_read_latest_n(void)
{
    int32_t v = 1;
    int16_t o[4];
    feed_ramp(&v, 100 * SCOPE_DECIM);
    CHECK(scope_read(o, 4) == 4, "latest: 4 valeurs");
    CHECK(o[3] == 100 * (int)SCOPE_DECIM && o[0] == 97 * (int)SCOPE_DECIM, "latest: les 4 dernieres");
}

static void test_silence_flat(void)
{
    int32_t z[64] = {0};
    int16_t o[SCOPE_N];
    uint32_t i;
    for (i = 0; i < 40; i++)
        scope_feed(z, 32);
    CHECK(scope_read(o, SCOPE_N) == SCOPE_N, "silence: anneau plein");
    for (i = 0; i < SCOPE_N; i++)
        CHECK(o[i] == 0, "silence: plat");
}

int main(void)
{
    int16_t o[4];
    CHECK(scope_read(o, 4) == 0, "vide: rien a lire");
    test_decimation();
    test_mean_and_scale();
    test_wraparound();
    test_read_latest_n();
    test_silence_flat();
    printf("%d checks, %d fails\n", checks, fails);
    return fails != 0;
}
