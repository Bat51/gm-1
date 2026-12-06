/* SPDX-License-Identifier: GPL-3.0-only */
/* Rendu WAV d'un fichier MIDI standard par le vrai moteur de GM-1 (spike banques, phase 4) : app/gmctl.c (la couche
 * GM : GM System On, Master Volume, corrections), app/dsp/gm.c (file MIDI, 24 voix, EAS a -6 dB, coude doux, 22,05 kHz
 * doubles vers 44,1) et Sonivox EAS avec la banque compilee (tools/render_wav/build.sh, une compilation par banque).
 * Les evenements passent par gmctl_packet comme les paquets USB-MIDI du firmware, la file est videe au debut de
 * chaque bloc de 256 trames (APP_BLOCK de fm1-base), gain maitre 4096 (Q12, plein). Sortie : WAV 16 bits stereo
 * 44,1 kHz (le 24 bits du moteur arrondi).
 *
 *   render_wav IN.mid OUT.wav [secondes_max]     (2 s de queue apres la derniere note ou la limite)
 *   BANKMIX=REGION.bin render_wav ...            avec la banque d'appoint (app/dsp/bankmix.h), comme le firmware
 *                                                quand sa region de ressources est valide ; sa section application :
 *                                                BANKMIX_APP=APP.bin, sinon REGION-app.bin s'il existe */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <stdint.h>
#include "gm.h"
#include "gmctl.h"
#include "bankmix.h"

#define BLK 256u
#define RATE 44100u

typedef struct {
    double t;              /* secondes */
    uint32_t seq;          /* ordre d'origine (tri stable) */
    uint8_t kind;          /* 0 canal, 1 SysEx */
    uint8_t b[3];
    uint32_t len;          /* SysEx : octets apres F0, F7 compris */
    const uint8_t *data;
} ev_t;

static ev_t *evs;
static size_t nev, cap;
static void push(ev_t e)
{
    if (nev == cap) {
        cap = cap ? cap * 2 : 4096;
        evs = realloc(evs, cap * sizeof *evs);
        if (!evs) {
            fprintf(stderr, "memoire\n");
            exit(1);
        }
    }
    e.seq = (uint32_t)nev;
    evs[nev++] = e;
}

static uint32_t be(const uint8_t *p, int n)
{
    uint32_t v = 0;
    while (n--)
        v = v << 8 | *p++;
    return v;
}
static uint32_t vlq(const uint8_t **pp, const uint8_t *end)
{
    uint32_t v = 0;
    const uint8_t *p = *pp;
    while (p < end) {
        uint8_t c = *p++;
        v = v << 7 | (c & 0x7Fu);
        if (!(c & 0x80u))
            break;
    }
    *pp = p;
    return v;
}

/* les changements de tempo (tick -> us par noire), toutes pistes confondues */
typedef struct { uint64_t tick; uint32_t us; } tempo_t;
static tempo_t tempos[4096];
static int ntempo;

typedef struct { uint64_t tick; uint32_t seq; ev_t e; } raw_t;
static raw_t *raws;
static size_t nraw, rcap;
static void raw_push(uint64_t tick, ev_t e)
{
    if (nraw == rcap) {
        rcap = rcap ? rcap * 2 : 4096;
        raws = realloc(raws, rcap * sizeof *raws);
        if (!raws) {
            fprintf(stderr, "memoire\n");
            exit(1);
        }
    }
    raws[nraw].tick = tick;
    raws[nraw].seq = (uint32_t)nraw;
    raws[nraw].e = e;
    nraw++;
}
static int raw_cmp(const void *a, const void *b)
{
    const raw_t *x = a, *y = b;
    if (x->tick != y->tick)
        return x->tick < y->tick ? -1 : 1;
    return x->seq < y->seq ? -1 : x->seq > y->seq;
}
static int tempo_cmp(const void *a, const void *b)
{
    const tempo_t *x = a, *y = b;
    return x->tick < y->tick ? -1 : x->tick > y->tick;
}

