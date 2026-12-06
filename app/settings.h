/* SPDX-License-Identifier: GPL-3.0-only */
/* Les reglages de GM-1, versionnes (inclus par app.c ; pur C, teste sur l'hote : tests/host/ui_test.c).
 * 0.1.x : { uint32_t magic "GM01"; uint8_t ble_off; uint8_t kbd_ch; uint8_t rsv[2]; } (8 octets, rsv a 0).
 * 0.2   : { uint32_t magic "GM01"; uint8_t version (2); uint8_t kbd_ch; uint8_t ble_off; uint8_t tint; } (8 octets).
 * L'octet 4 les distingue : ble_off (0 ou 1) en 0.1.x, version (2) ensuite. Des reglages 0.1.x prennent la teinte
 * grise ; tout le reste (rien d'enregistre, autre magie, trop court, valeur hors plage) : les reglages par defaut. */
#pragma once
#include <stdint.h>
#include <string.h>

#define SET_MAGIC 0x474D3031u            /* "GM01" */
#define SET_VERSION 2u
#define SET_TINTS 4u                     /* lcdv.h : TINT_GRIS (defaut), TINT_VERT, TINT_AMBRE, TINT_BLEU */
typedef struct {
    uint32_t magic;
    uint8_t version;                     /* SET_VERSION */
    uint8_t kbd_ch;                      /* le canal du clavier du FM-1, 0..15 (affiche 1..16) ; 0 par defaut */
    uint8_t ble_off;                     /* Bluetooth coupe (page Reglages) ; 0, par defaut : actif */
    uint8_t tint;                        /* la teinte de l'ecran (enum lcdv_tint) ; 0, par defaut : gris */
} settings_t;

static void settings_defaults(settings_t *s)
{
    memset(s, 0, sizeof *s);
    s->magic = SET_MAGIC;
    s->version = SET_VERSION;
}

/* buf : les n octets que plat_store_load a lus (n < 0 : rien d'enregistre). Rend 2 (reglages 0.2), 1 (0.1.x repris,
 * teinte grise) ou 0 (les defauts) ; s est toujours valide en sortie. */
static int settings_decode(settings_t *s, const uint8_t *buf, int n)
{
    uint32_t magic;
    settings_defaults(s);
    if (n < 8)
        return 0;
    memcpy(&magic, buf, 4);
    if (magic != SET_MAGIC)
        return 0;
    if (buf[4] == SET_VERSION) {
        if (buf[5] > 15u || buf[6] > 1u || buf[7] >= SET_TINTS)
            return 0;
        s->kbd_ch = buf[5];
        s->ble_off = buf[6];
        s->tint = buf[7];
        return 2;
    }
    if (buf[4] <= 1u && buf[5] <= 15u) {     /* 0.1.x : ble_off, kbd_ch */
        s->ble_off = buf[4];
        s->kbd_ch = buf[5];
        return 1;
    }
    return 0;
}
