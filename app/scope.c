/* SPDX-License-Identifier: GPL-3.0-only */
#include "scope.h"

/* ring et widx volatils : le compilateur garde l'ordre donnee puis widx (ecriture), widx puis donnee (lecture) ;
 * le coeur est unique et les ecritures de 32 bits sont atomiques, sans barriere materielle */
static volatile int16_t ring[SCOPE_N];
static volatile uint32_t widx;     /* nombre total de valeurs ecrites ; publie apres la valeur */
static uint32_t phase;             /* trames depuis la derniere valeur prise (interruption seule) */

void scope_feed(const int32_t *lr, uint32_t n)
{
    uint32_t i, w = widx;
    for (i = 0; i < n; i++) {
        if (++phase < SCOPE_DECIM)
            continue;
        phase = 0;
        ring[w % SCOPE_N] = (int16_t)(((lr[2u * i] + lr[2u * i + 1u]) / 2) >> 8);   /* 24 bits -> 16 bits */
        w++;
        widx = w;                  /* apres la donnee */
    }
}

uint32_t scope_read(int16_t *out, uint32_t n)
{
    uint32_t w = widx, i, first;
    if (n > SCOPE_N)
        n = SCOPE_N;
    if (n > w)
        n = w;
    first = w - n;
    for (i = 0; i < n; i++)
        out[i] = ring[(first + i) % SCOPE_N];
    return n;
}