static int parse_smf(const uint8_t *f, size_t n)
{
    uint32_t ntrk, div, t;
    const uint8_t *p = f, *end = f + n;
    if (n < 14 || memcmp(f, "MThd", 4))
        return -1;
    ntrk = be(f + 10, 2);
    div = be(f + 12, 2);
    if (div & 0x8000u) {
        fprintf(stderr, "division SMPTE non geree\n");
        return -1;
    }
    p = f + 8 + be(f + 4, 4);
    for (t = 0; t < ntrk && p + 8 <= end; t++) {
        uint32_t len = be(p + 4, 4);
        const uint8_t *q = p + 8, *qe = q + len;
        uint64_t tick = 0;
        uint8_t rs = 0;
        if (memcmp(p, "MTrk", 4)) {
            p = qe;
            continue;
        }
        if (qe > end)
            qe = end;
        while (q < qe) {
            uint8_t st;
            tick += vlq(&q, qe);
            if (q >= qe)
                break;
            st = *q;
            if (st & 0x80u)
                q++;
            else
                st = rs;
            if (st == 0xFF) {
                uint8_t type = *q++;
                uint32_t l = vlq(&q, qe);
                if (type == 0x51 && l == 3 && ntempo < 4096) {
                    tempos[ntempo].tick = tick;
                    tempos[ntempo].us = be(q, 3);
                    ntempo++;
                }
                q += l;
                if (type == 0x2F)
                    break;
            } else if (st == 0xF0 || st == 0xF7) {
                uint32_t l = vlq(&q, qe);
                ev_t e = {0};
                if (st == 0xF0) {
                    e.kind = 1;
                    e.len = l;
                    e.data = q;
                    raw_push(tick, e);
                }
                q += l;
            } else if (st >= 0x80 && st < 0xF0) {
                ev_t e = {0};
                uint8_t hi = st & 0xF0u;
                rs = st;
                e.b[0] = st;
                e.b[1] = *q++ & 0x7Fu;
                if (hi != 0xC0 && hi != 0xD0)
                    e.b[2] = *q++ & 0x7Fu;
                raw_push(tick, e);
            } else {
                break;          /* octet inattendu : fin de la piste */
            }
        }
        p = p + 8 + len;
    }
    qsort(raws, nraw, sizeof *raws, raw_cmp);
    qsort(tempos, (size_t)ntempo, sizeof *tempos, tempo_cmp);
    {
        uint64_t last_tick = 0;
        double sec = 0;
        uint32_t us = 500000;
        int ti = 0;
        for (size_t i = 0; i < nraw; i++) {
            uint64_t tk = raws[i].tick;
            while (ti < ntempo && tempos[ti].tick <= tk) {
                sec += (double)(tempos[ti].tick - last_tick) * us / 1e6 / div;
                last_tick = tempos[ti].tick;
                us = tempos[ti].us;
                ti++;
            }
            raws[i].e.t = sec + (double)(tk - last_tick) * us / 1e6 / div;
            push(raws[i].e);
        }
    }
    return 0;
}

static void send(const ev_t *e)
{
    if (e->kind == 0) {
        uint32_t cin = e->b[0] >> 4;
        gmctl_packet(cin | (uint32_t)e->b[0] << 8 | (uint32_t)e->b[1] << 16 | (uint32_t)e->b[2] << 24, 0);
    } else {
        /* le SysEx en paquets d'un octet (CIN 5), comme app.c le remet a gmctl : F0, les donnees, F7 */
        gmctl_packet(5u | 0xF0u << 8, 0);
        for (uint32_t i = 0; i < e->len; i++)
            gmctl_packet(5u | (uint32_t)e->data[i] << 8, 0);
    }
}

static void wr32(FILE *f, uint32_t v) { uint8_t b[4] = {(uint8_t)v, (uint8_t)(v >> 8), (uint8_t)(v >> 16), (uint8_t)(v >> 24)}; fwrite(b, 1, 4, f); }
static void wr16(FILE *f, uint32_t v) { uint8_t b[2] = {(uint8_t)v, (uint8_t)(v >> 8)}; fwrite(b, 1, 2, f); }

