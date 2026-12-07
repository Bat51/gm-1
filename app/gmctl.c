/* SPDX-License-Identifier: GPL-3.0-only */
/* La couche GM pure : voir gmctl.h. Aucune allocation ; un tampon SysEx de 16 octets par port. */
#include "gmctl.h"

#define SYX_MAX 16u

typedef struct {
    uint8_t active;             /* dans un SysEx (F0 vu, F7 pas encore) */
    uint8_t over;               /* plus long que le tampon : ignore jusqu'a F7 */
    uint8_t len;
    uint8_t buf[SYX_MAX];       /* les octets apres F0 */
} syx_t;

static gmctl_sink snk;
static syx_t syx[GMCTL_NPORTS];
static uint32_t master_q12 = 4096u;
static uint32_t resets;

#define NCH 16u
static const uint8_t trim_cc[TRIM_N] = { 7, 10, 91, 74 };
static const uint8_t gm_def[TRIM_N] = { 100, 64, 40, 64 };
static const int16_t trim_lo[TRIM_N] = { 0, -64, -127, -64 };
static const int16_t trim_hi[TRIM_N] = { 200, 63, 127, 63 };
static const int16_t trim_neutral[TRIM_N] = { 100, 0, 0, 0 };
static uint8_t file_val[NCH][TRIM_N];      /* la derniere valeur envoyee par le fichier (defauts GM sinon) */
static int16_t trim_val[NCH][TRIM_N];      /* volume en %, autres en decalage */
static uint8_t prog[NCH];                  /* le dernier Program Change du canal (fichier ou PRESET) */
#define DRUM_CH 9u

static void trims_neutral(void)
{
    unsigned c, t;
    for (c = 0; c < NCH; c++)
        for (t = 0; t < TRIM_N; t++) {
            file_val[c][t] = gm_def[t];
            trim_val[c][t] = trim_neutral[t];
        }
}

static uint8_t effective(unsigned c, unsigned t)
{
    int32_t v, f = file_val[c][t];
    if (t == TRIM_VOL)
        v = (f * trim_val[c][t] + 50) / 100;
    else
        v = f + trim_val[c][t];
    return (uint8_t)(v < 0 ? 0 : v > 127 ? 127 : v);
}

uint8_t gmctl_effective(uint8_t ch, enum gmctl_trim t)
{
    return ch < NCH && (unsigned)t < TRIM_N ? effective(ch, (unsigned)t) : 0;
}

int32_t gmctl_trim_get(uint8_t ch, enum gmctl_trim t)
{
    return ch < NCH && (unsigned)t < TRIM_N ? trim_val[ch][t] : 0;
}

int gmctl_trimmed(uint8_t ch)
{
    unsigned t;
    if (ch >= NCH)
        return 0;
    for (t = 0; t < TRIM_N; t++)
        if (trim_val[ch][t] != trim_neutral[t])
            return 1;
    return 0;
}

static void out(uint32_t st, uint32_t d1, uint32_t d2)
{
    if (snk.midi)
        snk.midi(st, d1, d2);
}

void gmctl_trim_step(uint8_t ch, enum gmctl_trim t, int32_t detents)
{
    int32_t lo, hi, v;
    if (ch >= NCH || (unsigned)t >= TRIM_N)
        return;
    lo = trim_lo[t];
    hi = trim_hi[t];
    if (t == TRIM_VOL)
        detents = detents > 100 ? 100 : detents < -100 ? -100 : detents;   /* evite le debordement du produit */
    else
        detents = detents > 255 ? 255 : detents < -255 ? -255 : detents;
    v = trim_val[ch][t] + detents * (t == TRIM_VOL ? 5 : 1);
    trim_val[ch][t] = (int16_t)(v < lo ? lo : v > hi ? hi : v);
    out(0xB0u | ch, trim_cc[t], effective(ch, (unsigned)t));
}

/* le moteur applique les valeurs par defaut lui-meme (une entree de sa file, pas 224 messages) : les defauts GM du moteur
 * sont deja les valeurs neutres corrigees (CC7 100, CC10 64, CC91 40, CC74 64), rien a renvoyer */
void gmctl_gm_reset(void)
{
    unsigned c;
    trims_neutral();
    for (c = 0; c < NCH; c++)
        prog[c] = 0;
    if (snk.reset)
        snk.reset();
    master_q12 = 4096u;
}

