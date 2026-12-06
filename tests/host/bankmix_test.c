/* SPDX-License-Identifier: GPL-3.0-only */
/* La banque d'appoint (app/dsp/bankmix.c) : repli sur Sonivox seule sans region, ou une region au mauvais magique,
 * dechiree (CRC), tronquee, faite pour une autre banque Sonivox ou d'une version 1 ; une region valide ne redirige que
 * ses programmes (le 80, programme MIDI du 81 Square Lead) : le programme 0 et la batterie, sur le canal 10 meme apres
 * un Program Change 80, rendent les memes echantillons qu'avec Sonivox seule. Version 2 : une partie des echantillons
 * dans la section de la zone application (bankmix_app), liee a la region par sa longueur et son CRC ; section absente,
 * differente ou trop courte : repli ; le partage entre les deux sections ne change pas le son. Le packer prend des
 * programmes dans plusieurs banques sources et dit ce qui manque quand rien ne tient. Rendus par le vrai chemin (gm.c,
 * EAS), chacun dans un processus fils (le pool d'EAS ne se libere pas). Enfin la region du depot (app/res/bankmix.bin
 * et sa section app/res/bankmix-app.bin) est valide.
 *   bankmix_test [REGION.bin APP.bin] */
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <sys/wait.h>
#include "eas_options.h"
#include "eas_sndlib.h"
#include "bankmix.h"
#include "gm.h"

long bankmix_pack(const S_EAS *sv, const S_EAS *const *src, const uint8_t *which, const uint8_t *progs, unsigned n,
                  uint8_t *out, size_t cap, uint8_t *app, size_t app_cap, uint32_t *app_len, uint32_t *excess);
extern const S_EAS easlib_wt_200k_g;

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

/* ------------------------------------------------- une banque source minimale : le programme 80, deux regions --- */
#define SQ 64                                     /* une periode de carre, bouclee */
static EAS_SAMPLE src_samples[2 * SQ + 2 + 20];
static const S_ARTICULATION src_arts[1] = {{{32767, 0, 32767, 2000}, {32767, 0, 0, 2000}, 0, 0, 0, 0, 0, 0x7FFF, 0, 0,
                                            0}};
static const S_WT_REGION src_regions[2] = {
    {{REGION_FLAG_IS_LOOPED, 0, 59}, 1200, 20000, 1, SQ + 1, 0, 0},
    {{REGION_FLAG_IS_LOOPED | REGION_FLAG_LAST_REGION, 60, 127}, 0, 20000, 1, SQ + 1, 1, 0}};
static EAS_U32 src_lens[2] = {SQ + 2, SQ + 2};
static EAS_U32 src_offs[2] = {0, SQ + 2};
static S_BANK src_bank[1], src_bank2[1];
static const S_PROGRAM src_progs[1] = {{0x780000u, 0}};
static const S_EAS src_lib = {_EAS_LIBRARY_VERSION, 0x00100000u | 0x5622u, src_bank, src_progs, src_regions, src_arts,
                               src_lens, src_offs, src_samples, 0, 1, 1, 2, 1, 2, 0};   /* (8 bits, 22 050 Hz) */
/* une seconde source : les memes donnees, au programme 81 */
static const S_EAS src_lib2 = {_EAS_LIBRARY_VERSION, 0x00100000u | 0x5622u, src_bank2, src_progs, src_regions, src_arts,
                                src_lens, src_offs, src_samples, 0, 1, 1, 2, 1, 2, 0};
static const S_EAS *const SRC1[1] = {&src_lib};

static void make_src(void)
{
    int w, i;
    for (w = 0; w < 2; w++)
        for (i = 0; i < SQ + 2; i++)    /* gardes : d[0] = d[SQ], d[SQ+1] = d[1] (periodique) */
            src_samples[w * (SQ + 2) + i] = (EAS_SAMPLE)(((i + SQ - 1) % SQ) < SQ / 2 ? 100 : -100);
    src_bank[0].locale = BANKMIX_MELODIC;
    for (i = 0; i < 128; i++)
        src_bank[0].regionIndex[i] = INVALID_REGION_INDEX;
    src_bank[0].regionIndex[80] = 0;
    src_bank2[0] = src_bank[0];
    src_bank2[0].regionIndex[80] = INVALID_REGION_INDEX;
    src_bank2[0].regionIndex[81] = 0;
}