int main(int argc, char **argv)
{
    static int32_t out[2 * BLK];
    static int16_t pcm[2 * BLK];
    static const gmctl_sink sink = {gm_midi, gm_panic, gm_reset_all};
    FILE *f, *w;
    uint8_t *buf;
    long sz;
    double maxs = argc > 3 ? atof(argv[3]) : 0, endt;
    uint64_t frames = 0, total;
    size_t i = 0;
    int32_t peak = 0;
    uint64_t clip = 0;
    if (argc < 3) {
        fprintf(stderr, "usage: %s IN.mid OUT.wav [secondes_max]\n", argv[0]);
        return 2;
    }
    f = fopen(argv[1], "rb");
    if (!f) {
        perror(argv[1]);
        return 1;
    }
    fseek(f, 0, SEEK_END);
    sz = ftell(f);
    fseek(f, 0, SEEK_SET);
    buf = malloc((size_t)sz);
    if (!buf || fread(buf, 1, (size_t)sz, f) != (size_t)sz) {
        fprintf(stderr, "lecture\n");
        return 1;
    }
    fclose(f);
    if (parse_smf(buf, (size_t)sz)) {
        fprintf(stderr, "%s : pas un SMF lisible\n", argv[1]);
        return 1;
    }
    endt = nev ? evs[nev - 1].t : 0;
    if (maxs > 0 && endt > maxs)
        endt = maxs;
    total = (uint64_t)((endt + 2.0) * RATE);
    if (getenv("BANKMIX")) {                  /* (en .bss : pres des echantillons de Sonivox, decalages EAS sur 32 bits) */
        static uint8_t res[1u << 20] __attribute__((aligned(4)));
        static uint8_t app[1u << 20] __attribute__((aligned(4)));
        static char ap[4096];
        const char *rp = getenv("BANKMIX");
        FILE *r = fopen(rp, "rb");
        size_t n = r ? fread(res, 1, sizeof res, r) : 0, an = 0;
        int rc;
        if (r)
            fclose(r);
        if (getenv("BANKMIX_APP")) {
            snprintf(ap, sizeof ap, "%s", getenv("BANKMIX_APP"));
        } else {
            size_t l = strlen(rp);
            snprintf(ap, sizeof ap, "%.*s-app.bin", (int)(l > 4 && !strcmp(rp + l - 4, ".bin") ? l - 4 : l), rp);
        }
        r = fopen(ap, "rb");
        if (r) {
            an = fread(app, 1, sizeof app, r);
            fclose(r);
        }
        rc = bankmix_init(n ? res : 0, (uint32_t)n, an ? app : 0, (uint32_t)an);
        if (rc) {
            fprintf(stderr, "%s : banque d'appoint refusee (%d)\n", getenv("BANKMIX"), rc);
            return 1;
        }
    }
    if (gm_init() || bankmix_reason() == BANKMIX_E_ENGINE) {
        fprintf(stderr, "gm_init a echoue\n");
        return 1;
    }
    gmctl_init(&sink);
    w = fopen(argv[2], "wb");
    if (!w) {
        perror(argv[2]);
        return 1;
    }
    fwrite("RIFF", 1, 4, w); wr32(w, 36 + (uint32_t)(total * 4)); fwrite("WAVEfmt ", 1, 8, w);
    wr32(w, 16); wr16(w, 1); wr16(w, 2); wr32(w, RATE); wr32(w, RATE * 4); wr16(w, 4); wr16(w, 16);
    fwrite("data", 1, 4, w); wr32(w, (uint32_t)(total * 4));
    while (frames < total) {
        double bend = (double)(frames + BLK) / RATE;
        uint32_t k, n = (uint32_t)(total - frames < BLK ? total - frames : BLK);
        /* ce qui arrive pendant le bloc est pris au debut du suivant (gm_render vide la file au debut) */
        while (i < nev && evs[i].t < bend - (double)BLK / RATE && (maxs <= 0 || evs[i].t <= maxs))
            send(&evs[i++]);
        if (maxs > 0 && i < nev && evs[i].t > maxs) {   /* la limite : tout s'arrete, la queue sonne */
            gm_panic();
            i = nev;
        }
        gm_render(out, BLK, (uint32_t)((uint64_t)4096u * gmctl_master_q12() >> 12));
        for (k = 0; k < 2 * BLK; k++) {
            int32_t v = out[k], a = v < 0 ? -v : v, s = (v + 128) >> 8;
            if (a > peak)
                peak = a;
            if (a >= 8388000)
                clip++;
            pcm[k] = (int16_t)(s > 32767 ? 32767 : s < -32768 ? -32768 : s);
        }
        fwrite(pcm, 4, n, w);
        frames += n;
    }
    fclose(w);
    printf("%s : %.1f s, crete %.3f FS, %llu ech. >= pleine echelle, pertes de file %u, pool EAS %u/%u\n", argv[2],
           (double)total / RATE, peak / 8388607.0, (unsigned long long)clip, gm_dropped, gm_mem_used(), gm_mem_size());
    return 0;
}
