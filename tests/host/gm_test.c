/* SPDX-License-Identifier: GPL-3.0-only */
/* Le moteur GM (app/dsp/gm.c et Sonivox EAS) sur l'hote, avec le pool de 32 Ko du firmware : demarrage, accord dense
 * sans ecretage dur, polyphonie plafonnee, protection de surcharge (baisse puis remontee), Note On a velocite 0,
 * Program Change suivi, RPN 0/1/2, batterie sur le canal 10, GM reset (une entree de file, garde par gm_skip),
 * pertes de la file comptees. Compile en incluant gm.c (son etat interne visible). */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "dsp/gm.c"

static int fails, checks;
#define CHECK(c, ...)                                                                                                  \
    do {                                                                                                               \
        checks++;                                                                                                      \
        if (!(c)) {                                                                                                    \
            fails++;                                                                                                   \
            printf("  FAIL %s:%d: ", __func__, __LINE__);                                                              \
            printf(__VA_ARGS__);                                                                                       \
            printf("\n");                                                                                              \
        }                                                                                                              \
    } while (0)

#define BLK 256u                                  /* trames par appel, comme fm1-base (APP_BLOCK) */
static int32_t out[2 * BLK];

/* rendu de ms millisecondes ; renvoie l'energie (somme des carres, normalisee) et compte les echantillons */
static double render_ms(uint32_t ms, int32_t *peak, uint32_t *over95, uint32_t *total)
{
    uint32_t blocks = (uint32_t)((uint64_t)ms * 44100u / 1000u / BLK) + 1u, b, i;
    double e = 0;
    for (b = 0; b < blocks; b++) {
        gm_render(out, BLK, 4096);
        for (i = 0; i < 2 * BLK; i++) {
            int32_t a = out[i] < 0 ? -out[i] : out[i];
            double x = (double)out[i] / FS24;
            e += x * x;
            if (peak && a > *peak)
                *peak = a;
            if (over95 && a > (int32_t)(0.95 * FS24))
                (*over95)++;
        }
        if (total)
            *total += 2 * BLK;
    }
    return e;
}

/* tout eteint et l'etat des canaux remis entre deux tests (Reset All Controllers, programme 0) */
static void reset_all(void)
{
    uint32_t ch;
    for (ch = 0; ch < 16; ch++) {
        gm_midi(0xB0 | ch, 120, 0);
        gm_midi(0xB0 | ch, 121, 0);
        gm_midi(0xB0 | ch, 7, 100);
        gm_midi(0xC0 | ch, 0, 0);
    }
    render_ms(3000, NULL, NULL, NULL);
}

static void test_init_ok(void)
{
    CHECK(gm_init() == 0, "gm_init a echoue");
    CHECK(gm_poly == GM_VOICES, "gm_poly %d au demarrage, attendu %d", gm_poly, GM_VOICES);
    CHECK(gm_mem_used() > 0 && gm_mem_used() <= gm_mem_size(), "pool EAS %u / %u", gm_mem_used(), gm_mem_size());
}

static void test_dense_chord_no_hard_clip(void)
{
    static const int progs[8] = {0, 30, 48, 61, 16, 81, 19, 4};
    static const int key[3] = {48, 55, 64};
    int32_t peak = 0;
    uint32_t over = 0, total = 0, ch, k;
    for (ch = 0; ch < 8; ch++) {
        gm_midi(0xC0 | ch, (uint32_t)progs[ch], 0);
        for (k = 0; k < 3; k++)
            gm_midi(0x90 | ch, (uint32_t)(key[k] + (int)ch), 127);
    }
    render_ms(2000, &peak, &over, &total);
    CHECK(peak < FS24, "crete %d atteint la pleine echelle", peak);
    CHECK((double)over < 0.001 * total, "%u echantillons sur %u au-dessus de 0,95 FS", over, total);
    printf("  info dense: crete %.3f FS, %u/%u > 0,95 FS, %d voix\n", (double)peak / FS24, over, total, gm_voices);
    reset_all();
}

static void test_polyphony_capped(void)
{
    uint32_t i;
    for (i = 0; i < 40; i++)
        gm_midi(0x90 | (i % 8), 40 + i, 100);
    gm_midi(0xC0 | 0, 19, 0);                     /* (orgue : les notes tenues sonnent tant qu'elles sont tenues) */
    render_ms(200, NULL, NULL, NULL);
    CHECK(gm_voices <= GM_VOICES, "%d voix pour %d de polyphonie", gm_voices, GM_VOICES);
    CHECK(gm_voices >= 16, "seulement %d voix sur 40 notes tenues", gm_voices);
    reset_all();
}

/* une surcharge qui compte : signalee, puis 3 blocs rendus (au-dela de la garde de 2 blocs) */
static void overload_spaced(void)
{
    uint32_t b;
    gm_overload();
    for (b = 0; b < 3; b++)
        gm_render(out, BLK, 4096);
}

