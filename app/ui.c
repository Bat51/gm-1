/* SPDX-License-Identifier: GPL-3.0-only
 * L'ecran et les commandes de GM-1 (inclus par app.c : set, synth_ok, poly_min, overloads, panics, do_panic et
 * act_t / act_v / act_any y sont definis). Tout l'ecran est dessine dans le LCD virtuel (lcdv.h : 120 x 120 points,
 * facon LCD a matrice de points, maquette B de la phase 2) puis pousse au panneau par bandes de 16 lignes, seulement
 * celles qui ont change. Page principale : en-tete (nom, voix, port), le canal du clavier en grand, les 16 pistes sur
 * deux colonnes avec barre d'activite et crete, l'oscilloscope de la sortie ; page Reglages (GLO) : Bluetooth, teinte,
 * canal du clavier, version et mesures. Sur la page Reglages, SELECT choisit la ligne (Bluetooth, Teinte) et PRESET
 * change sa valeur (en phase 1, PRESET seul : Bluetooth). Au demarrage, le logo pixel-art se dessine (anim.c,
 * 1 500 ms, abrege par la premiere activite) ; apres une minute sans activite (wake, app.c), l'ecran de veille, a
 * 10 images/s : la veille ne touche que l'affichage, la premiere note sonne et reveille l'ecran. */
#include "lcdv.h"
#include "anim.h"
#include "peak.h"
#include "battery.h"
#include "gm_short.h"

#define BAR_MS 300u                      /* la barre d'activite retombe en BAR_MS apres un Note On */
#define KBD_VEL 100u                     /* la velocite fixe du clavier du FM-1 */
#define OCT_MAX 3
#define TRIM_MS 1500u                    /* la ligne de la derniere correction reste a l'ecran */
#define SET_LINES 2u                     /* les lignes reglables de la page Reglages : Bluetooth, Teinte */

static struct {
    char msg[2][24];                     /* un court message sur l'en-tete */
    uint32_t msg_until;
    uint32_t btn;                        /* tenus a la derniere lecture */
    uint32_t keys;                       /* les touches du clavier qui sonnent, tenues a la derniere lecture */
    uint32_t mute;                       /* touches relachees par un changement de canal / octave : muettes jusqu'a leur relachement */
    uint8_t key_note[NKEYS], key_ch[NKEYS];   /* la note et le canal sur lesquels chaque touche tenue joue */
    int8_t octave;                       /* -OCT_MAX .. +OCT_MAX, 0 : F3 = note 53 */
    uint8_t page;                        /* 0 : les 16 canaux, 1 : Reglages (GLO) */
    uint8_t line;                        /* la ligne choisie sur la page Reglages (SELECT) : 0 Bluetooth, 1 Teinte */
    uint32_t edit_t;                     /* EDIT enfonce (0 : pas tenu, ou sa pression longue a deja agi) */
    uint32_t save_at;                    /* l'enregistrement automatique des reglages (0 : aucun) */
    uint32_t frame_t;                    /* la derniere image composee dans le LCD virtuel */
    uint8_t redraw;                      /* une image tout de suite (une commande, un message) */
    uint8_t band_next;                   /* la bande examinee en premier au prochain envoi (tour a tour) */
    uint8_t buf;                         /* le tampon de bande utilise en dernier (0 / 1) */
    uint8_t port;                        /* le dernier port qui a recu du MIDI (0xFF : aucun encore) */
    uint8_t moved;                       /* la derniere image a change quelque chose (remanence en cours comprise) */
    uint8_t booting;                     /* le logo du demarrage est a l'ecran */
    uint8_t asleep;                      /* l'ecran de veille est a l'ecran */
    uint32_t boot_t;                     /* le debut du demarrage (app_ui_init) */
    uint32_t trim_until;                 /* la ligne "NOM  VOL 70%" est a l'ecran jusque-la (0 : non) */
    int32_t trim_acc[TRIM_N];            /* les crans lus depuis le dernier envoi, par molette */
    int32_t prog_acc;                    /* PRESET, page principale : les crans du programme pas encore envoyes */
    uint8_t trim_ch, trim_k;             /* son canal et son reglage (enum gmctl_trim) */
    uint32_t keys_raw;                   /* les touches tenues a la derniere lecture, muettes comprises (activite) */
} ui = {.port = 0xFFu};
static uint32_t ui_resets;               /* les GM reset de la touche EDIT (gmctl_resets ne compte que les SysEx) */
static uint32_t ui_trim_calls;           /* les appels a gmctl_trim_step (coalescence : un par molette et par lecture) */
static void text_cat(char *d, const char *s)
{
    while (*d)
        d++;
    while (*s)
        *d++ = *s++;
    *d = 0;
}

static void say(const char *a, const char *b);
void app_say(const char *a, const char *b)   /* un message de la plateforme (RESTORED...) : l'ecran se reveille */
{
    ui.booting = 0;                          /* ni logo ni veille : le message se voit (apres une restauration aussi) */
    wake();
    say(a, b);
}

static void say(const char *a, const char *b)   /* le message seul (SAVED : l'enregistrement differe ne reveille pas) */
{
    uint32_t i;
    char t[48];
    for (i = 0; i < 23u && a && a[i]; i++)
        ui.msg[0][i] = a[i];
    ui.msg[0][i] = 0;
    for (i = 0; i < 23u && b && b[i]; i++)
        ui.msg[1][i] = b[i];
    ui.msg[1][i] = 0;
    ui.msg_until = plat_ms() + 1300u;
    ui.redraw = 1;
    if (ann_on()) {                          /* et a un lecteur d'ecran (announce.c, fm1-reader) */
        t[0] = 0;
        text_cat(t, ui.msg[0]);
        if (ui.msg[1][0]) {
            text_cat(t, " ");
            text_cat(t, ui.msg[1]);
        }
        ann_say(t, 0, ANN_NOW);
    }
}

