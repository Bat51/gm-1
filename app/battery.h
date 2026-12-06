/* SPDX-License-Identifier: GPL-3.0-only */
/* L'icone de batterie de l'en-tete (inclus par ui.c ; pur C, teste sur l'hote : tests/host/battery_test.c).
 * level = plat_battery() : 0..3 barres, 4 l'USB alimente le FM-1, -1 pas encore lu. Rend les elements a dessiner :
 * le contour, 0..3 segments, la fiche. 0 barre : l'icone clignote (BAT_BLINK_MS allumee, autant eteinte) ; le
 * rythme ne depend que de now_ms, donc l'ecran ne se redessine qu'a chaque phase (une bande par seconde). */
#pragma once
#include <stdint.h>

#define BAT_OUTLINE 1u
#define BAT_SEG1 2u                      /* le segment i : BAT_SEG1 << i */
#define BAT_SEG2 4u
#define BAT_SEG3 8u
#define BAT_PLUG 16u
#define BAT_BLINK_MS 1000u

static uint32_t battery_icon(int level, uint32_t now_ms)
{
    switch (level) {
    case 1:
        return BAT_OUTLINE | BAT_SEG1;
    case 2:
        return BAT_OUTLINE | BAT_SEG1 | BAT_SEG2;
    case 3:
        return BAT_OUTLINE | BAT_SEG1 | BAT_SEG2 | BAT_SEG3;
    case 4:
        return BAT_OUTLINE | BAT_SEG1 | BAT_SEG2 | BAT_SEG3 | BAT_PLUG;
    case 0:
        return (now_ms / BAT_BLINK_MS) & 1u ? 0u : BAT_OUTLINE;   /* clignote : allumee d'abord */
    default:
        return BAT_OUTLINE;              /* pas encore lu : le contour seul */
    }
}
