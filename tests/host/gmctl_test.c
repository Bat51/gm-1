/* SPDX-License-Identifier: GPL-3.0-only */
/* La couche GM pure (app/gmctl.c) avec un faux moteur qui enregistre les messages : valeurs par defaut (un reset), messages de
 * canal, CC 0 / CC 32 ignores, temps reel ignore, SysEx GM System On et Master Volume (decoupes en paquets, avec du
 * temps reel au milieu, par port), SysEx etranger long, perte de port. */
#include <stdio.h>
#include <string.h>
#include "gmctl.h"

enum { PORT_USB, PORT_BLE, PORT_TRS };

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

#define MAXLOG 1024
static uint32_t lg[MAXLOG][3];
static int nlg, npanic, nreset;
static void fake_midi(uint32_t st, uint32_t d1, uint32_t d2)
{
    if (nlg < MAXLOG) {
        lg[nlg][0] = st; lg[nlg][1] = d1; lg[nlg][2] = d2;
    }
    nlg++;
}
static void fake_panic(void) { npanic++; }
static void fake_reset(void) { nreset++; }
static const gmctl_sink sink = { fake_midi, fake_panic, fake_reset };

static void fresh(void)
{
    gmctl_init(&sink);
    nlg = 0;
    npanic = 0;
    nreset = 0;
}
/* un paquet : octet 0 = cable/CIN, puis statut, d1, d2 */
static uint32_t pk(uint32_t cin, uint32_t a, uint32_t b, uint32_t c)
{
    return cin | (a << 8) | (b << 16) | (c << 24);
}
static int has(uint32_t st, uint32_t d1, uint32_t d2)
{
    int i;
    for (i = 0; i < nlg && i < MAXLOG; i++)
        if (lg[i][0] == st && lg[i][1] == d1 && lg[i][2] == d2)
            return 1;
    return 0;
}
/* un SysEx complet (F0 .. F7) en paquets USB-MIDI sur un port */
static void sysex(const uint8_t *b, int n, int port)
{
    int i = 0;
    while (n - i > 3) {
        gmctl_packet(pk(4, b[i], b[i + 1], b[i + 2]), port);
        i += 3;
    }
    gmctl_packet(pk(4 + (uint32_t)(n - i), b[i], n - i > 1 ? b[i + 1] : 0, n - i > 2 ? b[i + 2] : 0), port);
}

/* les valeurs par defaut GM : un seul appel au moteur (gm_reset_all), aucun message de canal */
static void test_init_applies_gm_defaults(void)
{
    nreset = 0;
    nlg = 0;
    gmctl_init(&sink);
    CHECK(gmctl_master_q12() == 4096, "master %u", (unsigned)gmctl_master_q12());
    CHECK(nreset == 1 && nlg == 0, "reset %d, messages %d", nreset, nlg);
    CHECK(gmctl_resets() == 0, "resets %u", (unsigned)gmctl_resets());
}

static void test_channel_messages_pass_through(void)
{
    fresh();
    gmctl_packet(pk(9, 0x93, 60, 100), PORT_USB);
    gmctl_packet(pk(0xE, 0xE2, 0x10, 0x20), PORT_USB);
    gmctl_packet(pk(0xD, 0xD1, 50, 0), PORT_BLE);
    gmctl_packet(pk(0xC, 0xC4, 17, 0), PORT_TRS);
    gmctl_packet(pk(0xB, 0xB5, 74, 33), PORT_USB);
    CHECK(nlg == 5, "nlg %d", nlg);
    CHECK(has(0x93, 60, 100) && has(0xE2, 0x10, 0x20) && has(0xD1, 50, 0) && has(0xC4, 17, 0) && has(0xB5, 74, 33),
          "messages");
}

static void test_cc0_cc32_ignored(void)
{
    fresh();
    gmctl_packet(pk(0xB, 0xB0, 0, 5), PORT_USB);
    gmctl_packet(pk(0xB, 0xB3, 32, 9), PORT_USB);
    CHECK(nlg == 0, "nlg %d", nlg);
}