/* un lecteur d'ecran qui vient d'ecouter (ou demande) entend tout l'ecran */
static void speak(void)
{
    if (ann_on() && ann_where())
        ann_say(APP_NAME, 0, ANN_NOW);
    ann_tick(plat_ms());
}

static char *put_u(char *d, uint32_t v)  /* v en decimal */
{
    char t[10];
    uint32_t n = 0;
    do {
        t[n++] = (char)('0' + v % 10u);
        v /= 10u;
    } while (v);
    while (n)
        *d++ = t[--n];
    *d = 0;
    return d;
}

static char *put_s(char *d, const char *s)
{
    while (*s)
        *d++ = *s++;
    *d = 0;
    return d;
}

static char *put_u2(char *d, uint32_t v)  /* v sur deux chiffres */
{
    *d++ = (char)('0' + v / 10u % 10u);
    *d++ = (char)('0' + v % 10u);
    *d = 0;
    return d;
}

static void save_later(void)
{
    set_dirty = 1;
    ui.save_at = plat_ms() + 1500u;          /* l'enregistrement suit la derniere modification */
}

/* l'ecriture en flash arrete tout un instant, le son compris : l'enregistrement automatique attend le silence (aucune
 * voix, aucun message au moteur ni MIDI recu depuis 2 s : la queue d'une reverb apres le relachement d'une touche
 * compris) et reste en attente tant qu'il dure */
static int quiet_for_save(uint32_t now)
{
    uint32_t p;
    if (gm_voices)
        return 0;
    if (act_any && now - act_any < 2000u)
        return 0;
    for (p = 0; p < 3u; p++)
        if (plat_midi_ago((int)p, 0) < 2000u)
            return 0;
    return !ui.keys;
}

static void save_now(void)
{
    if (save_held)                       /* (une sauvegarde USB en cours : apres) */
        return;
    ui.save_at = 0;
    if (plat_store_save(OBJ_SETTINGS, &set, sizeof set) == 0) {
        set_dirty = 0;
        say("SAVED", "");
    } else {
        say("SAVE", "FAILED");
    }
}

/* ----------------------------------------------------------------- clavier --- */
static void keys_release(void)           /* les notes tenues s'arretent la ou elles ont commence */
{
    uint32_t k;
    for (k = 0; k < NKEYS; k++)
        if (ui.keys >> k & 1u) {
            sink_midi(0x80u | ui.key_ch[k], ui.key_note[k], 0);
            ui.mute |= 1u << k;
            ui.keys &= ~(1u << k);
        }
}

static void keys_poll(void)
{
    uint32_t keys = plat_keys(), k;
    if (keys != ui.keys_raw)
        wake();                              /* une touche enfoncee ou relachee : activite */
    ui.keys_raw = keys;
    ui.mute &= keys;                         /* une touche relachee redevient active */
    keys &= ~ui.mute;
    for (k = 0; k < NKEYS; k++) {            /* la touche 0 est F3 (note 53) */
        uint32_t bit = 1u << k;
        if ((keys & bit) && !(ui.keys & bit)) {
            int32_t note = clamp(53 + (int32_t)k + 12 * ui.octave, 0, 127);
            ui.key_note[k] = (uint8_t)note;
            ui.key_ch[k] = set.kbd_ch;
            sink_midi(0x90u | set.kbd_ch, (uint32_t)note, KBD_VEL);
        } else if (!(keys & bit) && (ui.keys & bit)) {
            sink_midi(0x80u | ui.key_ch[k], ui.key_note[k], 0);
        }
    }
    ui.keys = keys;
}

static void octave_step(int32_t d)
{
    int32_t o = clamp(ui.octave + d, -OCT_MAX, OCT_MAX);
    char t[4] = {o < 0 ? '-' : '+', (char)('0' + (o < 0 ? -o : o)), 0, 0};
    if (o != ui.octave) {
        keys_release();                      /* une touche tenue ne retrouverait pas sa note */
        ui.octave = (int8_t)o;
    }
    app_say("OCTAVE", t);
}

static const char *const TINT_NAME[TINT_N] = {"GREY", "GREEN", "AMBER", "BLUE"};

static void tint_step(int32_t d)        /* la teinte de l'ecran, tour a tour ; tout l'ecran est renvoye */
{
    set.tint = (uint8_t)(((int32_t)set.tint + d % (int32_t)TINT_N + (int32_t)TINT_N) % (int32_t)TINT_N);
    save_later();
    lcdv_invalidate();
    app_say("TINT", TINT_NAME[set.tint]);
}

static void ble_toggle(void)
{
    set.ble_off = (uint8_t)!set.ble_off;
    save_later();
    plat_ble_enable(!set.ble_off);
    app_say("BLUETOOTH", set.ble_off ? "OFF" : "ON");
}

static void trim_flush(uint32_t now);
static void prog_flush(void);
static char *put_upper(char *d, const char *s, uint32_t max);