static void test_overload_lowers_then_recovers(void)
{
    int i;
    for (i = 0; i < 5; i++)
        overload_spaced();
    CHECK(gm_poly == GM_VOICES_MIN, "apres 5 surcharges espacees gm_poly %d, attendu %d", gm_poly, GM_VOICES_MIN);
    render_ms(1000, NULL, NULL, NULL);
    CHECK(gm_poly == GM_VOICES_MIN, "remontee avant 2 s : gm_poly %d", gm_poly);
    render_ms(1500, NULL, NULL, NULL);
    CHECK(gm_poly > GM_VOICES_MIN, "pas de remontee apres 2,5 s sans surcharge : gm_poly %d", gm_poly);
    render_ms(4000, NULL, NULL, NULL);
    CHECK(gm_poly == GM_VOICES, "remontee complete attendue : gm_poly %d", gm_poly);
    reset_all();
}

/* des surcharges en rafale (les voix volees s'estompent encore aux blocs suivants) : une seule baisse de 4 */
static void test_overload_cascade_guard(void)
{
    int i;
    gm_overload();
    gm_render(out, BLK, 4096);
    for (i = 0; i < 2; i++)
        gm_overload();
    gm_render(out, BLK, 4096);
    for (i = 0; i < 2; i++)
        gm_overload();
    CHECK(gm_poly == GM_VOICES - 4, "5 surcharges en 2 blocs : gm_poly %d, attendu %d", gm_poly, GM_VOICES - 4);
    render_ms(6000, NULL, NULL, NULL);
    CHECK(gm_poly == GM_VOICES, "remontee complete attendue : gm_poly %d", gm_poly);
}

/* la remontee : rien avant 2 s calmes, puis une voix toutes les 200 ms au plus ; une surcharge relance l'attente */
static void test_recovery_paced(void)
{
    int i, last;
    uint32_t b, since = 0, ups = 0;
    for (i = 0; i < 4; i++)
        overload_spaced();
    CHECK(gm_poly == GM_VOICES_MIN, "plancher attendu : gm_poly %d", gm_poly);
    render_ms(2500, NULL, NULL, NULL);
    CHECK(gm_poly > GM_VOICES_MIN && gm_poly <= GM_VOICES_MIN + 3, "apres 2,5 s gm_poly %d, attendu %d..%d", gm_poly,
          GM_VOICES_MIN + 1, GM_VOICES_MIN + 3);
    last = gm_poly;
    for (b = 0; b < 44100u / BLK; b++) {          /* 1 s : deux hausses jamais a moins de 200 ms */
        gm_render(out, BLK, 4096);
        since += BLK;
        if (gm_poly != last) {
            CHECK(gm_poly == last + 1, "hausse de %d voix d'un coup", gm_poly - last);
            CHECK(ups == 0 || since >= 44100u / 5u - BLK, "deux hausses a %u trames d'ecart", since);
            ups++;
            since = 0;
            last = gm_poly;
        }
    }
    CHECK(ups >= 4 && ups <= 6, "%u hausses en 1 s, attendu ~5", ups);
    last = gm_poly;
    overload_spaced();                            /* pendant la remontee : -4, et 2 s d'attente de nouveau */
    CHECK(gm_poly == (last - 4 < GM_VOICES_MIN ? GM_VOICES_MIN : last - 4), "surcharge en remontee : gm_poly %d",
          gm_poly);
    last = gm_poly;
    render_ms(1800, NULL, NULL, NULL);
    CHECK(gm_poly == last, "remontee moins de 2 s apres une surcharge : %d -> %d", last, gm_poly);
    render_ms(6000, NULL, NULL, NULL);
    CHECK(gm_poly == GM_VOICES, "remontee complete attendue : gm_poly %d", gm_poly);
}

static void test_note_on_velocity_zero_releases(void)
{
    gm_midi(0x90, 60, 100);
    render_ms(300, NULL, NULL, NULL);
    CHECK(gm_voices > 0, "la note n'a pas demarre");
    gm_midi(0x90, 60, 0);
    render_ms(3000, NULL, NULL, NULL);
    CHECK(gm_voices == 0, "%d voix encore actives 3 s apres le Note On a velocite 0", gm_voices);
    reset_all();
}

/* GM-1 : le filtre resonant d'origine (WT_VoiceFilter) ne bornait pas sa sortie : la flute (GM 74) aigue (note 98,
 * ~2,4 kHz, pres de la resonance Q 8) depassait 16 bits, le repliement revenait dans l'etat du filtre et donnait des
 * salves de bruit. Une quasi-sinusoide ne saute jamais d'une grande fraction de sa crete d'un echantillon a l'autre
 * (au plus ~0,35) : on compte, apres l'attaque, les sauts > 0,6 de la crete. */