static uint32_t region_w[(1u << 18) / 4];         /* (alignee sur 4, comme la charge en flash) */
#define REGION ((uint8_t *)region_w)
static uint32_t region_len;
static uint32_t app_w[(1u << 16) / 4];
#define APP ((uint8_t *)app_w)
static uint32_t app_len;

/* le 80 seul ; place : octets de la region (0 : sans limite), le reste des echantillons dans la section application */
static void pack80_in(size_t place)
{
    static const uint8_t p80[1] = {80};
    uint32_t excess = 0;
    long n = bankmix_pack(&easlib_wt_200k_g, SRC1, 0, p80, 1, REGION, place ? place : sizeof region_w, APP,
                          sizeof app_w, &app_len, &excess);
    region_len = n > 0 ? (uint32_t)n : 0u;
}
static void pack80(void) { pack80_in(0); }

static void reseal(void)                          /* le CRC refait apres une retouche (une region "bien formee") */
{
    bankmix_hdr_t h;
    memcpy(&h, REGION, sizeof h);
    h.crc = bankmix_crc32(REGION + 12, h.len - 12u);
    memcpy(REGION, &h, sizeof h);
}

/* ------------------------------------------------------------ rendu dans un processus fils --- */
#define BLK 256u
#define NBLK 120u                                 /* ~0,7 s */
static int32_t snd[NBLK * 2 * BLK];

/* le rendu d'une note (canal ch, programme prog) avec la region res (ou aucune) : 0 = rendu dans snd ; *rc :
 * ce que bankmix_init a rendu */
static int render2(const uint8_t *res, uint32_t len, const uint8_t *app, uint32_t alen, uint32_t ch, uint32_t prog,
                   uint32_t note, int *rc)
{
    int fd[2];
    pid_t pid;
    size_t got = 0;
    if (pipe(fd))
        return -1;
    pid = fork();
    if (pid == 0) {
        int r = bankmix_init(res, len, app, alen);
        uint32_t b;
        close(fd[0]);
        if (gm_init() != 0)
            _exit(3);
        if (bankmix_reason() == BANKMIX_E_ENGINE)
            r = BANKMIX_E_ENGINE;
        gm_midi(0xC0u | ch, prog, 0);
        gm_midi(0x90u | ch, note, 110);
        for (b = 0; b < NBLK; b++) {
            if (b == NBLK * 2u / 3u)
                gm_midi(0x80u | ch, note, 0);
            gm_render(snd + b * 2u * BLK, BLK, 4096);
        }
        if (write(fd[1], &r, sizeof r) != (ssize_t)sizeof r || write(fd[1], snd, sizeof snd) != (ssize_t)sizeof snd)
            _exit(4);
        _exit(0);
    }
    close(fd[1]);
    {
        ssize_t k = read(fd[0], rc, sizeof *rc);
        if (k != (ssize_t)sizeof *rc)
            got = (size_t)-1;
    }
    while (got != (size_t)-1 && got < sizeof snd) {
        ssize_t k = read(fd[0], (uint8_t *)snd + got, sizeof snd - got);
        if (k <= 0)
            break;
        got += (size_t)k;
    }
    close(fd[0]);
    {
        int st;
        waitpid(pid, &st, 0);
        if (!WIFEXITED(st) || WEXITSTATUS(st) != 0 || got != sizeof snd)
            return -1;
    }
    return 0;
}

static int render(const uint8_t *res, uint32_t len, uint32_t ch, uint32_t prog, uint32_t note, int *rc)
{
    return render2(res, len, APP, app_len, ch, prog, note, rc);
}

static int32_t ref[NBLK * 2 * BLK];
static double energy(const int32_t *x)
{
    double e = 0;
    uint32_t i;
    for (i = 0; i < NBLK * 2 * BLK; i++)
        e += (double)x[i] * x[i];
    return e;
}

/* ------------------------------------------------------------------------------------ tests --- */
static void test_res_null_falls_back(void)
{
    CHECK(bankmix_init(0, 0, 0, 0) == BANKMIX_E_NONE, "sans region : %d", bankmix_reason());
    CHECK(!bankmix_active() && bankmix_count() == 0 && !bankmix_lib(), "repli attendu");
}