/* ------------------------------------------------------------------ entrees --- */
static void input(void)
{
    uint32_t btn = plat_buttons(), k, now = plat_ms();
    int32_t e;
    midi_in();
    keys_poll();
    for (k = 0; k < NB; k++) {               /* un bouton enfonce */
        uint32_t bit = 1u << k;
        if (!(btn & bit) || (ui.btn & bit))
            continue;
        if (k == B_OCTDN)
            octave_step(-1);
        else if (k == B_OCTUP)
            octave_step(1);
        else if (k == B_REC) {
            do_panic();                      /* toutes les notes coupees */
            app_say("PANIC", "");
        } else if (k == B_EDIT)
            ui.edit_t = now;                 /* tenu une seconde : GM reset */
        else if (k == B_GLO || k == B_HOME) {
            ui.page = (uint8_t)(k == B_GLO ? !ui.page : 0);
            ui.line = 0;                     /* la page Reglages s'ouvre sur le Bluetooth */
            ui.redraw = 1;
        } else if (k == B_SAVE)
            save_now();
    }
    if (ui.edit_t) {                         /* EDIT tenu une seconde : GM reset, comme un GM System On */
        if (!(btn >> B_EDIT & 1u))
            ui.edit_t = 0;
        else if (now - ui.edit_t >= 1000u) {
            ui.edit_t = 0;
            keys_release();
            gmctl_gm_reset();
            for (k = 0; k < TRIM_N; k++)     /* les crans en attente ne s'appliquent pas apres le reset */
                ui.trim_acc[k] = 0;
            ui.prog_acc = 0;
            ui_resets++;
            app_say("GM", "reset");
        }
    }
    for (k = 0; k < TRIM_N; k++)             /* K1-K4 : les crans s'accumulent (trim_flush les envoie une fois par image) */
        if ((e = plat_enc((int)(EN_K1 + k))) != 0) {
            wake();                          /* (page Reglages : sans effet, mais c'est une activite) */
            if (!ui.page)
                ui.trim_acc[k] += e;
        }
    if ((e = plat_enc(EN_ALGO)) != 0) {      /* le canal du clavier, 1..16 */
        wake();
        int32_t c = clamp((int32_t)set.kbd_ch + e, 0, 15);
        trim_flush(now);                     /* les crans en attente restent sur la piste qu'on quitte */
        prog_flush();
        if (c != (int32_t)set.kbd_ch) {
            keys_release();
            keyled_clear();                  /* les touches du canal quitte s'eteignent */
            set.kbd_ch = (uint8_t)c;
            save_later();
        }
        {
            char t[4];
            put_u(t, (uint32_t)c + 1u);
            app_say("KEYBOARD CH", t);
        }
    }
    if ((e = plat_enc(EN_SELECT)) != 0)
        wake();
    if (e && ui.page == 1) {                 /* la ligne reglable, sur la page Reglages */
        ui.line = (uint8_t)clamp((int32_t)ui.line + e, 0, (int32_t)SET_LINES - 1);
        ui.redraw = 1;
    }
    if ((e = plat_enc(EN_PRESET)) != 0)
        wake();
    if (e && ui.page == 1) {                 /* sa valeur */
        if (ui.line == 0 && (e & 1))
            ble_toggle();                    /* un cran : Bluetooth */
        else if (ui.line == 1)
            tint_step(e);
    } else if (e)                            /* page principale : le programme de la piste du clavier (prog_flush) */
        ui.prog_acc += e;
    if (set_dirty && ui.save_at && now >= ui.save_at && quiet_for_save(now))
        save_now();
    if (btn != ui.btn) {
        ui.redraw = 1;
        wake();                              /* un bouton enfonce ou relache : activite */
    }
    ui.btn = btn;
    plat_glow(1);                            /* les boutons eteints luisent, lisibles dans le noir */
    plat_leds(btn | (set_dirty ? 1u << B_SAVE : 0u), ui.keys | keyled_mask());
}

void app_input_only(void) { input(); }

/* la correction de la piste du clavier : au plus un gmctl_trim_step (donc un CC) par molette et par image, avec la
 * somme des crans (une molette tournee vite n'inonde pas la file du moteur) */
static void trim_flush(uint32_t now)
{
    uint32_t k;
    for (k = 0; k < TRIM_N; k++) {
        int32_t n = ui.trim_acc[k];
        ui.trim_acc[k] = 0;
        if (!n)
            continue;
        gmctl_trim_step(set.kbd_ch, (enum gmctl_trim)k, n);
        ui_trim_calls++;
        ui.trim_ch = set.kbd_ch;
        ui.trim_k = (uint8_t)k;
        ui.trim_until = now + TRIM_MS;
        ui.redraw = 1;
    }
}

/* PRESET sur la page principale : le programme GM de la piste du clavier, un Program Change comme ceux du fichier (un
 * Program Change recu ensuite reprend la main, GM reset et GM System On remettent le piano ; rien n'est conserve a
 * l'extinction). Les crans d'une image partent ensemble ; le grand titre suit le moteur, le message nomme le son.
 * Canal 10 : la batterie, sans changement. */
static void prog_flush(void)
{
    int32_t n = ui.prog_acc;
    uint8_t p;
    char t[24], *d;
    ui.prog_acc = 0;
    if (!n)
        return;
    if (set.kbd_ch == 9u) {
        app_say("DRUMS", "CH 10");
        return;
    }
    p = gmctl_program_step(set.kbd_ch, n);
    d = put_u(t, (uint32_t)p + 1u);          /* numerotation GM : 1..128 */
    *d++ = ' ';
    put_upper(d, GM_PROGRAM[p], 16);
    app_say("PROGRAM", t);
    ui.redraw = 1;
}