static void test_realtime_ignored(void)
{
    fresh();
    gmctl_packet(pk(0xF, 0xF8, 0, 0), PORT_USB);
    gmctl_packet(pk(0xF, 0xFA, 0, 0), PORT_USB);
    gmctl_packet(pk(0xF, 0xFC, 0, 0), PORT_USB);
    CHECK(nlg == 0 && gmctl_resets() == 0, "nlg %d", nlg);
}

static void test_gm_system_on(void)
{
    fresh();
    gmctl_packet(pk(4, 0xF0, 0x7E, 0x7F), PORT_USB);
    gmctl_packet(pk(7, 0x09, 0x01, 0xF7), PORT_USB);
    CHECK(gmctl_resets() == 1, "resets %u", (unsigned)gmctl_resets());
    CHECK(nreset == 1 && nlg == 0, "reset %d, messages %d", nreset, nlg);
    gmctl_gm_reset();                            /* (la touche EDIT) : un reset aussi, non compte */
    CHECK(nreset == 2 && gmctl_resets() == 1, "reset %d, resets %u", nreset, (unsigned)gmctl_resets());
}

static void test_gm_system_on_any_device_id(void)
{
    static const uint8_t m[] = { 0xF0, 0x7E, 0x10, 0x09, 0x01, 0xF7 };
    uint32_t r;
    fresh();
    r = gmctl_resets();
    sysex(m, sizeof m, PORT_USB);
    CHECK(gmctl_resets() == r + 1, "resets %u", (unsigned)gmctl_resets());
}

static void test_master_volume(void)
{
    uint8_t m[] = { 0xF0, 0x7F, 0x7F, 0x04, 0x01, 0x00, 0x40, 0xF7 };
    uint32_t v;
    fresh();
    sysex(m, sizeof m, PORT_USB);
    v = gmctl_master_q12();
    CHECK(v >= 2047 && v <= 2049, "mid %u", (unsigned)v);
    m[5] = 0x7F; m[6] = 0x7F;
    sysex(m, sizeof m, PORT_USB);
    CHECK(gmctl_master_q12() == 4096, "max %u", (unsigned)gmctl_master_q12());
    m[5] = 0; m[6] = 0;
    sysex(m, sizeof m, PORT_USB);
    CHECK(gmctl_master_q12() == 0, "zero %u", (unsigned)gmctl_master_q12());
}

static void test_gm_on_resets_master_volume(void)
{
    static const uint8_t mv[] = { 0xF0, 0x7F, 0x7F, 0x04, 0x01, 0x00, 0x10, 0xF7 };
    static const uint8_t on[] = { 0xF0, 0x7E, 0x7F, 0x09, 0x01, 0xF7 };
    fresh();
    sysex(mv, sizeof mv, PORT_USB);
    CHECK(gmctl_master_q12() < 4096, "baisse");
    sysex(on, sizeof on, PORT_USB);
    CHECK(gmctl_master_q12() == 4096, "remis au maximal");
}

static void test_sysex_split_across_packets(void)
{
    uint32_t r;
    fresh();
    r = gmctl_resets();
    gmctl_packet(pk(4, 0xF0, 0x7E, 0x7F), PORT_BLE);
    gmctl_packet(pk(6, 0x09, 0x01, 0), PORT_BLE);   /* fin a 2 octets : 09 01, puis F7 dans le paquet suivant */
    CHECK(gmctl_resets() == r, "pas encore fini");
    gmctl_packet(pk(5, 0xF7, 0, 0), PORT_BLE);
    CHECK(gmctl_resets() == r + 1, "resets %u", (unsigned)gmctl_resets());
}

