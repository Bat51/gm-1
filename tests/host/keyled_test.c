/* SPDX-License-Identifier: GPL-3.0-only */
/* Les touches lumineuses (app/keyled.c) : repli par octaves, compteur par touche, Note Off sans Note On, effacement. */
#include <stdio.h>
#include "keyled.h"

static int checks, fails;
#define CHECK(c, m) do { checks++; if (!(c)) { fails++; printf("FAIL %s\n", m); } } while (0)

static void test_key_of_fold(void)
{
    int n;
    CHECK(keyled_key_of(53) == 0, "53 -> 0");
    CHECK(keyled_key_of(79) == 26, "79 -> 26");
    CHECK(keyled_key_of(60) == 7, "60 -> 7 (direct)");
    CHECK(keyled_key_of(41) == 12, "41 -> 12");
    CHECK(keyled_key_of(91) == 14, "91 -> 14");
    CHECK(keyled_key_of(52) == 23, "52 -> 23");
    for (n = 0; n < 128; n++) {
        int k = keyled_key_of((uint8_t)n);
        CHECK(k >= 0 && k < KEYLED_N, "dans la plage");
        CHECK((k + KEYLED_BASE - n) % 12 == 0, "meme note");
    }
}

static void test_fold_refcount(void)
{
    keyled_clear();
    keyled_note(60, 1);
    keyled_note(48, 1);                  /* 48 se replie sur la touche de 72, pas sur celle de 60 */
    CHECK(keyled_key_of(48) == keyled_key_of(72), "48 et 72 sur la meme touche");
    keyled_note(72, 1);
    keyled_note(48, 0);
    CHECK(keyled_mask() >> keyled_key_of(72) & 1u, "reste allumee apres un seul Note Off");
    keyled_note(72, 0);
    CHECK(!(keyled_mask() >> keyled_key_of(72) & 1u), "eteinte apres le second");
    CHECK(keyled_mask() == 1u << 7, "reste 60");
}

static void test_noteoff_without_on(void)
{
    keyled_clear();
    keyled_note(60, 0);
    CHECK(keyled_mask() == 0, "Note Off seul : rien");
    keyled_note(60, 1);
    CHECK(keyled_mask() == 1u << 7, "Note On apres : allumee (pas de compteur negatif)");
    keyled_note(60, 0);
    CHECK(keyled_mask() == 0, "puis eteinte");
}

static void test_clear(void)
{
    keyled_note(60, 1);
    keyled_note(60, 1);
    keyled_clear();
    CHECK(keyled_mask() == 0, "clear : tout eteint");
    keyled_note(60, 0);
    CHECK(keyled_mask() == 0, "clear : compteurs a zero");
}

int main(void)
{
    test_key_of_fold();
    test_fold_refcount();
    test_noteoff_without_on();
    test_clear();
    printf("keyled: %d checks, %d failed\n", checks, fails);
    return fails != 0;
}
