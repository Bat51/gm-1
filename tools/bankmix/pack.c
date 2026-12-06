/* SPDX-License-Identifier: GPL-3.0-only */
/* Le paquet de la banque d'appoint (app/dsp/bankmix.h, docs/notes/phase4-faisabilite.md) : la banque Sonivox du
 * firmware (app/dsp/eas/wt_200k_G.c, liee telle quelle : sa copie est exacte par construction) puis, pour chaque
 * programme demande, ses regions, articulations et echantillons pris dans une banque source (une sortie de
 * tools/sf2_to_eas.py, compilee sous le nom bankmix_srcN), index renumerotes a la suite de ceux de Sonivox.
 *
 *   tools/bankmix/make_region.sh BANQUE.c SORTIE.bin GM...     (GM : numeros 1..128 ; compile et lance ceci)
 *   tools/bankmix/make_region.sh --place N --place-app M SORTIE.bin A.c:3,7 B.c:14,42   (plusieurs sources)
 *   pack SORTIE.bin [--place N] [--place-app M] [S:]GM...      (S : la source 0..3)
 * Ecrit SORTIE.bin (la charge de la region) et SORTIE-app.bin (la section de la zone application, version 2 :
 * les echantillons qui ne tiennent pas dans --place ; vide sans --place-app). Trop grand : code 3, « excedent N ».
 *
 * bankmix_pack() sert aussi aux tests (tests/host/bankmix_test.c, avec -DBANKMIX_PACK_NO_MAIN). */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include "eas_options.h"
#include "eas_sndlib.h"
#include "bankmix.h"

#define A4(x) (((x) + 3u) & ~3u)
#define BANKMIX_PACK_SRC 4                /* banques sources au plus */

/* la premiere region du programme p (0..127) de la banque melodique de lib, INVALID_REGION_INDEX sinon */
static unsigned first_region(const S_EAS *lib, unsigned p)
{
    unsigned i;
    for (i = 0; i < lib->numBanks; i++)
        if (lib->pBanks[i].locale == BANKMIX_MELODIC)
            return lib->pBanks[i].regionIndex[p];
    return INVALID_REGION_INDEX;
}

/* Les programmes progs[k] (MIDI 0..127), chacun pris dans la banque source src[which[k]] (which 0 : tous dans src[0]).
 * La region (out, au plus cap octets) recoit les tables puis les echantillons tant qu'ils y tiennent ; les suivants
 * vont dans la section application (app, au plus app_cap octets ; *app_len : ses octets, 0 si elle ne sert pas).
 * -> octets de la region ; -1 : erreur (message sur stderr) ; -2 : trop grand, *excess = les octets d'echantillons
 * (garde et alignement compris) qui ne tiennent nulle part. */