static void test_sysex_with_realtime_inside(void)
{
    uint32_t r;
    fresh();
    r = gmctl_resets();
    gmctl_packet(pk(4, 0xF0, 0x7E, 0x7F), PORT_USB);
    gmctl_packet(pk(0xF, 0xF8, 0, 0), PORT_USB);
    gmctl_packet(pk(6, 0x09, 0x01, 0), PORT_USB);
    gmctl_packet(pk(5, 0xF7, 0, 0), PORT_USB);
    CHECK(gmctl_resets() == r + 1, "resets %u", (unsigned)gmctl_resets());
}

static void test_long_foreign_sysex_ignored(void)
{
    uint8_t m[302];
    int i;
    fresh();
    m[0] = 0xF0; m[1] = 0x43;
    for (i = 2; i < 301; i++)
        m[i] = (uint8_t)(i & 0x7F);
    m[301] = 0xF7;
    sysex(m, 302, PORT_USB);
    CHECK(nlg == 0 && gmctl_resets() == 0, "nlg %d resets %u", nlg, (unsigned)gmctl_resets());
    gmctl_packet(pk(9, 0x90, 64, 90), PORT_USB);
    CHECK(nlg == 1 && has(0x90, 64, 90), "note on suivant");
}

static void test_long_sysex_with_embedded_gm_on_ignored(void)
{
    /* un long SysEx dont le debut ressemble a GM On mais qui continue : pas de reset */
    uint8_t m[40];
    int i;
    fresh();
    m[0] = 0xF0; m[1] = 0x7E; m[2] = 0x7F; m[3] = 0x09; m[4] = 0x01;
    for (i = 5; i < 39; i++)
        m[i] = 0x11;
    m[39] = 0xF7;
    sysex(m, 40, PORT_USB);
    CHECK(gmctl_resets() == 0 && nlg == 0, "resets %u", (unsigned)gmctl_resets());
}

static void test_sysex_state_per_port(void)
{
    static const uint8_t on[] = { 0xF0, 0x7E, 0x7F, 0x09, 0x01, 0xF7 };
    uint32_t r;
    fresh();
    r = gmctl_resets();
    gmctl_packet(pk(4, 0xF0, 0x7E, 0x7F), PORT_USB);
    sysex(on, sizeof on, PORT_BLE);
    CHECK(gmctl_resets() == r + 1, "ble reconnu");
    gmctl_packet(pk(7, 0x09, 0x01, 0xF7), PORT_USB);
    CHECK(gmctl_resets() == r + 2, "usb non corrompu");
}

static void test_port_lost_sends_all_notes_off(void)
{
    fresh();
    gmctl_port_lost(PORT_BLE);
    CHECK(npanic == 1, "panic %d", npanic);
}

static void test_port_lost_drops_partial_sysex(void)
{
    uint32_t r;
    fresh();
    r = gmctl_resets();
    gmctl_packet(pk(4, 0xF0, 0x7E, 0x7F), PORT_BLE);
    gmctl_port_lost(PORT_BLE);
    gmctl_packet(pk(7, 0x09, 0x01, 0xF7), PORT_BLE);
    CHECK(gmctl_resets() == r, "reste de SysEx jete");
}

static uint32_t last_cc(uint32_t st, uint32_t cc)   /* derniere valeur envoyee pour ce CC, 999 si aucune */
{
    int i;
    uint32_t v = 999;
    for (i = 0; i < nlg && i < MAXLOG; i++)
        if (lg[i][0] == st && lg[i][1] == cc)
            v = lg[i][2];
    return v;
}
static void cc(uint32_t ch, uint32_t n, uint32_t v) { gmctl_packet(pk(0xB, 0xB0 | ch, n, v), PORT_USB); }