#define FLUTE_N (200u * BLK)
static void test_filter_no_wrap_high_flute(void)
{
    static int32_t l[FLUTE_N];
    uint32_t b, i, jumps = 0;
    int32_t peak = 0;
    gm_midi(0xC0, 73, 0);
    gm_midi(0x90, 98, 100);
    for (b = 0; b < 200; b++) {
        gm_render(out, BLK, 4096);
        for (i = 0; i < BLK; i++) {
            int32_t v = out[2 * i] + out[2 * i + 1], a = v < 0 ? -v : v;
            l[b * BLK + i] = v;
            if (a > peak)
                peak = a;
        }
    }
    for (i = 20u * BLK; i < FLUTE_N; i++) {
        int32_t d = l[i] - l[i - 1];
        if ((double)(d < 0 ? -d : d) > 0.6 * (double)peak)
            jumps++;
    }
    CHECK(peak > 0, "flute muette");
    CHECK(jumps == 0, "%u sauts > 0,6 crete (repliement du filtre), crete %d", jumps, peak);
    gm_midi(0x80, 98, 0);
    reset_all();
}

static void test_program_change_tracked(void)
{
    gm_midi(0xC3, 40, 0);
    render_ms(10, NULL, NULL, NULL);
    CHECK(gm_program[3] == 40, "gm_program[3] = %d, attendu 40", gm_program[3]);
    reset_all();
}

static void test_rpn_bend_range_and_tuning(void)
{
    S_SYNTH_CHANNEL *c = &eas->pVoiceMgr->pSynth[0]->channels[2];
    gm_midi(0xB2, 101, 0);                        /* RPN 0 : plage de pitch bend, 12 demi-tons */
    gm_midi(0xB2, 100, 0);
    gm_midi(0xB2, 6, 12);
    gm_midi(0xB2, 38, 0);
    render_ms(10, NULL, NULL, NULL);
    CHECK(c->pitchBendSensitivity == 1200, "sensibilite %d cents, attendu 1200", c->pitchBendSensitivity);
    gm_midi(0xB2, 101, 0);                        /* RPN 1 : accord fin, +50 cents (0x60 0x00) */
    gm_midi(0xB2, 100, 1);
    gm_midi(0xB2, 6, 0x60);
    render_ms(10, NULL, NULL, NULL);
    CHECK(c->finePitch == 50, "accord fin %d, attendu 50", c->finePitch);
    CHECK(c->staticPitch == 50, "accord fin non applique au canal : staticPitch %d, attendu 50", (int)c->staticPitch);
    gm_midi(0xB2, 101, 0);                        /* RPN 2 : accord grossier, -2 demi-tons */
    gm_midi(0xB2, 100, 2);
    gm_midi(0xB2, 6, 62);
    render_ms(10, NULL, NULL, NULL);
    CHECK(c->coarsePitch == -2, "accord grossier %d, attendu -2", c->coarsePitch);
    CHECK(c->staticPitch == 50 - 200, "accord non applique : staticPitch %d, attendu -150", (int)c->staticPitch);
    reset_all();
    CHECK(c->pitchBendSensitivity == 200 && c->finePitch == 0 && c->coarsePitch == 0,
          "Reset All Controllers : sensibilite %d, fin %d, grossier %d", c->pitchBendSensitivity, c->finePitch,
          c->coarsePitch);
}

static void test_drums_channel10(void)
{
    double on, off;
    gm_midi(0x99, 36, 110);                       /* grosse caisse */
    on = render_ms(500, NULL, NULL, NULL);
    CHECK(on > 1.0, "batterie du canal 10 silencieuse (energie %.3f)", on);
    reset_all();
    gm_midi(0xB9, 7, 0);                          /* canal 10 coupe */
    gm_midi(0x99, 36, 110);
    off = render_ms(500, NULL, NULL, NULL);
    CHECK(off < 1e-6, "canal coupe (CC7 = 0) non silencieux (energie %g)", off);
    printf("  info batterie: energie %.2f, coupee %g\n", on, off);
    reset_all();
}

/* l'etat GM par defaut d'un canal, lu dans le synthe */
static int chan_is_default(uint32_t ch)
{
    S_SYNTH *sy = eas->pVoiceMgr->pSynth[0];
    S_SYNTH_CHANNEL *c = &sy->channels[ch];
    return gm_program[ch] == 0 && c->programNum == 0 && c->volume == 100 && c->pan == 64 && c->expression == 127 &&
           sy->reverbSendLevels[ch] == 40 && sy->chorusSendLevels[ch] == 0 && c->pitchBendSensitivity == 200 &&
           c->pitchBend == 0x2000;
}
static void mess_channels(void)                   /* chaque canal loin de ses valeurs par defaut */
{
    uint32_t ch;
    for (ch = 0; ch < 16; ch++) {
        gm_midi(0xC0 | ch, 5 + ch, 0);
        gm_midi(0xB0 | ch, 7, 3);
        gm_midi(0xB0 | ch, 10, 0);
        gm_midi(0xB0 | ch, 11, 9);
        gm_midi(0xB0 | ch, 91, 127);
        gm_midi(0xB0 | ch, 93, 127);
        gm_midi(0xE0 | ch, 0, 0x7F);
    }
    render_ms(10, NULL, NULL, NULL);
}

