/* SPDX-License-Identifier: GPL-3.0-only */
/* Le choix de l'icone de batterie (app/battery.h) : niveaux, fiche USB, clignotement a 0 barre. */
#include <stdio.h>
#include "battery.h"

static int checks, fails;
#define CHECK(c, m) do { checks++; if (!(c)) { fails++; printf("FAIL %s\n", m); } } while (0)

int main(void)
{
    CHECK(battery_icon(3, 0) == (BAT_OUTLINE | BAT_SEG1 | BAT_SEG2 | BAT_SEG3), "3 : trois segments");
    CHECK(battery_icon(2, 0) == (BAT_OUTLINE | BAT_SEG1 | BAT_SEG2), "2 : deux segments");
    CHECK(battery_icon(1, 5000) == (BAT_OUTLINE | BAT_SEG1), "1 : un segment, fixe");
    CHECK(battery_icon(4, 0) == (BAT_OUTLINE | BAT_SEG1 | BAT_SEG2 | BAT_SEG3 | BAT_PLUG), "4 : fiche");
    CHECK(battery_icon(4, 1000) == battery_icon(4, 0), "4 : pas de clignotement");
    CHECK(battery_icon(-1, 0) == BAT_OUTLINE && battery_icon(-1, 1500) == BAT_OUTLINE, "-1 : contour seul, fixe");
    CHECK(battery_icon(0, 0) == BAT_OUTLINE, "0 : allumee");
    CHECK(battery_icon(0, 999) == BAT_OUTLINE, "0 : allumee jusqu'a 1 s");
    CHECK(battery_icon(0, 1000) == 0u, "0 : eteinte");
    CHECK(battery_icon(0, 1999) == 0u, "0 : eteinte jusqu'a 2 s");
    CHECK(battery_icon(0, 2000) == BAT_OUTLINE, "0 : rallumee");
    CHECK(battery_icon(0, 0xFFFFFFFFu) == 0u, "0 : tour du compteur de ms sans accroc");
    CHECK(battery_icon(7, 0) == BAT_OUTLINE, "niveau inconnu : contour seul");
    printf("%d checks, %d failed\n", checks, fails);
    return fails ? 1 : 0;
}