static void test_defaults_when_file_sent_nothing(void)
{
    fresh();
    CHECK(gmctl_effective(3, TRIM_VOL) == 100 && gmctl_effective(3, TRIM_PAN) == 64 && gmctl_effective(3, TRIM_REV) == 40 &&
              gmctl_effective(3, TRIM_BRI) == 64, "defauts GM");
    CHECK(gmctl_trim_get(3, TRIM_VOL) == 100 && gmctl_trim_get(3, TRIM_PAN) == 0 && gmctl_trimmed(3) == 0, "neutre");
    gmctl_trim_step(3, TRIM_VOL, -6);                        /* 70 % de 100 */
    CHECK(gmctl_trim_get(3, TRIM_VOL) == 70 && gmctl_effective(3, TRIM_VOL) == 70 && gmctl_trimmed(3) == 1, "70 pour cent");
    CHECK(gmctl_trimmed(2) == 0, "autre canal");
}

static void test_trim_sends_corrected_cc(void)
{
    fresh();
    cc(2, 7, 80);
    nlg = 0;
    gmctl_trim_step(2, TRIM_VOL, -2);                        /* 90 % */
    CHECK(nlg == 1 && has(0xB2, 7, 72), "vol %d", nlg);
    gmctl_trim_step(2, TRIM_PAN, 10);
    CHECK(last_cc(0xB2, 10) == 74, "pan");
    gmctl_trim_step(2, TRIM_REV, -10);
    CHECK(last_cc(0xB2, 91) == 30, "rev");
    gmctl_trim_step(2, TRIM_BRI, 5);
    CHECK(last_cc(0xB2, 74) == 69, "bri");
    gmctl_trim_step(2, TRIM_VOL, 0);
    CHECK(last_cc(0xB2, 7) == 72, "zero cran");
}

static void test_file_cc_after_trim_keeps_trim(void)
{
    fresh();
    gmctl_trim_step(0, TRIM_VOL, -4);                        /* 80 % */
    gmctl_trim_step(0, TRIM_PAN, -10);
    nlg = 0;
    cc(0, 7, 50);
    cc(0, 10, 100);
    CHECK(nlg == 2 && has(0xB0, 7, 40) && has(0xB0, 10, 90), "corriges %d", nlg);
    CHECK(gmctl_effective(0, TRIM_VOL) == 40, "effective");
    cc(1, 7, 50);                                            /* un autre canal : intact */
    CHECK(has(0xB1, 7, 50), "canal 1");
}

static void test_gm_on_resets_trims(void)
{
    static const uint8_t on[] = { 0xF0, 0x7E, 0x7F, 0x09, 0x01, 0xF7 };
    fresh();
    cc(4, 7, 50);
    gmctl_trim_step(4, TRIM_VOL, 10);
    gmctl_trim_step(4, TRIM_REV, 30);
    sysex(on, 6, PORT_USB);
    CHECK(gmctl_trimmed(4) == 0 && gmctl_trim_get(4, TRIM_VOL) == 100 && gmctl_trim_get(4, TRIM_REV) == 0, "neutre");
    CHECK(gmctl_effective(4, TRIM_VOL) == 100 && gmctl_effective(4, TRIM_REV) == 40, "valeurs fichier oubliees");
    CHECK(nreset == 1, "un reset moteur, nreset %d", nreset);
}

static void test_edit_reset_resets_trims(void)
{
    fresh();
    cc(5, 10, 20);
    gmctl_trim_step(5, TRIM_PAN, 7);
    gmctl_gm_reset();
    CHECK(gmctl_trimmed(5) == 0 && gmctl_effective(5, TRIM_PAN) == 64, "neutre");
}