long bankmix_pack(const S_EAS *sv, const S_EAS *const *src, const uint8_t *which, const uint8_t *progs, unsigned n,
                  uint8_t *out, size_t cap, uint8_t *app, size_t app_cap, uint32_t *app_len, uint32_t *excess)
{
    static uint16_t art_map[BANKMIX_PACK_SRC][0x4000], wave_map[BANKMIX_PACK_SRC][0x4000];
    bankmix_hdr_t h;
    bankmix_prog_t pe[128];
    S_WT_REGION *regs;
    S_ARTICULATION *arts;
    uint32_t *lens, *offs, *pos_of, pos, rpos, apos, miss;
    unsigned nr = sv->numWTRegions, na = sv->numArticulations, nw = sv->numSamples, i, k, s;
    size_t cr = sv->numWTRegions + 0x400u, ca = sv->numArticulations + 0x400u, cw = BANKMIX_MAX_WAVES;
    uint8_t *samples;
    long total;

    *app_len = 0, *excess = 0;
    if (n > 128) {
        fprintf(stderr, "pack: %u programmes\n", n);
        return -1;
    }
    for (k = 0; k < n; k++) {
        s = which ? which[k] : 0u;
        if (s >= BANKMIX_PACK_SRC || !src[s] || src[s]->libAttr != sv->libAttr) {
            fprintf(stderr, "pack: programme %u : source %u absente ou d'un autre format\n", progs[k] + 1u, s);
            return -1;
        }
    }
    regs = calloc(cr, sizeof *regs), arts = calloc(ca, sizeof *arts), lens = calloc(cw, 4), offs = calloc(cw, 4);
    pos_of = calloc(cw, 4);
    samples = calloc(1, 4u << 20);
    if (!regs || !arts || !lens || !offs || !pos_of || !samples)
        return -1;
    memcpy(regs, sv->pWTRegions, nr * sizeof *regs);           /* la copie de Sonivox, octet par octet */
    memcpy(arts, sv->pArticulations, na * sizeof *arts);
    memcpy(lens, sv->pSampleLen, nw * 4u);
    memset(art_map, 0xFF, sizeof art_map);
    memset(wave_map, 0xFF, sizeof wave_map);
    pos = 0;
    for (k = 0; k < n; k++) {
        const S_EAS *sl;
        unsigned r;
        s = which ? which[k] : 0u;
        sl = src[s];
        r = first_region(sl, progs[k]);
        if (progs[k] > 127 || r == INVALID_REGION_INDEX || r >= sl->numWTRegions) {
            fprintf(stderr, "pack: programme %u absent de la banque source %u\n", progs[k] + 1u, s);
            return -1;
        }
        for (i = 0; i < k; i++)
            if (pe[i].program == progs[k]) {
                fprintf(stderr, "pack: programme %u en double\n", progs[k] + 1u);
                return -1;
            }
        pe[k].program = progs[k], pe[k].rsv = 0, pe[k].region = (uint16_t)nr;
        for (;; r++) {
            S_WT_REGION w;
            if (nr >= cr || r >= sl->numWTRegions)
                return -1;
            w = sl->pWTRegions[r];
            if (art_map[s][w.artIndex] == 0xFFFFu) {
                if (na >= ca)
                    return -1;
                arts[na] = sl->pArticulations[w.artIndex];
                art_map[s][w.artIndex] = (uint16_t)na++;
            }
            if (!(w.region.keyGroupAndFlags & REGION_FLAG_USE_WAVE_GENERATOR) && wave_map[s][w.waveIndex] == 0xFFFFu) {
                uint32_t len = sl->pSampleLen[w.waveIndex];
                if (nw >= cw || pos + len + BANKMIX_WAVE_PAD > (4u << 20))
                    return -1;
                /* l'echantillon et les octets qui le suivent dans la source (ce que l'interpolation y lisait) */
                memcpy(samples + pos, (const uint8_t *)sl->pSamples + sl->pSampleOffsets[w.waveIndex],
                       len + BANKMIX_WAVE_PAD);
                lens[nw] = len;
                pos_of[nw] = pos;
                pos = A4(pos + len + BANKMIX_WAVE_PAD);
                wave_map[s][w.waveIndex] = (uint16_t)nw++;
            }
            w.artIndex = art_map[s][w.artIndex];
            if (!(w.region.keyGroupAndFlags & REGION_FLAG_USE_WAVE_GENERATOR))
                w.waveIndex = wave_map[s][w.waveIndex];
            regs[nr++] = w;
            if (w.region.keyGroupAndFlags & REGION_FLAG_LAST_REGION)
                break;
        }
    }
    memset(&h, 0, sizeof h);
    h.magic = BANKMIX_MAGIC, h.version = BANKMIX_VERSION, h.nprog = (uint16_t)n, h.lib_attr = sv->libAttr;
    h.sv_regions = sv->numWTRegions, h.sv_arts = sv->numArticulations, h.sv_waves = sv->numSamples;
    h.n_regions = (uint16_t)nr, h.n_arts = (uint16_t)na, h.n_waves = (uint16_t)nw;
    h.o_prog = A4(sizeof h);
    h.o_regions = A4(h.o_prog + n * sizeof(bankmix_prog_t));
    h.o_arts = A4(h.o_regions + nr * sizeof(S_WT_REGION));
    h.o_lens = A4(h.o_arts + na * sizeof(S_ARTICULATION));
    h.o_offs = A4(h.o_lens + nw * 4u);
    h.o_samples = A4(h.o_offs + (nw - sv->numSamples) * 4u);
    /* le partage : chaque echantillon dans la region s'il y tient encore, sinon dans la section application */
    rpos = apos = miss = 0;
    for (i = sv->numSamples; i < nw; i++) {
        uint32_t sz = A4(lens[i] + BANKMIX_WAVE_PAD);
        if (h.o_samples <= cap && rpos + sz <= cap - h.o_samples)
            offs[i - sv->numSamples] = rpos, rpos += sz;
        else if (apos + sz <= app_cap)
            offs[i - sv->numSamples] = BANKMIX_OFF_APP | apos, apos += sz;
        else
            miss += sz;
    }
    if (h.o_samples > cap)
        miss += h.o_samples - (uint32_t)cap;
    if (miss) {
        fprintf(stderr, "pack: %u octets de trop (region %zu, section application %zu)\n", miss, cap, app_cap);
        free(regs), free(arts), free(lens), free(offs), free(pos_of), free(samples);
        *excess = miss;
        return -2;
    }
    h.samples_len = rpos;
    h.len = h.o_samples + rpos;
    total = (long)h.len;
    memset(out, 0, h.len);
    if (apos)
        memset(app, 0, apos);
    for (i = sv->numSamples; i < nw; i++) {
        uint32_t o = offs[i - sv->numSamples];
        uint8_t *dst = (o & BANKMIX_OFF_APP) ? app + (o & ~BANKMIX_OFF_APP) : out + h.o_samples + o;
        memcpy(dst, samples + pos_of[i], lens[i] + BANKMIX_WAVE_PAD);
    }
    h.app_len = apos;
    h.app_crc = apos ? bankmix_crc32(app, apos) : 0u;
    memcpy(out + h.o_prog, pe, n * sizeof *pe);
    memcpy(out + h.o_regions, regs, nr * sizeof *regs);
    memcpy(out + h.o_arts, arts, na * sizeof *arts);
    memcpy(out + h.o_lens, lens, nw * 4u);
    memcpy(out + h.o_offs, offs, (nw - sv->numSamples) * 4u);
    memcpy(out, &h, sizeof h);
    h.crc = bankmix_crc32(out + 12, h.len - 12u);
    memcpy(out, &h, sizeof h);
    *app_len = apos;
    free(regs), free(arts), free(lens), free(offs), free(pos_of), free(samples);
    return total;
}