static void test_pack_valid(void)
{
    pack80();
    CHECK(region_len > sizeof(bankmix_hdr_t), "bankmix_pack : %u octets", region_len);
    CHECK(bankmix_init(REGION, region_len, APP, app_len) == 0, "region valide refusee : %d", bankmix_reason());
    CHECK(bankmix_active() && bankmix_count() == 1, "actif %d, %u programmes", bankmix_active(), bankmix_count());
    /* la charge de fm1-base est plus longue que la banque (arrondie) : accepte */
    CHECK(bankmix_init(REGION, region_len + 100u, APP, app_len) == 0, "charge plus longue : %d", bankmix_reason());
}

static void test_res_bad_magic_falls_back(void)
{
    pack80();
    REGION[0] ^= 0x01u;
    reseal();
    CHECK(bankmix_init(REGION, region_len, APP, app_len) == BANKMIX_E_MAGIC, "magique faux : %d", bankmix_reason());
    CHECK(!bankmix_active() && bankmix_count() == 0 && !bankmix_lib(), "repli attendu");
}

static void test_res_bad_crc_falls_back(void)
{
    pack80();
    REGION[region_len - 8u] ^= 0x40u;             /* un octet d'echantillon : region dechiree */
    CHECK(bankmix_init(REGION, region_len, APP, app_len) == BANKMIX_E_CRC, "CRC faux : %d", bankmix_reason());
    CHECK(!bankmix_active() && !bankmix_lib(), "repli attendu");
}

static void test_res_invalid_falls_back(void)
{
    bankmix_hdr_t h;
    pack80();
    CHECK(bankmix_init(REGION, region_len - 1u, APP, app_len) == BANKMIX_E_LEN, "tronquee : %d", bankmix_reason());
    CHECK(bankmix_init(REGION, 10, APP, app_len) == BANKMIX_E_LEN, "minuscule : %d", bankmix_reason());
    /* une autre banque Sonivox : une region de la copie differente (CRC refait) */
    pack80();
    memcpy(&h, REGION, sizeof h);
    REGION[h.o_regions + 5u * sizeof(S_WT_REGION) + 4u] ^= 1u;
    reseal();
    CHECK(bankmix_init(REGION, region_len, APP, app_len) == BANKMIX_E_BUILD, "copie Sonivox differente : %d", bankmix_reason());
    pack80();
    memcpy(&h, REGION, sizeof h);
    h.sv_waves = (uint16_t)(h.sv_waves - 1u);
    memcpy(REGION, &h, sizeof h);
    reseal();
    CHECK(bankmix_init(REGION, region_len, APP, app_len) == BANKMIX_E_BUILD, "comptes Sonivox differents : %d", bankmix_reason());
    /* une region de remplacement vers un echantillon qui n'existe pas */
    pack80();
    memcpy(&h, REGION, sizeof h);
    {
        S_WT_REGION r;
        memcpy(&r, REGION + h.o_regions + h.sv_regions * sizeof r, sizeof r);
        r.waveIndex = h.n_waves;
        memcpy(REGION + h.o_regions + h.sv_regions * sizeof r, &r, sizeof r);
    }
    reseal();
    CHECK(bankmix_init(REGION, region_len, APP, app_len) == BANKMIX_E_REGION, "echantillon hors limites : %d", bankmix_reason());
    /* une longueur d'echantillon enorme (longueur + garde deborderait sur 32 bits), puis nulle */
    {
        static const uint32_t bad[2] = {0xFFFFFFFFu, 0u};
        int k;
        for (k = 0; k < 2; k++) {
            pack80();
            memcpy(&h, REGION, sizeof h);
            memcpy(REGION + h.o_lens + h.sv_waves * 4u, &bad[k], 4);
            reseal();
            CHECK(bankmix_init(REGION, region_len, APP, app_len) == BANKMIX_E_REGION, "longueur %#x : %d", bad[k], bankmix_reason());
            CHECK(!bankmix_active() && !bankmix_lib() && bankmix_count() == 0, "longueur %#x : repli attendu", bad[k]);
        }
    }
    /* un programme hors banque */
    pack80();
    memcpy(&h, REGION, sizeof h);
    REGION[h.o_prog] = 200u;
    reseal();
    CHECK(bankmix_init(REGION, region_len, APP, app_len) == BANKMIX_E_PROG, "programme 200 : %d", bankmix_reason());
    CHECK(!bankmix_active() && !bankmix_lib(), "repli attendu");
}

