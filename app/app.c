/* SPDX-License-Identifier: GPL-3.0-only
 * Derive du gabarit de fm1-base (MPL-2.0, Copyright (C) 2026 Charles Vestal) */
/* GM-1 : le MIDI entrant (USB, Bluetooth, prise TRS) joue le moteur General MIDI (dsp/gm.c, Sonivox EAS) ; l'ecran
 * et les commandes sont dans ui.c (inclus ci-dessous). Fait partie de la construction unique (device/unity.c, host/plat_host.c),
 * apres la plateforme : gfx.c et announce.c sont dans la portee. */
#include "gm.h"
#include "bankmix.h"
#include "gmctl.h"
#include "gmlink.h"
#include "gm_names.h"
#include "scope.h"
#include "anim.h"
#include "keyled.h"
#include "settings.h"             /* settings_t, versionnes : 0.1.x -> teinte grise */

static settings_t set;
static uint8_t set_dirty;                /* modifie depuis le dernier enregistrement : SAVE est allume */

/* ------------------------------------------------------------------ audio --- */
static uint8_t synth_ok;                 /* gm_init a reussi (une fois) */
static volatile uint32_t overloads;      /* rendus au-dela de 85 % de leur budget (gm_overload) */
static volatile uint8_t poly_min = GM_VOICES;   /* la polyphonie la plus basse atteinte depuis le demarrage */

/* gmctl compte sur les numeros de port de fm1-base */
typedef char port_ids_check[(PORT_USB == 0 && PORT_BLE == 1 && PORT_TRS == 2) ? 1 : -1];

static volatile uint32_t panics;         /* les coupures de toutes les notes (gm_panic) : MIDI, perte de port, mise a jour */
static void do_panic(void)
{
    panics++;
    keyled_clear();
    gm_panic();
}
/* l'activite de chaque canal (la barre de l'ecran) : l'instant et la velocite du dernier Note On ; act_any :
 * l'instant du dernier message passe au moteur, quel qu'il soit (Note Off et CC compris : une reverb sonne encore
 * apres la derniere voix ; l'enregistrement automatique l'attend) */
static uint32_t act_t[GM_NCH];
static uint8_t act_v[GM_NCH];
static uint32_t act_any;
/* l'activite qui tient l'ecran eveille (anim.h, veille) : l'instant de la derniere, et "il y en a eu une" (remis a
 * zero par ui.c) ; posee ici pour le MIDI entrant (de canal ou SysEx : ni l'horloge F8 ni l'Active Sensing FE),
 * dans ui.c pour les touches, boutons et molettes. La veille ne touche que l'affichage : tout est joue normalement */
static uint32_t wake_t;
static uint8_t woke;
static void wake(void)
{
    wake_t = plat_ms();
    woke = 1;
}
static void sink_midi(uint32_t st, uint32_t d1, uint32_t d2)
{
    uint32_t now = plat_ms();
    act_any = now;
    if ((st & 0xF0u) == 0x90u && d2) {
        act_t[st & 15u] = now;
        act_v[st & 15u] = (uint8_t)d2;
    }
    /* les touches lumineuses : ce que le moteur recoit, sur le canal du clavier (Note On de vitesse 0 = Note Off) */
    if ((st & 15u) == set.kbd_ch && ((st & 0xF0u) == 0x90u || (st & 0xF0u) == 0x80u))
        keyled_note((uint8_t)d1, (st & 0xF0u) == 0x90u && d2);
    /* All Notes Off (123) et All Sound Off (120) du canal du clavier : les touches s'eteignent (la panique de
     * MidiToolBox les envoie sur les 16 canaux) ; Reset All Controllers (121) ne coupe pas les notes */
    if ((st & 15u) == set.kbd_ch && (st & 0xF0u) == 0xB0u && (d1 == 123u || d1 == 120u))
        keyled_clear();
    gm_midi(st, d1, d2);
}
static void sink_reset(void)
{
    keyled_clear();
    act_any = plat_ms();
    gm_reset_all();
}
static const gmctl_sink GM_SINK = {sink_midi, do_panic, sink_reset};
static gmlink_t link_state;

/* les SysEx de l'USB ne passent pas par plat_midi_in : la plateforme les garde pour elle et donne chaque octet a
 * app_sysex_byte (interruption USB, F0 et F7 compris, temps reel exclu). On les met dans un anneau, vide dans la
 * boucle principale vers gmctl comme des paquets d'un octet (CIN 5). Anneau plein : chaque debordement incremente un
 * compteur ; la boucle principale, qui le compare au dernier vu, injecte un statut (F1) qui abandonne le SysEx USB en
 * cours, pour qu'un long SysEx tronque ne passe jamais pour un court. GM On et Master Volume : USB et Bluetooth
 * seulement (la prise TRS de fm1-base jette les SysEx) */