#ifndef BANKMIX_PACK_NO_MAIN
/* les sources : bankmix_src0.. (make_region.sh compile chaque banque source sous ce nom) */
#ifndef BANKMIX_NSRC
#define BANKMIX_NSRC 1
#endif
extern const S_EAS easlib_wt_200k_g;     /* Sonivox (wt_200k_G.c) */
extern const S_EAS bankmix_src0;
#if BANKMIX_NSRC > 1
extern const S_EAS bankmix_src1;
#endif
#if BANKMIX_NSRC > 2
extern const S_EAS bankmix_src2;
#endif
#if BANKMIX_NSRC > 3
extern const S_EAS bankmix_src3;
#endif
int main(int argc, char **argv)
{
    static uint8_t out[1u << 20], app[1u << 20];
    static const S_EAS *const srcs[BANKMIX_PACK_SRC] = {&bankmix_src0,
#if BANKMIX_NSRC > 1
                                                        &bankmix_src1,
#endif
#if BANKMIX_NSRC > 2
                                                        &bankmix_src2,
#endif
#if BANKMIX_NSRC > 3
                                                        &bankmix_src3,
#endif
    };
    uint8_t progs[128], which[128];
    unsigned n = 0;
    size_t place = sizeof out, place_app = 0;
    uint32_t app_len = 0, excess = 0;
    long len;
    int i;
    FILE *f;
    char app_path[1024];
    if (argc < 3) {
        fprintf(stderr, "usage: pack SORTIE.bin [--place N] [--place-app N] [S:]GM...   (GM : numeros 1..128, "
                        "S : source 0..%d)\n", BANKMIX_NSRC - 1);
        return 2;
    }
    for (i = 2; i < argc && n < 128; i++) {
        const char *a = argv[i], *c;
        int gm, s = 0;
        if (!strcmp(a, "--place") && i + 1 < argc) {
            place = (size_t)strtoul(argv[++i], 0, 0);
            if (place > sizeof out)
                place = sizeof out;
            continue;
        }
        if (!strcmp(a, "--place-app") && i + 1 < argc) {
            place_app = (size_t)strtoul(argv[++i], 0, 0);
            if (place_app > sizeof app)
                place_app = sizeof app;
            continue;
        }
        c = strchr(a, ':');
        if (c)
            s = atoi(a), a = c + 1;
        gm = atoi(a);
        if (gm < 1 || gm > 128 || s < 0 || s >= BANKMIX_NSRC) {
            fprintf(stderr, "pack: %s n'est pas un numero GM 1..128 (ou une source 0..%d)\n", argv[i],
                    BANKMIX_NSRC - 1);
            return 2;
        }
        which[n] = (uint8_t)s;
        progs[n++] = (uint8_t)(gm - 1);
    }
    len = bankmix_pack(&easlib_wt_200k_g, srcs, which, progs, n, out, place, app, place_app, &app_len, &excess);
    if (len == -2) {
        printf("excedent %u\n", excess);
        return 3;
    }
    if (len < 0)
        return 1;
    f = fopen(argv[1], "wb");
    if (!f || fwrite(out, 1, (size_t)len, f) != (size_t)len || fclose(f))
        return 1;
    /* la section application a cote : SORTIE.bin -> SORTIE-app.bin (vide si elle ne sert pas) */
    snprintf(app_path, sizeof app_path, "%s", argv[1]);
    {
        size_t l = strlen(app_path);
        if (l > 4 && !strcmp(app_path + l - 4, ".bin"))
            app_path[l - 4] = 0;
        strncat(app_path, "-app.bin", sizeof app_path - strlen(app_path) - 1);
    }
    f = fopen(app_path, "wb");
    if (!f || fwrite(app, 1, app_len, f) != app_len || fclose(f))
        return 1;
    printf("%s : %ld octets, %s : %u octets, %u programmes\n", argv[1], len, app_path, app_len, n);
    return 0;
}
#endif