static void test_res_valid_redirects_only_listed_programs(void)
{
    const S_EAS *lib;
    int rc = 1, i, same = 1;
    pack80();
    CHECK(bankmix_init(REGION, region_len, APP, app_len) == 0, "region valide refusee : %d", bankmix_reason());
    lib = (const S_EAS *)bankmix_lib();
    CHECK(lib != 0, "pas de banque fusionnee");
    if (!lib)
        return;
    for (i = 0; i < 128; i++)
        if (i != 80 && lib->pBanks[0].regionIndex[i] != easlib_wt_200k_g.pBanks[0].regionIndex[i])
            same = 0;
    CHECK(same, "un programme non liste redirige");
    CHECK(lib->pBanks[0].regionIndex[80] == easlib_wt_200k_g.numWTRegions, "programme 80 vers la region %u",
          lib->pBanks[0].regionIndex[80]);
    CHECK(lib->pPrograms == easlib_wt_200k_g.pPrograms, "la batterie n'est plus celle de Sonivox");
    /* au rendu : le 80 change, le 0 et la batterie non, a l'echantillon pres */
    CHECK(render(0, 0, 0, 80, 72, &rc) == 0 && rc == BANKMIX_E_NONE, "rendu Sonivox du 80 (%d)", rc);
    memcpy(ref, snd, sizeof ref);
    CHECK(render(REGION, region_len, 0, 80, 72, &rc) == 0 && rc == 0, "rendu du 80 avec la region (%d)", rc);
    CHECK(energy(snd) > 0 && memcmp(ref, snd, sizeof ref) != 0, "le 80 sonne comme Sonivox (energie %g)", energy(snd));
    CHECK(render(REGION, region_len, 0, 80, 40, &rc) == 0 && energy(snd) > 0, "le 80 grave (autre region) muet");
    CHECK(render(0, 0, 0, 0, 60, &rc) == 0, "rendu Sonivox du 0");
    memcpy(ref, snd, sizeof ref);
    CHECK(render(REGION, region_len, 0, 0, 60, &rc) == 0 && rc == 0, "rendu du 0 avec la region");
    CHECK(energy(ref) > 0 && memcmp(ref, snd, sizeof ref) == 0, "le programme 0 a change");
    CHECK(render(0, 0, 9, 0, 38, &rc) == 0, "rendu Sonivox de la caisse claire");
    memcpy(ref, snd, sizeof ref);
    CHECK(render(REGION, region_len, 9, 0, 38, &rc) == 0 && rc == 0, "rendu de la caisse claire avec la region");
    CHECK(energy(ref) > 0 && memcmp(ref, snd, sizeof ref) == 0, "la batterie a change");
}

static void test_drum_channel_untouched(void)
{
    int rc = 1;
    pack80();
    /* un Program Change 80 sur le canal 10 : le kit reste celui de Sonivox (pPrograms, pas la banque melodique) */
    CHECK(render(0, 0, 9, 80, 42, &rc) == 0, "rendu Sonivox du charleston");
    memcpy(ref, snd, sizeof ref);
    CHECK(render(REGION, region_len, 9, 80, 42, &rc) == 0 && rc == 0, "rendu du charleston avec la region (%d)", rc);
    CHECK(energy(ref) > 0 && memcmp(ref, snd, sizeof ref) == 0, "canal 10, programme 80 : la batterie a change");
}

/* ------------------------------------------------ version 2 : la section de la zone application --- */
static void test_version1_refused(void)
{
    bankmix_hdr_t h;
    pack80();
    memcpy(&h, REGION, sizeof h);
    CHECK(h.version == 2u && sizeof h == 68u, "version %u, en-tete %u o", h.version, (unsigned)sizeof h);
    h.version = 1u;
    memcpy(REGION, &h, sizeof h);
    reseal();
    CHECK(bankmix_init(REGION, region_len, APP, app_len) == BANKMIX_E_VERSION, "version 1 : %d", bankmix_reason());
    CHECK(!bankmix_active() && !bankmix_lib(), "repli attendu");
}