/* ------------------------------------------------------- mesure (phase 2) --- */
/* GM1_LCD_BENCH : la mesure du cout d'affichage (phase 2, Task 1 ; docs/notes/mesures.md). Desactivee par defaut ;
 * construite par FM1B_CDC=1 ./build.sh (la console serie USB, qui n'existe que pour elle, porte les chiffres).
 * Page principale : l'ecran entier pousse en bandes de 240 x 16 a partir d'une grille 120 x 120 (blocs 2 x 2, un
 * point sur quatre attenue : le cout du futur rendu) une image sur bn.div ; une ligne par seconde sur la console.
 * Commandes sur la console : 0 (pas de mesure, l'interface normale), 1 / 2 / 3 / 6 (10 / 20 / 30 / 60 images/s
 * visees), r (remise a zero de OV, DROP et voix min). Page Reglages : les derniers chiffres, sans pousser. */
#if defined(FM1B_CDC) && FM1B_CDC && !defined(PLAT_HOST) && !defined(GM1_LCD_BENCH)
#define GM1_LCD_BENCH 1
#endif
#ifdef GM1_LCD_BENCH
#define BN_BAND 16u
static uint8_t bn_grid[120u * 120u];
static uint16_t bn_lut[2][16];           /* l'ordre d'octets de lcd_blit ; [1] : le point attenue */
static struct {
    uint32_t div, cnt, seq, win_t, frames;
    uint32_t fmin, fmax, fsum, bmin, bmax, bsum, nb, rsum, wsum;   /* image, bande, rendu, attente (us) */
    uint32_t ov0, drop0;
    char line[2][40];                    /* pour la page Reglages */
} bn = {2u};

static uint16_t bn_swap(uint16_t c) { return (uint16_t)(c >> 8 | c << 8); }

static void bn_init(void)
{
    uint32_t i;
    for (i = 0; i < 16u; i++) {          /* gris : fond c4c8b2 -> encre 20241c */
        int32_t k = (int32_t)i;
        uint32_t r = (uint32_t)(0xc4 + (0x20 - 0xc4) * k / 15), g = (uint32_t)(0xc8 + (0x24 - 0xc8) * k / 15),
                 b = (uint32_t)(0xb2 + (0x1c - 0xb2) * k / 15);
        bn_lut[0][i] = bn_swap(RGB(r, g, b));
        bn_lut[1][i] = bn_swap(RGB((3u * r + 0xc4u) / 4u, (3u * g + 0xc8u) / 4u, (3u * b + 0xb2u) / 4u));
    }
}

static void bn_render(uint32_t y, uint16_t *o)  /* 240 x BN_BAND pixels a partir de la ligne de pixels y */
{
    uint32_t r, x;
    for (r = 0; r < BN_BAND; r++) {
        const uint8_t *g = bn_grid + (y + r) / 2u * 120u;
        const uint16_t *l2 = bn_lut[(y + r) & 1u];
        for (x = 0; x < 120u; x++) {
            *o++ = bn_lut[0][g[x]];
            *o++ = l2[g[x]];
        }
    }
}

static void bn_stats_reset(void)
{
    bn.frames = bn.fsum = bn.fmax = bn.bsum = bn.bmax = bn.nb = bn.rsum = bn.wsum = 0;
    bn.fmin = bn.bmin = 0xFFFFFFFFu;
}

static void bn_push(void)                /* une image pleine, chronometree */
{
    uint32_t b, i, t0, t1, t2, t3, us, rs = 0, ws = 0;
    uint16_t *buf[2] = {cv_px, cv_px + 240u * BN_BAND};   /* (le canevas de gfx.c : deux bandes, alternees) */
    bn.seq++;
    for (i = 0; i < 120u * 120u; i++)    /* une grille qui bouge (hors chrono) */
        bn_grid[i] = (uint8_t)((i % 120u + i / 120u + bn.seq) >> 2 & 15u);
    t0 = plat_ticks24();
    for (b = 0; b < 240u / BN_BAND; b++) {
        t1 = plat_ticks24();
        bn_render(b * BN_BAND, buf[b & 1u]);   /* la bande b-2 dans ce tampon est partie : lcd_blit b-1 l'a attendue */
        t2 = plat_ticks24();
        lcd_blit(0, b * BN_BAND, 240, BN_BAND, buf[b & 1u]);
        t3 = plat_ticks24();
        rs += (t2 - t1) / PLAT_TICKS_PER_US;
        ws += (t3 - t2) / PLAT_TICKS_PER_US;   /* l'attente de la bande precedente et l'envoi des commandes */
        us = (t3 - t1) / PLAT_TICKS_PER_US;
        bn.bsum += us;
        bn.nb++;
        if (us < bn.bmin)
            bn.bmin = us;
        if (us > bn.bmax)
            bn.bmax = us;
    }
    lcd_sync();                          /* la derniere bande partie : l'image entiere */
    us = (plat_ticks24() - t0) / PLAT_TICKS_PER_US;
    bn.frames++;
    bn.fsum += us;
    bn.rsum += rs;
    bn.wsum += ws;
    if (us < bn.fmin)
        bn.fmin = us;
    if (us > bn.fmax)
        bn.fmax = us;
}

static void bn_out(const char *s)
{
    uint32_t n = 0;
    while (s[n])
        n++;
    plat_console_write(s, n);
}

