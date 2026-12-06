/* SPDX-License-Identifier: GPL-3.0-only
 * Derive du gabarit de fm1-base (MPL-2.0, Copyright (C) 2026 Charles Vestal) */
/* GM-1 : module General MIDI pour le FM-1. Cet en-tete est la moitie de l'application dans le contrat avec la
 * plateforme (device/unity.c, host/plat_host.c). */
#pragma once
#include <stdint.h>
#include "plat.h"

#define APP_NAME "GM-1"
#define BLE_DEVICE_NAME "GM-1"           /* nom BLE annonce : "GM-1 XXXX" (bt/ble/ble_cfg.h, device/bt_own.c) */
#define APP_SPLASH_RGB RGB(242, 120, 72)
#define APP_BLOCK 256u                   /* trames par bloc audio : 5,8 ms a 44,1 kHz */
#define APP_BLE_AT_BOOT (!gm_ble_off())  /* Bluetooth a la mise sous tension : comme le joueur l'a laisse (REC tenu) */
int gm_ble_off(void);

/* le magasin : reglages, calibration de l'ecran (plateforme), adresse et appairage Bluetooth, et leurs decalages en flash */
enum { OBJ_SETTINGS, OBJ_PANEL, OBJ_BLE, OBJ_NOBJ };
#define APP_STORE_MAP {0xFC000u, 0xDC000u, 0xDE000u}

/* le contrat : la plateforme appelle ceci */
void app_init(void);                     /* demarrage : les reglages enregistres (ou ceux par defaut) */
void app_render(int32_t *lr, uint32_t n, uint32_t master_q12);   /* interruption audio : n trames stereo, 24 bits */
void app_panic(void);                    /* silence immediat (avant qu'une mise a jour ne reecrive la flash) */
void app_ui_init(void);                  /* le premier ecran, apres le splash */
void app_frame(void);                    /* l'interface : entrees et affichage, environ 60 fois par seconde */
void app_input_only(void);               /* entre les images : entrees seulement */
void app_say(const char *a, const char *b);   /* un court message a l'ecran et pour un lecteur d'ecran */
#define APP_SYSEX                        /* plat_usb_session (perte du lien USB) */
#define APP_SYSEX_BYTE                   /* les SysEx de l'USB, octet par octet (GM System On, Master Volume) */
int app_sysex(const uint8_t *p, uint32_t n);
void app_sysex_byte(uint8_t b);
#define APP_QUIET                        /* la premiere seconde de la radio : le moteur garde le temps, en silence */
void app_quiet(int32_t *lr, uint32_t n);

/* la banque d'appoint (phase 4, dsp/bankmix.h) dans la region de ressources de fm1-base (fm1.toml resources) : la
 * zone de donnees 0x97000..0xDBFFF, sous les objets du magasin (0xDC000, 0xDE000), 69 secteurs au plus. Le transfert
 * est celui de la restauration (backup = true) : la sauvegarde porte sur les reglages */
#define APP_RES_BASE 0x97000u
#define APP_RES_SECTORS 69u
#define APP_BACKUP_OBJS {OBJ_SETTINGS}
#define APP_BACKUP_MAGIC 0x31424D47u             /* "GMB1" */
#define APP_BACKUP_VERSION 1u
#define APP_BACKUP_WHAT "replaces the settings"
int app_backup_playing(void);            /* des voix sonnent : ni restauration ni ecriture de la region maintenant */
void app_backup_flush(void);             /* les reglages non enregistres, enregistres */
void app_backup_hold(int on);            /* pas d'enregistrement pendant une sauvegarde */
void app_backup_restored(void);          /* les reglages relus */

/* controles du simulateur hote (host/plat_host.c "expect") : bat_set<N> (N = -1..4 : impose plat_battery), battery_icon (l'icone dessinee), ble_off, tint, dirty, voices, poly, synth_ok, program<N> (N = canal 0..15), resets (SysEx GM On + GM reset de EDIT), master, panics, kbd_ch (1..16), octave, trim_vol<N> / trim_pan<N> / trim_rev<N> / trim_bri<N> / trimmed<N> (N = canal 0..15), trim_calls, bank (la banque d'appoint : programmes rediriges, ou la raison du repli < 0) */
#define APP_HOST_EXPECT
int app_expect(const char *what, int *got);
