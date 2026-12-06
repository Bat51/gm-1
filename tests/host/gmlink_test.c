/* SPDX-License-Identifier: GPL-3.0-only */
#include <stdio.h>
#include "gmlink.h"

static int checks, fails;
#define CHECK(c, m) do { checks++; if (!(c)) { fails++; printf("FAIL %s\n", m); } } while (0)

int main(void)
{
    gmlink_t s = {0};
    CHECK(gmlink_poll(&s, 5, 2, 1, 0) == 0, "premier appel : rien");
    CHECK(gmlink_poll(&s, 5, 2, 1, 0) == 0, "etat stable : rien");
    CHECK(gmlink_poll(&s, 6, 2, 1, 0) == 1, "nouvelle connexion USB");
    CHECK(gmlink_poll(&s, 6, 2, 1, 0) == 0, "puis stable");
    CHECK(gmlink_poll(&s, 6, 0, 1, 0) == 1, "session USB perdue");
    CHECK(gmlink_poll(&s, 6, 3, 1, 0) == 1, "nouvelle session USB");
    CHECK(gmlink_poll(&s, 6, 3, 1, 1) == 0, "BLE connecte : pas une perte");
    CHECK(gmlink_poll(&s, 6, 3, 1, 1) == 0, "BLE stable");
    CHECK(gmlink_poll(&s, 6, 3, 1, 0) == 2, "BLE perdu");
    CHECK(gmlink_poll(&s, 6, 3, 1, 0) == 0, "BLE deja perdu");
    CHECK(gmlink_poll(&s, 6, 3, 1, 1) == 0, "BLE de retour");
    CHECK(gmlink_poll(&s, 7, 3, 1, 0) == 3, "USB et BLE ensemble");
    /* le cable arrache : la session ne change pas, seul "USB actif" (plat_battery == 4) tombe */
    gmlink_t u = {0};
    CHECK(gmlink_poll(&u, 1, 2, 1, 0) == 0, "usb_up : pas de perte au demarrage");
    CHECK(gmlink_poll(&u, 1, 2, 0, 0) == 1, "usb_up tombe, session identique : USB perdu");
    CHECK(gmlink_poll(&u, 1, 2, 0, 0) == 0, "pas de repetition tant que usb_up reste a 0");
    CHECK(gmlink_poll(&u, 1, 2, 1, 0) == 0, "usb_up revient : pas une perte");
    gmlink_t v = {0};
    CHECK(gmlink_poll(&v, 1, 0, 0, 0) == 0 && gmlink_poll(&v, 1, 0, 0, 0) == 0, "jamais actif : pas de panic");
    printf("%d checks, %d failed\n", checks, fails);
    return fails ? 1 : 0;
}