static void test_cc121_keeps_trims(void)
{
    fresh();
    cc(6, 7, 50);
    gmctl_trim_step(6, TRIM_VOL, -4);                        /* 80 % */
    gmctl_trim_step(6, TRIM_PAN, 5);
    nlg = 0;
    cc(6, 121, 0);
    CHECK(has(0xB6, 121, 0), "CC121 transmis");
    CHECK(has(0xB6, 7, 80) && has(0xB6, 10, 69), "corrections renvoyees");
    CHECK(has(0xB6, 91, 40) && has(0xB6, 74, 64), "les 4 CC renvoyes (le moteur ne remet pas CC7/10/91/74)");
    CHECK(gmctl_trim_get(6, TRIM_VOL) == 80 && gmctl_trimmed(6) == 1, "corrections gardees");
    CHECK(gmctl_effective(6, TRIM_VOL) == 80, "valeur fichier = defaut GM 100");
    nlg = 0;
    cc(7, 7, 80);
    cc(7, 91, 10);
    nlg = 0;
    cc(7, 121, 0);                                           /* canal sans correction : defauts GM renvoyes quand meme */
    CHECK(nlg == 5 && has(0xB7, 121, 0) && has(0xB7, 7, 100) && has(0xB7, 10, 64) && has(0xB7, 91, 40) && has(0xB7, 74, 64),
          "nlg %d", nlg);
    gmctl_trim_step(7, TRIM_VOL, -2);                        /* 90 % de 100, pas de saut vers 80 x 90 % */
    CHECK(last_cc(0xB7, 7) == 90, "cran apres CC121");
}

static void test_volume_clamped(void)
{
    fresh();
    gmctl_trim_step(1, TRIM_VOL, 100);
    CHECK(gmctl_trim_get(1, TRIM_VOL) == 200 && gmctl_effective(1, TRIM_VOL) == 127, "200 pour cent");
    cc(1, 7, 127);
    CHECK(last_cc(0xB1, 7) == 127, "127");
    gmctl_trim_step(1, TRIM_VOL, -1000);
    CHECK(gmctl_trim_get(1, TRIM_VOL) == 0 && gmctl_effective(1, TRIM_VOL) == 0, "zero");
    gmctl_trim_step(1, TRIM_VOL, 2147483647);
    gmctl_trim_step(1, TRIM_VOL, -2147483647 - 1);
    CHECK(gmctl_trim_get(1, TRIM_VOL) == 0, "extremes sans debordement");
}

static void test_pan_rev_bri_bounds(void)
{
    fresh();
    gmctl_trim_step(8, TRIM_PAN, 1000);
    gmctl_trim_step(8, TRIM_REV, 1000);
    gmctl_trim_step(8, TRIM_BRI, 1000);
    CHECK(gmctl_trim_get(8, TRIM_PAN) == 63 && gmctl_trim_get(8, TRIM_REV) == 127 && gmctl_trim_get(8, TRIM_BRI) == 63, "hauts");
    CHECK(gmctl_effective(8, TRIM_PAN) == 127 && gmctl_effective(8, TRIM_REV) == 127 && gmctl_effective(8, TRIM_BRI) == 127,
          "valeurs hautes");
    gmctl_trim_step(8, TRIM_PAN, -1000);
    gmctl_trim_step(8, TRIM_REV, -1000);
    gmctl_trim_step(8, TRIM_BRI, -1000);
    CHECK(gmctl_trim_get(8, TRIM_PAN) == -64 && gmctl_trim_get(8, TRIM_REV) == -127 && gmctl_trim_get(8, TRIM_BRI) == -64, "bas");
    CHECK(gmctl_effective(8, TRIM_PAN) == 0 && gmctl_effective(8, TRIM_REV) == 0 && gmctl_effective(8, TRIM_BRI) == 0,
          "valeurs basses");
    gmctl_trim_step(16, TRIM_VOL, 1);                        /* canal invalide : sans effet */
    gmctl_trim_step(0, TRIM_N, 1);
    CHECK(gmctl_trimmed(16) == 0 && gmctl_effective(16, TRIM_VOL) == 0, "invalide");
}

/* ---- programme choisi a la main (PRESET) : un Program Change comme ceux du fichier ---- */
static void pc(uint32_t ch, uint32_t p) { gmctl_packet(pk(0xC, 0xC0 | ch, p, 0), PORT_USB); }