static void bn_tick(uint32_t now)        /* commandes, et une ligne par seconde */
{
    int c;
    char t[200], *d = t;
    while ((c = plat_console_read()) >= 0) {
        if (c == '0' || c == '1' || c == '2' || c == '3' || c == '6') {
            static const uint8_t DIV[7] = {0, 6, 3, 2, 0, 0, 1};
            bn.div = DIV[c - '0'];
            bn.cnt = 0;
            ui.redraw = 1;
            lcd_fill(0, 0, 240, 240, C_BLACK);
            lcdv_invalidate();               /* (l'interface normale repeint tout) */
            bn_stats_reset();
            bn.win_t = now;
        } else if (c == 'r') {
            bn.ov0 = overloads;
            bn.drop0 = gm_dropped;
            poly_min = GM_VOICES;
            bn_out("reset\r\n");
        }
    }
    if (now - bn.win_t < 1000u)
        return;
    d = put_s(d, "div ");
    d = put_u(d, bn.div);
    d = put_s(d, " fps ");
    d = put_u(d, bn.frames * 1000u / (now - bn.win_t));
    if (bn.frames) {
        d = put_s(d, " frame us ");
        d = put_u(d, bn.fmin);
        d = put_s(d, "/");
        d = put_u(d, bn.fsum / bn.frames);
        d = put_s(d, "/");
        d = put_u(d, bn.fmax);
        d = put_s(d, " band ");
        d = put_u(d, bn.bmin);
        d = put_s(d, "/");
        d = put_u(d, bn.bsum / bn.nb);
        d = put_s(d, "/");
        d = put_u(d, bn.bmax);
        d = put_s(d, " render ");
        d = put_u(d, bn.rsum / bn.frames);
        d = put_s(d, " wait ");
        d = put_u(d, bn.wsum / bn.frames);
        {
            char *e = bn.line[0];
            e = put_s(e, "Bench fps ");
            e = put_u(e, bn.frames * 1000u / (now - bn.win_t));
            e = put_s(e, " frame ");
            e = put_u(e, bn.fmin);
            e = put_s(e, "/");
            e = put_u(e, bn.fsum / bn.frames);
            e = put_s(e, "/");
            put_u(e, bn.fmax);
            e = bn.line[1];
            e = put_s(e, "band ");
            e = put_u(e, bn.bmin);
            e = put_s(e, "/");
            e = put_u(e, bn.bsum / bn.nb);
            e = put_s(e, "/");
            put_u(e, bn.bmax);
        }
    }
    d = put_s(d, " ov ");
    d = put_u(d, overloads - bn.ov0);
    d = put_s(d, " drop ");
    d = put_u(d, gm_dropped - bn.drop0);
    d = put_s(d, " pmin ");
    d = put_u(d, poly_min);
    d = put_s(d, " v ");
    d = put_u(d, gm_voices);
    d = put_s(d, " cpu ");
    d = put_u(d, plat_cpu_pct());
    put_s(d, "\r\n");
    bn_out(t);
    bn_stats_reset();
    bn.win_t = now;
}
#endif


/* ------------------------------------------------------------------- ecran --- */
/* La grille de 120 x 120 points (lcdv.h). Cadre d'un point ; en-tete y 2..8, filet y 10 ; le canal du clavier en
 * 5 x 7 y 13..19 ; filet y 22 ; 8 lignes de pistes (3 x 5) y 25 + 8 r, pave inverse y - 1 .. y + 5 ; filet y 88 ;
 * l'oscilloscope y 90..116. Colonnes de pistes : texte en x 3 et 63, barre de TRK_BAR points apres, separateur x 60. */
#define HDR_Y 2
#define NAME_Y 13
#define TRK_Y 25
#define TRK_PITCH 8
#define TRK_COL 60                       /* le separateur ; la colonne de droite commence 3 points apres */
#define TRK_BAR 13                       /* la barre : 13 points, apres "NN NOMNOMN" (10 caracteres, 40 points) */
#define SCO_Y 103                        /* le milieu de l'oscilloscope, +- SCO_A points */
#define SCO_A 13
#define SCO_W 116                        /* x 2..117 */
#define FRAME_ACTIVE_MS 33u              /* <= 30 images/s en activite, <= 10 au repos (docs/notes/mesures.md) */
#define FRAME_IDLE_MS 100u
#define BAND_H 16u                       /* une bande de 240 x 16 pixels = 8 lignes de points */
#define BANDS (240u / BAND_H)
#define BANDS_PER_PASS 4u                /* au plus par passage de la boucle (une bande : 1,3 a 4 ms) */

static peak_t peaks[GM_NCH];

static char *put_upper(char *d, const char *s, uint32_t max)
{
    for (; *s && max; s++, max--)
        *d++ = (char)(*s >= 'a' && *s <= 'z' ? *s - 'a' + 'A' : *s);
    *d = 0;
    return d;
}

static uint32_t text_len(const char *s)
{
    uint32_t n = 0;
    while (s[n])
        n++;
    return n;
}

/* le niveau de la batterie (plat_battery) ; le simulateur hote rend toujours 3 : "expect bat_set<N>" (app_expect) en
 * impose un autre (N = -1..4), pour les scenarios */
#ifdef PLAT_HOST
static int bat_forced = -2;              /* -2 : celui du simulateur */
#endif
static int bat_level(void)
{
#ifdef PLAT_HOST
    if (bat_forced > -2)
        return bat_forced;
#endif
    return plat_battery();
}

#define BAT_X 104                        /* l'icone : 13 x 7 points, tout a droite (x 104..116) ; fiche a gauche (x 100..102) */
#define BAT_Y HDR_Y