void gmctl_init(const gmctl_sink *sink)
{
    uint32_t i;
    snk.midi = sink ? sink->midi : 0;
    snk.panic = sink ? sink->panic : 0;
    snk.reset = sink ? sink->reset : 0;
    for (i = 0; i < GMCTL_NPORTS; i++)
        syx[i].active = 0;
    gmctl_gm_reset();
    resets = 0;
}

/* un SysEx complet (F0 et F7 exclus) */
static void syx_done(const syx_t *s)
{
    if (s->over)
        return;
    if (s->len == 4 && s->buf[0] == 0x7E && s->buf[2] == 0x09 && s->buf[3] == 0x01) {   /* GM System On, tout ID */
        resets++;
        gmctl_gm_reset();
    } else if (s->len == 6 && s->buf[0] == 0x7F && s->buf[2] == 0x04 && s->buf[3] == 0x01) {   /* Master Volume */
        uint32_t v = (uint32_t)s->buf[4] | ((uint32_t)s->buf[5] << 7);
        master_q12 = v * 4096u / 16383u;
    }
}

static void syx_byte(syx_t *s, uint8_t b)
{
    if (b == 0xF0) {
        s->active = 1;
        s->over = 0;
        s->len = 0;
    } else if (!s->active) {
        return;
    } else if (b == 0xF7) {
        syx_done(s);
        s->active = 0;
    } else if (b & 0x80u) {
        s->active = 0;          /* un autre statut interrompt le SysEx */
    } else if (s->len < SYX_MAX) {
        s->buf[s->len++] = b;
    } else {
        s->over = 1;
    }
}

void gmctl_packet(uint32_t pkt, int port)
{
    uint32_t cin = pkt & 0x0Fu, st = (pkt >> 8) & 0xFFu, d1 = (pkt >> 16) & 0xFFu, d2 = (pkt >> 24) & 0xFFu;
    if (port < 0 || port >= GMCTL_NPORTS)
        return;
    if (cin >= 0x8u && cin <= 0xEu) {
        if (st < 0x80u || st >= 0xF0u)
            return;
        if ((st & 0xF0u) == 0xB0u && (d1 == 0u || d1 == 32u))   /* selection de banque ignoree */
            return;
        d1 &= 0x7Fu;
        d2 &= 0x7Fu;
        if ((st & 0xF0u) == 0xC0u)
            prog[st & 0x0Fu] = (uint8_t)d1;
        if ((st & 0xF0u) == 0xB0u) {
            unsigned c = st & 0x0Fu, t;
            if (d1 == 121u) {                                 /* Reset All Controllers : fichier aux defauts, corrections gardees */
                out(st, d1, d2);
                for (t = 0; t < TRIM_N; t++) {
                    file_val[c][t] = gm_def[t];
                    out(st, trim_cc[t], effective(c, t));   /* le moteur ne remet pas ces 4 CC sur CC121 */
                }
                return;
            }
            for (t = 0; t < TRIM_N; t++)
                if (d1 == trim_cc[t]) {
                    file_val[c][t] = (uint8_t)d2;
                    out(st, d1, effective(c, t));
                    return;
                }
        }
        out(st, d1, d2);
    } else if (cin >= 0x4u && cin <= 0x7u) {                  /* SysEx : 3, 1, 2 ou 3 octets */
        uint8_t b[3];
        uint32_t i, n = cin == 4u ? 3u : cin - 4u;
        b[0] = (uint8_t)st; b[1] = (uint8_t)d1; b[2] = (uint8_t)d2;
        for (i = 0; i < n; i++)
            syx_byte(&syx[port], b[i]);
    }
    /* temps reel (CIN F), systeme commun a 2/3 octets, divers : ignores, sans toucher au SysEx en cours */
}

void gmctl_port_lost(int port)
{
    if (port >= 0 && port < GMCTL_NPORTS)
        syx[port].active = 0;
    if (snk.panic)
        snk.panic();
}

uint32_t gmctl_master_q12(void) { return master_q12; }
uint32_t gmctl_resets(void) { return resets; }

uint8_t gmctl_program(uint8_t ch) { return ch < NCH ? prog[ch] : 0; }

uint8_t gmctl_program_step(uint8_t ch, int32_t detents)
{
    int32_t p;
    if (ch >= NCH)
        return 0;
    if (ch == DRUM_CH || !detents)
        return prog[ch];
    p = ((int32_t)prog[ch] + detents % 128 + 128) % 128;
    prog[ch] = (uint8_t)p;
    out(0xC0u | ch, (uint32_t)p, 0);
    return prog[ch];
}
