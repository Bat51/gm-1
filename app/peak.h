/* SPDX-License-Identifier: GPL-3.0-only */
/* La crete d'une barre d'activite (inclus par ui.c ; pur C, teste sur l'hote : tests/host/ui_test.c) : un point qui
 * reste PEAK_HOLD_MS au plus haut atteint, puis tombe d'un point toutes les PEAK_FALL_MS ; une barre qui le rattrape
 * (ou le depasse) le reprend a sa hauteur et le tient a nouveau. */
#pragma once
#include <stdint.h>

#define PEAK_HOLD_MS 500u
#define PEAK_FALL_MS 50u
typedef struct {
    uint8_t hold;                        /* la hauteur atteinte, en points */
    uint32_t t;                          /* quand */
} peak_t;

static int peak_pos(const peak_t *p, uint32_t now)
{
    uint32_t age = now - p->t, fall;
    if (age < PEAK_HOLD_MS)
        return p->hold;
    fall = (age - PEAK_HOLD_MS) / PEAK_FALL_MS;
    return fall >= p->hold ? 0 : (int)(p->hold - fall);
}

/* la barre est a level points : rend la hauteur de la crete (0 : pas de crete) */
static int peak_update(peak_t *p, int level, uint32_t now)
{
    int pos = peak_pos(p, now);
    if (level > 0 && level >= pos) {
        p->hold = (uint8_t)level;
        p->t = now;
        return level;
    }
    if (!pos)
        p->hold = 0;                     /* (et plus de rebouclage du temps : tombee pour de bon) */
    return pos;
}