static void test_program_step_sends_program_change(void)
{
    fresh();
    CHECK(gmctl_program(0) == 0, "piano au depart : %d", gmctl_program(0));
    CHECK(gmctl_program_step(0, 1) == 1, "un cran : programme 1");
    CHECK(has(0xC0, 1, 0), "Program Change 1 envoye au moteur sur le canal 1");
    CHECK(gmctl_program_step(0, 3) == 4, "trois crans de plus : 4");
    CHECK(gmctl_program(0) == 4, "programme retenu : %d", gmctl_program(0));
    CHECK(gmctl_program(1) == 0, "les autres canaux ne bougent pas");
}

static void test_program_step_wraps(void)
{
    fresh();
    CHECK(gmctl_program_step(2, -1) == 127, "sous 0 : 127");
    CHECK(has(0xC2, 127, 0), "Program Change 127 sur le canal 3");
    CHECK(gmctl_program_step(2, 1) == 0, "au-dessus de 127 : 0");
    CHECK(gmctl_program_step(2, 300) == 300 % 128, "beaucoup de crans : modulo 128");
    CHECK(gmctl_program_step(2, -300) == 0, "et retour");
}

static void test_program_step_follows_file(void)
{
    fresh();
    pc(4, 40);                                   /* le fichier choisit le violon */
    CHECK(gmctl_program(4) == 40, "le programme du fichier est suivi : %d", gmctl_program(4));
    CHECK(gmctl_program_step(4, 1) == 41, "PRESET part du programme du fichier");
    pc(4, 0);                                    /* un Program Change du fichier reprend la main (comportement GM) */
    CHECK(gmctl_program(4) == 0, "le fichier ecrase le choix fait a la main");
}

static void test_program_step_ignores_drums(void)
{
    fresh();
    nlg = 0;
    CHECK(gmctl_program_step(9, 1) == 0, "canal 10 : la batterie, sans changement");
    CHECK(nlg == 0, "rien envoye au moteur sur le canal 10 (%d messages)", nlg);
    CHECK(gmctl_program_step(16, 1) == 0, "canal invalide : rien");
    CHECK(nlg == 0, "rien envoye pour un canal invalide");
}

static void test_program_back_to_piano_on_reset(void)
{
    static const uint8_t gm_on[] = { 0xF0, 0x7E, 0x7F, 0x09, 0x01, 0xF7 };
    fresh();
    gmctl_program_step(0, 10);
    gmctl_gm_reset();                            /* EDIT tenu : GM reset */
    CHECK(gmctl_program(0) == 0, "GM reset : piano (%d)", gmctl_program(0));
    gmctl_program_step(5, 7);
    sysex(gm_on, sizeof gm_on, PORT_USB);        /* GM System On du fichier */
    CHECK(gmctl_program(5) == 0, "GM System On : piano (%d)", gmctl_program(5));
}

int main(void)
{
    test_program_step_sends_program_change();
    test_program_step_wraps();
    test_program_step_follows_file();
    test_program_step_ignores_drums();
    test_program_back_to_piano_on_reset();
    test_defaults_when_file_sent_nothing();
    test_trim_sends_corrected_cc();
    test_file_cc_after_trim_keeps_trim();
    test_gm_on_resets_trims();
    test_edit_reset_resets_trims();
    test_cc121_keeps_trims();
    test_volume_clamped();
    test_pan_rev_bri_bounds();
    test_init_applies_gm_defaults();
    test_channel_messages_pass_through();
    test_cc0_cc32_ignored();
    test_realtime_ignored();
    test_gm_system_on();
    test_gm_system_on_any_device_id();
    test_master_volume();
    test_gm_on_resets_master_volume();
    test_sysex_split_across_packets();
    test_sysex_with_realtime_inside();
    test_long_foreign_sysex_ignored();
    test_long_sysex_with_embedded_gm_on_ignored();
    test_sysex_state_per_port();
    test_port_lost_sends_all_notes_off();
    test_port_lost_drops_partial_sysex();
    printf("%d checks, %d failed\n", checks, fails);
    return fails ? 1 : 0;
}
