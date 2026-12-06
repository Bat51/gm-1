/* SPDX-License-Identifier: GPL-3.0-only */
#include "keyled.h"

static uint8_t cnt[KEYLED_N];

int keyled_key_of(uint8_t note)
{
    int n = note & 127;
    if (n < KEYLED_BASE || n >= KEYLED_BASE + KEYLED_N)
        n = 65 + ((n - 65) % 12 + 12) % 12;      /* la meme note dans l'octave du milieu */
    return n - KEYLED_BASE;
}

void keyled_note(uint8_t note, int on)
{
    int k = keyled_key_of(note);
    if (on) {
        if (cnt[k] < 255)
            cnt[k]++;
    } else if (cnt[k])
        cnt[k]--;
}

void keyled_clear(void)
{
    int k;
    for (k = 0; k < KEYLED_N; k++)
        cnt[k] = 0;
}

uint32_t keyled_mask(void)
{
    uint32_t m = 0;
    int k;
    for (k = 0; k < KEYLED_N; k++)
        if (cnt[k])
            m |= 1u << k;
    return m;
}