/* la pile : contour 12 x 7, trois segments de 2 x 3, ergot a droite ; la fiche USB : deux broches a gauche */
static void draw_battery(uint32_t now)
{
    uint32_t m = battery_icon(bat_level(), now);
    int i;
    if (m & BAT_OUTLINE) {
        lcdv_frame(BAT_X, BAT_Y, 12, 7);
        lcdv_rect(BAT_X + 12, BAT_Y + 2, 1, 3, 1);
    }
    for (i = 0; i < 3; i++)
        if (m & (BAT_SEG1 << i))
            lcdv_rect(BAT_X + 2 + 3 * i, BAT_Y + 2, 2, 3, 1);
    if (m & BAT_PLUG) {
        lcdv_rect(BAT_X - 4, BAT_Y + 2, 3, 1, 1);
        lcdv_rect(BAT_X - 4, BAT_Y + 4, 3, 1, 1);
    }
}

/* l'en-tete : "GM-1", les voix et le dernier port qui a recu du MIDI (en inverse pendant son activite) ; ou un
 * message un instant */
static void draw_head(uint32_t now)
{
    static const char *const PN[3] = {"USB", "BLE", "TRS"};
    char t[48], *d = t;
    uint32_t p, best = 0xFFFFFFFFu;
    for (p = 0; p < 3u; p++) {               /* le port le plus recent */
        uint32_t ago = plat_midi_ago((int)p, 0);
        if (ago < best && ago < 0x7FFFFFFFu) {
            best = ago;
            ui.port = (uint8_t)p;
        }
    }
    if (now < ui.msg_until) {
        d = put_upper(d, ui.msg[0], 23);
        if (ui.msg[1][0]) {
            d = put_s(d, " ");
            put_upper(d, ui.msg[1], 23);
        }
        if (text_len(t) <= 19u)
            lcdv_text5(3, HDR_Y, t, 0);
        else {
            t[28] = 0;
            lcdv_text3(3, HDR_Y + 1, t, 0);
        }
        return;
    }
    lcdv_text5(3, HDR_Y, APP_NAME, 0);
    draw_battery(now);
    d = put_s(d, "VOICES ");
    d = put_u2(d, gm_voices);
    d = put_s(d, "/");
    put_u2(d, gm_poly);
    lcdv_text3(35, HDR_Y + 1, t, 0);         /* "VOICES nn/24" (47 points) au milieu : x 35..81 */
    if (ui.port < 3u)                        /* le port, puis la pile (et sa fiche, x 100..102) tout a droite */
        lcdv_text3(86, HDR_Y + 1, PN[ui.port], best < 200u);
}

static int bar_level(uint32_t ch, uint32_t now)   /* la barre d'un canal, 0..TRK_BAR points */
{
    uint32_t age = now - act_t[ch];
    if (!act_t[ch] || age >= BAR_MS)
        return 0;
    return (int)(((uint32_t)TRK_BAR * act_v[ch] * (BAR_MS - age) + 127u * BAR_MS - 1u) / (127u * BAR_MS));
}

static void draw_track(uint32_t ch, uint32_t now)
{
    int x = ch < 8u ? 3 : TRK_COL + 3, y = TRK_Y + TRK_PITCH * (int)(ch & 7u), bx = x + 42, lv, pk, i;
    char t[16], *d = t;
    d = put_u2(d, ch + 1u);
    d = put_s(d, " ");
    put_s(d, ch == 9u ? "DRUMS" : GM_SHORT[gm_program[ch] & 127u]);
    lcdv_text3(x, y, t, ch == set.kbd_ch);
    if (gmctl_trimmed((uint8_t)ch))          /* repere : un point dans l'espace apres le numero */
        lcdv_rect(x + 8, y + 1, 2, 3, ch != set.kbd_ch);
    lv = bar_level(ch, now);
    pk = peak_update(&peaks[ch], lv, now);
    if (lv)
        lcdv_rect(bx, y + 1, lv, 3, 1);
    for (i = 0; i < TRK_BAR; i += 2)         /* la graduation sous la barre */
        lcdv_px(bx + i, y + 4, 1);
    if (pk)
        lcdv_rect(bx + pk - 1, y, 1, 5, 1);  /* la crete */
}

static void draw_scope(void)
{
    static int16_t v[SCOPE_N];
    uint32_t n = scope_read(v, SCOPE_N), i0 = 0, i;
    int32_t m = 32768 / 8;
    int x, prev = SCO_Y;
    if (n < SCO_W) {
        lcdv_rect(2, SCO_Y, SCO_W, 1, 1);    /* pas encore assez de son : la ligne du silence */
        return;
    }
    for (i = n - SCO_W; i > 0; i--)          /* le dernier front montant (image stable), sinon les plus recentes */
        if (v[i - 1] < 0 && v[i] >= 0) {
            i0 = i;
            break;
        }
    if (!i0)
        i0 = n - SCO_W;
    for (i = 0; i < SCO_W; i++) {            /* gain automatique : la plus grande valeur affichee touche le bord, */
        int32_t a = v[i0 + i] < 0 ? -(int32_t)v[i0 + i] : v[i0 + i];   /* x 8 au plus (le bruit du silence reste plat) */
        if (a > m)
            m = a;
    }
    for (x = 0; x < (int)SCO_W; x++) {
        int32_t a = (int32_t)v[i0 + (uint32_t)x] * SCO_A / m;
        int y = SCO_Y - (int)clamp(a, -SCO_A, SCO_A), lo = y, hi = y;
        if (x) {                             /* relie au point precedent */
            lo = prev < y ? prev + 1 : y;
            hi = prev > y ? prev - 1 : y;
            if (lo > hi)
                lo = hi = y;
        }
        lcdv_rect(2 + x, lo < y ? lo : y, 1, (hi > y ? hi : y) - (lo < y ? lo : y) + 1, 1);
        prev = y;
    }
}