/* la region juste assez grande pour ses tables : tous les echantillons du 80 vont dans la section application */
static uint32_t pack80_app_only(void)
{
    bankmix_hdr_t h;
    pack80();
    memcpy(&h, REGION, sizeof h);
    pack80_in(h.o_samples);
    memcpy(&h, REGION, sizeof h);
    return h.o_samples;
}

static void test_pack_splits_into_app_section(void)
{
    bankmix_hdr_t h;
    uint32_t rel, tables = pack80_app_only();
    CHECK(region_len == tables, "region %u o, tables %u o : des echantillons y sont restes", region_len, tables);
    memcpy(&h, REGION, sizeof h);
    CHECK(h.samples_len == 0 && h.app_len == app_len && app_len >= 2u * (SQ + 2u), "region %u o d'echantillons, "
          "section %u o (en-tete %u)", h.samples_len, app_len, h.app_len);
    CHECK(h.app_crc == bankmix_crc32(APP, app_len), "CRC de la section");
    memcpy(&rel, REGION + h.o_offs, 4);
    CHECK(rel & BANKMIX_OFF_APP, "decalage %#x sans le drapeau de la section application", rel);
    CHECK(bankmix_init(REGION, region_len, APP, app_len) == 0, "region v2 refusee : %d", bankmix_reason());
    CHECK(bankmix_active() && bankmix_count() == 1, "actif %d", bankmix_active());
    /* sans section application (une region de taille ordinaire) : app_len 0, aucune section exigee */
    pack80();
    memcpy(&h, REGION, sizeof h);
    CHECK(app_len == 0 && h.app_len == 0, "section %u o pour une region assez grande", app_len);
    CHECK(bankmix_init(REGION, region_len, 0, 0) == 0, "region seule refusee : %d", bankmix_reason());
}

static void test_app_section_missing_or_other_falls_back(void)
{
    pack80_app_only();
    CHECK(bankmix_init(REGION, region_len, 0, 0) == BANKMIX_E_APP, "sans section : %d", bankmix_reason());
    CHECK(!bankmix_active() && !bankmix_lib() && bankmix_count() == 0, "repli attendu");
    CHECK(bankmix_init(REGION, region_len, APP, app_len - 1u) == BANKMIX_E_APP, "section courte : %d", bankmix_reason());
    APP[3] ^= 0x10u;                              /* une autre construction : la section ne correspond plus */
    CHECK(bankmix_init(REGION, region_len, APP, app_len) == BANKMIX_E_APP, "section differente : %d", bankmix_reason());
    CHECK(!bankmix_active() && !bankmix_lib(), "repli attendu");
    APP[3] ^= 0x10u;
    /* plus longue que ce que la region attend : acceptee (le firmware peut l'arrondir) */
    CHECK(bankmix_init(REGION, region_len, APP, app_len + 4u) == 0, "section plus longue : %d", bankmix_reason());
}

static void test_app_offset_out_of_range(void)
{
    bankmix_hdr_t h;
    uint32_t rel;
    pack80_app_only();
    memcpy(&h, REGION, sizeof h);
    rel = BANKMIX_OFF_APP | h.app_len;            /* au-dela de la section */
    memcpy(REGION + h.o_offs, &rel, 4);
    reseal();
    CHECK(bankmix_init(REGION, region_len, APP, app_len) == BANKMIX_E_REGION, "hors section : %d", bankmix_reason());
    /* le drapeau dans une region sans section application */
    pack80();
    memcpy(&h, REGION, sizeof h);
    rel = BANKMIX_OFF_APP;
    memcpy(REGION + h.o_offs, &rel, 4);
    reseal();
    CHECK(bankmix_init(REGION, region_len, APP, sizeof app_w) == BANKMIX_E_REGION, "drapeau sans section : %d",
          bankmix_reason());
}

static void test_split_sounds_the_same(void)
{
    int rc = 1;
    static int32_t both[NBLK * 2 * BLK];
    pack80();
    CHECK(render2(REGION, region_len, 0, 0, 0, 80, 72, &rc) == 0 && rc == 0, "rendu, region seule (%d)", rc);
    memcpy(both, snd, sizeof both);
    pack80_app_only();
    CHECK(render2(REGION, region_len, APP, app_len, 0, 80, 72, &rc) == 0 && rc == 0, "rendu, section application (%d)",
          rc);
    CHECK(energy(both) > 0 && memcmp(both, snd, sizeof both) == 0, "le partage change le son");
}