/* gm_reset_all : une entree de la file, et au rendu les valeurs GM par defaut sur les 16 canaux */
static void test_gm_reset_all_applies_defaults(void)
{
    uint32_t ch, w = q_w;
    mess_channels();
    gm_midi(0x90, 60, 100);
    render_ms(100, NULL, NULL, NULL);
    w = q_w;
    gm_reset_all();
    CHECK(q_w - w == 1, "gm_reset_all a poste %u entrees, attendu 1", q_w - w);
    render_ms(10, NULL, NULL, NULL);
    for (ch = 0; ch < 16; ch++)
        CHECK(chan_is_default(ch), "canal %u pas aux valeurs GM par defaut", ch);
    render_ms(50, NULL, NULL, NULL);
    CHECK(gm_voices == 0, "%d voix apres le reset (all sound off attendu)", gm_voices);
    reset_all();
}

/* un sequenceur : GM On puis sa mise en place (16 Program Change, 16 CC7) dans la meme passe, avant tout rendu */
static void test_gm_on_then_setup_no_drop(void)
{
    uint32_t ch, d = gm_dropped;
    gm_reset_all();
    for (ch = 0; ch < 16; ch++)
        gm_midi(0xC0 | ch, 10 + ch, 0);
    for (ch = 0; ch < 16; ch++)
        gm_midi(0xB0 | ch, 7, 90);
    render_ms(10, NULL, NULL, NULL);
    for (ch = 0; ch < 16; ch++) {
        CHECK(gm_program[ch] == 10 + ch, "canal %u : programme %d, attendu %u", ch, gm_program[ch], 10 + ch);
        CHECK(eas->pVoiceMgr->pSynth[0]->channels[ch].volume == 90, "canal %u : CC7 perdu", ch);
    }
    CHECK(gm_dropped == d, "%u messages perdus", gm_dropped - d);
    reset_all();
}

/* la file pleine : les messages en trop sont comptes */
static void test_queue_full_counts_drops(void)
{
    uint32_t i, d = gm_dropped;
    for (i = 0; i < QN + 10u; i++)
        gm_midi(0xB0, 1, 0);
    CHECK(gm_dropped - d == 10u, "%u pertes comptees, attendu 10", gm_dropped - d);
    render_ms(10, NULL, NULL, NULL);
    reset_all();
}

/* la radio occupee (gm_skip) : le reset est garde, comme une seule entree, et applique au rendu suivant */
static void test_gm_reset_survives_skip(void)
{
    uint32_t ch, i;
    mess_channels();
    for (i = 0; i < 100u; i++)                    /* de quoi remplir la liste gardee avant le reset */
        gm_midi(0xB1, 1, i & 127u);
    gm_reset_all();
    gm_midi(0xC2, 33, 0);                         /* apres le reset : garde aussi, dans l'ordre */
    gm_skip(out, BLK);
    CHECK(held_n == 2, "%u entrees gardees, attendu 2 (le reset et le programme qui le suit)", held_n);
    CHECK(gm_program[0] == 0 && gm_program[2] == 33, "programmes connus pendant gm_skip : %d %d", gm_program[0],
          gm_program[2]);
    gm_skip(out, BLK);
    render_ms(10, NULL, NULL, NULL);
    for (ch = 0; ch < 16; ch++)
        if (ch != 2)
            CHECK(chan_is_default(ch), "canal %u pas aux valeurs GM par defaut apres gm_skip", ch);
    CHECK(gm_program[2] == 33, "programme du canal 3 apres le reset : %d", gm_program[2]);
    reset_all();
}

int main(void)
{
    test_init_ok();
    test_dense_chord_no_hard_clip();
    test_polyphony_capped();
    test_overload_lowers_then_recovers();
    test_overload_cascade_guard();
    test_recovery_paced();
    test_note_on_velocity_zero_releases();
    test_filter_no_wrap_high_flute();
    test_program_change_tracked();
    test_rpn_bend_range_and_tuning();
    test_drums_channel10();
    test_gm_reset_all_applies_defaults();
    test_gm_on_then_setup_no_drop();
    test_queue_full_counts_drops();
    test_gm_reset_survives_skip();
    printf("gm: %d verifications, %d echecs ; pool EAS %u / %u o\n", checks, fails, gm_mem_used(), gm_mem_size());
    return fails != 0;
}