static char *put_signed(char *d, int32_t v)   /* +n, -n ou 0 */
{
    if (v)
        *d++ = v < 0 ? '-' : '+';
    return put_u(d, (uint32_t)(v < 0 ? -v : v));
}

/* la ligne d'une correction : "HARMONICA  VOL 70%" (nom court de la piste ; PAN en L12 / C / R12 : la position
 * effective ; REV et BRI : le decalage ajoute a la valeur du fichier) */
static void trim_line(char *t)
{
    static const char *const LAB[TRIM_N] = {"VOL ", "PAN ", "REV ", "BRI "};
    uint32_t ch = ui.trim_ch & 15u, k = ui.trim_k;
    char *d = put_upper(t, ch == 9u ? "DRUMS" : GM_SHORT[gm_program[ch] & 127u], 9);
    d = put_s(d, "  ");
    d = put_s(d, LAB[k < TRIM_N ? k : 0]);
    if (k == TRIM_VOL) {
        d = put_u(d, (uint32_t)gmctl_trim_get((uint8_t)ch, TRIM_VOL));
        put_s(d, "%");
    } else if (k == TRIM_PAN) {
        int32_t p = (int32_t)gmctl_effective((uint8_t)ch, TRIM_PAN) - 64;
        if (!p)
            put_s(d, "C");
        else {
            d = put_s(d, p < 0 ? "L" : "R");
            put_u(d, (uint32_t)(p < 0 ? -p : p));
        }
    } else {
        put_signed(d, gmctl_trim_get((uint8_t)ch, (enum gmctl_trim)k));
    }
}

static void draw_main(uint32_t now)
{
    char t[24], *d = t;
    uint32_t ch;
    if (now < ui.trim_until) {               /* la correction en cours, a la place du nom du canal */
        trim_line(t);
    } else {
        d = put_u2(d, (uint32_t)set.kbd_ch + 1u);
        d = put_s(d, " ");
        if (set.kbd_ch == 9u)
            put_s(d, "DRUMS");
        else
            put_upper(d, GM_PROGRAM[gm_program[set.kbd_ch] & 127u], 14);
    }
    if (text_len(t) <= 19u)
        lcdv_text5(3, NAME_Y, t, 0);
    else
        lcdv_text3(3, NAME_Y + 1, t, 0);
    if (ui.octave) {                         /* l'octave du clavier, si elle n'est pas la normale */
        char o[4] = {ui.octave < 0 ? '-' : '+', (char)('0' + (ui.octave < 0 ? -ui.octave : ui.octave)), 0, 0};
        lcdv_text3(108, NAME_Y + 1, o, 0);
    }
    lcdv_rect(1, 22, 118, 1, 1);
    lcdv_rect(TRK_COL, 24, 1, 63, 1);
    for (ch = 0; ch < GM_NCH; ch++)
        draw_track(ch, now);
    lcdv_rect(1, 88, 118, 1, 1);
    draw_scope();
}

static void set_row(int r, const char *label, const char *value, int sel)
{
    int y = TRK_Y + TRK_PITCH * r;
    lcdv_text3(3, y, label, sel);
    lcdv_text3(51, y, value, 0);
}

static void draw_settings(void)
{
    char t[32], *d;
    lcdv_text5(3, NAME_Y, "SETTINGS", 0);
    lcdv_rect(1, 22, 118, 1, 1);
    set_row(0, "BLUETOOTH", set.ble_off ? "OFF" : "ON", ui.line == 0);
    set_row(1, "TINT", TINT_NAME[set.tint < TINT_N ? set.tint : 0], ui.line == 1);
    d = put_u(t, (uint32_t)set.kbd_ch + 1u);
    put_s(d, " (ALGO)");
    set_row(2, "KBD CH", t, 0);
    {
        int b = bat_level();
        set_row(3, "BATTERY", b == 4 ? "USB" : b >= 0 && b <= 3 ? (const char *[]){"0/3", "1/3", "2/3", "3/3"}[b] : "--", 0);
    }
    d = put_s(t, APP_VERSION);
    d = put_s(d, " BANK ");              /* la banque d'appoint (dsp/bankmix.h) : SONIVOX seule, ou +N programmes */
    if (bankmix_active()) {
        d = put_s(d, "+");
        put_u(d, bankmix_count());
    } else
        put_s(d, "SONIVOX");
    set_row(4, "VERSION", t, 0);
    d = put_u(t, gm_voices);
    d = put_s(d, "/");
    d = put_u(d, gm_poly);
    d = put_s(d, " MIN ");
    put_u(d, poly_min);
    set_row(5, "VOICES", t, 0);
    d = put_u(t, plat_cpu_pct());
    d = put_s(d, "% PEAK ");
    d = put_u(d, (uint32_t)(gm_level * 100.f));
    put_s(d, "%");
    set_row(6, "CPU", t, 0);
    d = put_s(t, "OV ");
    d = put_u(d, overloads);
    d = put_s(d, " DROP ");
    put_u(d, gm_dropped);                   /* les rendus trop longs, les messages perdus (file du moteur pleine) */
    set_row(7, "LOAD", t, 0);
    d = put_u(t, gm_mem_used());
    d = put_s(d, "/");
    put_u(d, gm_mem_size());
    set_row(8, synth_ok ? "MEMORY" : "NO SYNTH", t, 0);
    lcdv_rect(1, 96, 118, 1, 1);
    lcdv_text3(3, 99, "SELECT: LINE  PRESET: VALUE", 0);
    lcdv_text3(3, 107, "GLO: BACK", 0);
#ifdef GM1_LCD_BENCH
    lcdv_text3(3, 113, bn.line[0] + 6, 0);   /* (sans "Bench ") */
#endif
}