#define GMSX_N 512u
static volatile uint8_t gmsx_q[GMSX_N];
static volatile uint32_t gmsx_w, gmsx_r;
static volatile uint32_t gmsx_lost;    /* compteur des debordements (ecrit par l'interruption seule) */
static uint32_t gmsx_seen;             /* ceux deja traites par la boucle principale */

void app_sysex_byte(uint8_t b)
{
    if (gmsx_w - gmsx_r >= GMSX_N) {
        gmsx_lost++;
        return;
    }
    gmsx_q[gmsx_w % GMSX_N] = b;
    gmsx_w++;
}

int app_sysex(const uint8_t *p, uint32_t n)      /* (requis avec plat_usb_session : on ne prend rien ici) */
{
    (void)p;
    (void)n;
    return 0;
}

/* boucle principale (app_frame, app_input_only) : la perte d'un port, les SysEx de l'USB, puis chaque paquet entrant */
static void midi_in(void)
{
    uint32_t pkt, lost, p;
    int port;
    /* "USB actif" = plat_battery() == 4 (plat_fm1.c : usb.config && !usb.suspended) : un cable arrache ne change ni
     * plat_midi_out_link ni plat_usb_session, seule la suspension (100 ms sans trame) le montre. Si le sens de
     * plat_battery change dans fm1-base, cette detection est a revoir. Le simulateur rend 3 : couvert par gmlink_test */
    lost = gmlink_poll(&link_state, plat_midi_out_link(), plat_usb_session(), plat_battery() == 4, plat_ble_connected());
    for (p = 0; p < GMCTL_NPORTS; p++)
        if (lost >> p & 1u)
            gmctl_port_lost((int)p);
    /* Limite de fm1-base : les SysEx de l'USB (cet anneau) et ses messages de canal (plat_midi_in, plus bas) suivent
     * deux chemins ; leur ordre relatif dans un meme passage de la boucle n'est pas garanti (un Program Change tout
     * proche d'un GM On peut passer du mauvais cote du reset). docs/notes/mesures.md, Limites connues */
    for (;;) {
        uint32_t w = gmsx_w, n = gmsx_lost;       /* w d'abord : ce qu'on vide precede la perte comptee ensuite */
        if (gmsx_r != w)
            wake();                               /* un SysEx de l'USB (temps reel exclu par la plateforme) */
        while (gmsx_r != w) {
            gmctl_packet(5u | (uint32_t)gmsx_q[gmsx_r % GMSX_N] << 8, PORT_USB);
            gmsx_r++;
        }
        if (n != gmsx_seen) {
            gmsx_seen = n;
            gmctl_packet(5u | 0xF1u << 8, PORT_USB);   /* un statut : abandonne le SysEx USB en cours */
            continue;
        }
        break;
    }
    while (plat_midi_in(&pkt, &port)) {
        if (veille_pkt_wakes(pkt))
            wake();
        gmctl_packet(pkt, port);
    }
}

/* interruption audio. Le rendu est chronometre (plat_ticks24, comme main_fm1.c mesure le bloc) : au-dela de 85 % du
 * temps du bloc, le moteur perd 4 voix (gm_overload), pour que l'interruption ne prenne jamais tout le CPU */
void app_render(int32_t *lr, uint32_t n, uint32_t master_q12)
{
    uint32_t t0 = plat_ticks24(), us, budget = n * 1000000u / 44100u;
    gm_render(lr, n, (uint32_t)((uint64_t)master_q12 * gmctl_master_q12() >> 12));
    us = (plat_ticks24() - t0) / PLAT_TICKS_PER_US;
    if (us > budget * 85u / 100u) {
        gm_overload();
        overloads++;
    }
    scope_feed(lr, n);                   /* l'oscilloscope : la sortie finale, apres le gain */
    if (gm_poly < poly_min)
        poly_min = gm_poly;
}

/* la premiere seconde de la radio (la flash ne doit pas etre lue) : le moteur garde le temps, en silence */
void app_quiet(int32_t *lr, uint32_t n) { gm_skip(lr, n); }

void app_panic(void) { do_panic(); }