static void test_pack_two_sources(void)
{
    static const S_EAS *const two[2] = {&src_lib, &src_lib2};
    static const uint8_t progs[2] = {80, 81}, which[2] = {0, 1};
    const S_EAS *lib;
    bankmix_hdr_t h;
    uint32_t excess = 0;
    long n = bankmix_pack(&easlib_wt_200k_g, two, which, progs, 2, REGION, sizeof region_w, APP, sizeof app_w,
                          &app_len, &excess);
    region_len = n > 0 ? (uint32_t)n : 0u;
    CHECK(n > 0, "deux sources : %ld", n);
    memcpy(&h, REGION, sizeof h);
    CHECK(h.nprog == 2 && h.n_waves == h.sv_waves + 4u, "%u programmes, %u echantillons", h.nprog, h.n_waves);
    CHECK(bankmix_init(REGION, region_len, APP, app_len) == 0, "refusee : %d", bankmix_reason());
    lib = (const S_EAS *)bankmix_lib();
    CHECK(lib && lib->pBanks[0].regionIndex[80] == h.sv_regions && lib->pBanks[0].regionIndex[81] == h.sv_regions + 2u,
          "programmes 80 et 81 mal rediriges");
    /* un programme absent de sa source */
    {
        static const uint8_t bad[1] = {1};
        CHECK(bankmix_pack(&easlib_wt_200k_g, two, bad, progs, 1, REGION, sizeof region_w, APP, sizeof app_w, &app_len,
                           &excess) == -1, "le 80 pris dans la source qui ne l'a pas");
    }
}

static void test_pack_reports_excess(void)
{
    static const uint8_t p80[1] = {80};
    bankmix_hdr_t h;
    uint32_t excess = 0, tables = pack80_app_only();
    long n = bankmix_pack(&easlib_wt_200k_g, SRC1, 0, p80, 1, REGION, tables, APP, SQ + 2u + 8u, &app_len, &excess);
    CHECK(n == -2, "trop petit : %ld", n);
    /* un echantillon (66 + 4 o de garde, aligne : 72) tient dans la section, l'autre manque */
    CHECK(excess == 72u, "manque %u o", excess);
    n = bankmix_pack(&easlib_wt_200k_g, SRC1, 0, p80, 1, REGION, tables - 4u, APP, sizeof app_w, &app_len, &excess);
    CHECK(n == -2 && excess > 0, "tables plus grandes que la region : %ld, %u", n, excess);
    (void)h;
}

static void test_repo_region_valid(const char *path, const char *app_path)
{
    static uint8_t buf[1u << 20] __attribute__((aligned(4)));
    static uint8_t app[1u << 18] __attribute__((aligned(4)));
    FILE *f = fopen(path, "rb");
    size_t n = f ? fread(buf, 1, sizeof buf, f) : 0, an;
    CHECK(f != 0 && n > 0, "%s illisible", path);
    if (f)
        fclose(f);
    f = fopen(app_path, "rb");
    an = f ? fread(app, 1, sizeof app, f) : 0;
    CHECK(f != 0, "%s illisible", app_path);
    if (f)
        fclose(f);
    CHECK(bankmix_init(buf, (uint32_t)n, app, (uint32_t)an) == 0, "%s refusee : %d", path, bankmix_reason());
    CHECK(bankmix_count() >= 1, "%s : %u programmes", path, bankmix_count());
}

int main(int argc, char **argv)
{
    make_src();
    test_res_null_falls_back();
    test_pack_valid();
    test_res_bad_magic_falls_back();
    test_res_bad_crc_falls_back();
    test_res_invalid_falls_back();
    test_res_valid_redirects_only_listed_programs();
    test_drum_channel_untouched();
    test_version1_refused();
    test_pack_splits_into_app_section();
    test_app_section_missing_or_other_falls_back();
    test_app_offset_out_of_range();
    test_split_sounds_the_same();
    test_pack_two_sources();
    test_pack_reports_excess();
    if (argc > 2)
        test_repo_region_valid(argv[1], argv[2]);
    printf("bankmix: %d/%d checks ok\n", checks - fails, checks);
    return fails ? 1 : 0;
}