static int screen_active(uint32_t now)   /* quelque chose bouge : jusqu'a 30 images/s, sinon 10 */
{
    uint32_t c;
    if (ui.moved || gm_voices || now < ui.msg_until || now < ui.trim_until || (act_any && now - act_any < 2000u))
        return 1;
    if (ui.page)                             /* la page Reglages n'a pas de crete : cadence au repos */
        return 0;
    for (c = 0; c < GM_NCH; c++)
        if (peaks[c].hold)
            return 1;
    return 0;
}

static void compose(uint32_t now)        /* une image dans le LCD virtuel (les points non redessines s'estompent) */
{
    lcdv_begin();
    if (ui.booting || ui.asleep) {           /* le logo du demarrage, ou la veille ; l'ecran d'avant s'estompe */
        if (ui.booting)
            anim_boot_draw(now - ui.boot_t);
        else {
            int32_t t = (int32_t)(now - wake_t - VEILLE_MS);   /* (jamais negatif : garde quand meme) */
            anim_sleep_draw(t > 0 ? (uint32_t)t : 0u);
        }
        lcdv_end();
        return;
    }
    lcdv_frame(0, 0, LCDV_W, LCDV_H);
    draw_head(now);
    lcdv_rect(1, 10, 118, 1, 1);
    if (ui.page)
        draw_settings();
    else
        draw_main(now);
    lcdv_end();
}

/* au plus max bandes de 240 x 16 dont une ligne de points a change, tour a tour, dans deux tampons alternes du
 * canevas de gfx.c (lcd_blit laisse son DMA en cours ; le suivant l'attend : le tampon d'avant est libre). Rend 1 s'il
 * en reste a envoyer. */
static int screen_push(uint32_t max)
{
    static uint8_t rows[LCDV_H];
    uint32_t k, b, r, n = 0, i;
    if (!lcdv_dirty_rows(rows))
        return 0;
    for (k = 0; k < BANDS && n < max; k++) {
        int dirty = 0;
        b = (ui.band_next + k) % BANDS;
        for (r = 0; r < BAND_H / 2u; r++)
            dirty |= rows[b * BAND_H / 2u + r];
        if (!dirty)
            continue;
        {
            uint16_t *px = cv_px + (ui.buf ^= 1u) * 240u * BAND_H;
            lcdv_render_band((int)(b * BAND_H), (int)BAND_H, px, (enum lcdv_tint)set.tint);
            for (i = 0; i < 240u * BAND_H; i++)   /* lcd_blit envoie les octets tels quels : le fort d'abord */
                px[i] = (uint16_t)(px[i] >> 8 | px[i] << 8);
            lcd_blit(0, b * BAND_H, 240, BAND_H, px);
        }
        n++;
        ui.band_next = (uint8_t)((b + 1u) % BANDS);
    }
    return lcdv_dirty_rows(0) != 0;
}

void app_ui_init(void)
{
    lcdv_clear();
    lcdv_invalidate();                       /* le premier ecran entier, apres le splash */
    ui.redraw = 1;
    ui.booting = 1;                          /* le logo se dessine, puis la page principale */
    ui.asleep = 0;
    ui.boot_t = plat_ms();
    wake_t = ui.boot_t;
    woke = 0;
#ifdef GM1_LCD_BENCH
    bn_init();
    bn_stats_reset();
#endif
}

void app_frame(void)
{
    uint32_t now;
    input();
    now = plat_ms();                         /* apres input : wake() y pose wake_t, jamais apres now */
    trim_flush(now);
    prog_flush();
    speak();
#ifdef GM1_LCD_BENCH
    bn_tick(now);
    if (bn.div && !ui.page) {
        if (++bn.cnt >= bn.div) {
            bn.cnt = 0;
            bn_push();
        }
        return;
    }
#endif
    if (ui.trim_until && now >= ui.trim_until) {
        ui.trim_until = 0;
        ui.redraw = 1;
    }
    if (ui.msg_until && now >= ui.msg_until) {
        ui.msg_until = 0;
        ui.redraw = 1;
    }
    if (ui.booting && (woke || anim_boot_done(now - ui.boot_t))) {
        ui.booting = 0;                      /* le logo fini, ou une activite : la page principale tout de suite */
        ui.redraw = 1;
    }
    woke = 0;
    if (!ui.booting && veille_active(now, wake_t) != ui.asleep) {
        ui.asleep = (uint8_t)!ui.asleep;     /* veille, ou reveil : la nouvelle image tout de suite */
        ui.redraw = 1;
    }
    /* une nouvelle image quand la precedente est toute partie : tout de suite apres une commande, sinon a la cadence
     * (le demarrage a 30 images/s, la veille a 10) */
    if (!lcdv_dirty_rows(0) &&
        (ui.redraw || now - ui.frame_t >= (ui.booting                      ? FRAME_ACTIVE_MS
                                           : ui.asleep || !screen_active(now) ? FRAME_IDLE_MS
                                                                           : FRAME_ACTIVE_MS))) {
        ui.redraw = 0;
        ui.frame_t = now;
        compose(now);
        ui.moved = lcdv_dirty_rows(0) != 0;  /* (une image identique : 10 par seconde, et rien a envoyer) */
    }
    screen_push(BANDS_PER_PASS);
}