/* --------------------------------------------------------------- reglages --- */
void app_init(void)
{
    uint8_t buf[sizeof(settings_t)];
    settings_decode(&set, buf, plat_store_load(OBJ_SETTINGS, buf, sizeof buf));   /* (ou les defauts) */
    if (!synth_ok) {
        uint32_t n;
        const uint8_t *r = plat_res(&n);
        /* la banque d'appoint (region et section application) : avant le moteur, une fois (sinon Sonivox seule) */
        bankmix_init(r, n, bankmix_app, bankmix_app_len);
        synth_ok = gm_init() == 0;       /* le moteur GM, une fois */
    }
    gmctl_init(&GM_SINK);                /* les valeurs par defaut GM sur les 16 canaux */
}

int gm_ble_off(void) { return set.ble_off; }

/* la sauvegarde et la restauration de fm1-base (backup = true, exigee par la region de ressources) : les reglages */
static uint8_t save_held;
int app_backup_playing(void) { return gm_voices != 0; }
void app_backup_hold(int on) { save_held = (uint8_t)(on != 0); }
void app_backup_flush(void)
{
    if (set_dirty && plat_store_save(OBJ_SETTINGS, &set, sizeof set) == 0)
        set_dirty = 0;
}
void app_backup_restored(void)
{
    uint8_t buf[sizeof(settings_t)];
    settings_decode(&set, buf, plat_store_load(OBJ_SETTINGS, buf, sizeof buf));
    set_dirty = 0;
}

#include "ui.c"

#ifdef PLAT_HOST
int app_expect(const char *what, int *got)
{
    if (!strcmp(what, "ble_off"))
        *got = set.ble_off;
    else if (!strcmp(what, "dirty"))
        *got = set_dirty;
    else if (!strcmp(what, "bank"))
        *got = bankmix_active() ? (int)bankmix_count() : bankmix_reason();
    else if (!strcmp(what, "voices"))
        *got = gm_voices;
    else if (!strncmp(what, "program", 7) && what[7] >= '0' && what[7] <= '9' && atoi(what + 7) < GM_NCH)
        *got = gm_program[atoi(what + 7)];
    else if (!strcmp(what, "sleep"))
        *got = ui.asleep;
    else if (!strncmp(what, "bat_set", 7)) {        /* bat_set<N> (N = -1..4) : impose plat_battery ; rend N */
        bat_forced = atoi(what + 7);
        *got = bat_forced;
    } else if (!strcmp(what, "battery_icon"))       /* l'icone dessinee : BAT_OUTLINE 1, segments 2 4 8, fiche 16 */
        *got = (int)battery_icon(bat_level(), plat_ms());
    else if (!strcmp(what, "tint"))
        *got = set.tint;
    else if (!strncmp(what, "trim_", 5) && what[8] >= '0' && what[8] <= '9' && atoi(what + 8) < GM_NCH) {
        static const char *const K[TRIM_N] = {"vol", "pan", "rev", "bri"};   /* trim_vol<N>, trim_pan<N>, ... (N = canal 0..15) */
        uint32_t t;
        for (t = 0; t < TRIM_N; t++)
            if (!strncmp(what + 5, K[t], 3)) {
                *got = (int)gmctl_trim_get((uint8_t)atoi(what + 8), (enum gmctl_trim)t);
                return 1;
            }
        return 0;
    } else if (!strncmp(what, "trimmed", 7) && what[7] >= '0' && what[7] <= '9' && atoi(what + 7) < GM_NCH)
        *got = gmctl_trimmed((uint8_t)atoi(what + 7));
    else if (!strcmp(what, "trim_calls"))
        *got = (int)ui_trim_calls;                  /* les appels a gmctl_trim_step (un par molette et par lecture) */
    else if (!strcmp(what, "kbd_ch"))
        *got = set.kbd_ch + 1;
    else if (!strcmp(what, "octave"))
        *got = ui.octave;
    else if (!strcmp(what, "resets"))
        *got = (int)(gmctl_resets() + ui_resets);   /* les GM System On et les GM reset de la touche EDIT */
    else if (!strcmp(what, "master"))
        *got = (int)gmctl_master_q12();
    else if (!strcmp(what, "panics"))
        *got = (int)panics;
    else if (!strcmp(what, "dropped"))
        *got = (int)gm_dropped;
    else if (!strcmp(what, "poly"))
        *got = gm_poly;
    else if (!strcmp(what, "keyled"))
        *got = (int)keyled_mask();
    else if (!strcmp(what, "synth_ok"))
        *got = synth_ok;
    else
        return 0;
    return 1;
}
#endif
