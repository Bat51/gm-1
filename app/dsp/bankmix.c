/* SPDX-License-Identifier: GPL-3.0-only */
/* La banque d'appoint : validation de la region, banque fusionnee (bankmix.h, docs/notes/phase4-faisabilite.md) */
#include <string.h>
#include "eas_options.h"
#include "eas_sndlib.h"
#include "bankmix.h"

extern const S_EAS easlib_wt_200k_g;     /* la banque Sonivox du firmware (wt_200k_G.c) */

_Static_assert(sizeof(bankmix_hdr_t) == 68, "l'en-tete de la region");
_Static_assert(sizeof(bankmix_prog_t) == 4, "une entree de programme");
_Static_assert(sizeof(S_WT_REGION) == 20 && sizeof(S_ARTICULATION) == 32, "les structures EAS lues en place");

static S_EAS lib;                        /* (ses membres sont const : rempli par memcpy) */
static S_BANK bank;                      /* la banque melodique, redirigee */
static EAS_U32 offs[BANKMIX_MAX_WAVES];  /* les decalages d'echantillons depuis lib.pSamples */
static uint8_t active;
static uint32_t count;
static int reason = BANKMIX_E_NONE;

uint32_t bankmix_crc32(const void *p, uint32_t n)
{
    static const uint32_t t[16] = {0x00000000u, 0x1DB71064u, 0x3B6E20C8u, 0x26D930ACu, 0x76DC4190u, 0x6B6B51F4u,
                                   0x4DB26158u, 0x5005713Cu, 0xEDB88320u, 0xF00F9344u, 0xD6D6A3E8u, 0xCB61B38Cu,
                                   0x9B64C2B0u, 0x86D3D2D4u, 0xA00AE278u, 0xBDBDF21Cu};
    const uint8_t *b = (const uint8_t *)p;
    uint32_t c = 0xFFFFFFFFu;
    while (n--) {
        c ^= *b++;
        c = (c >> 4) ^ t[c & 15u];
        c = (c >> 4) ^ t[c & 15u];
    }
    return ~c;
}

static int fail(int r)
{
    active = 0, count = 0, reason = r;
    return r;
}

/* une section de n octets a off, alignee sur a, dans les len octets de la banque */
static int in(uint32_t off, uint32_t n, uint32_t a, uint32_t len)
{
    return !(off & (a - 1u)) && off <= len && n <= len - off;
}

int bankmix_init(const uint8_t *res, uint32_t len, const uint8_t *app, uint32_t app_len)
{
    const S_EAS *sv = &easlib_wt_200k_g;
    const S_WT_REGION *rg;
    const EAS_U32 *lens, *rel;
    const bankmix_prog_t *pr;
    const uint8_t *smp;
    bankmix_hdr_t h;
    uintptr_t base, a_sv, a_res, a_app;
    uint32_t i, sv_end = 0;

    if (!res)
        return fail(BANKMIX_E_NONE);
    if (len < sizeof h)
        return fail(BANKMIX_E_LEN);
    memcpy(&h, res, sizeof h);
    if (h.magic != BANKMIX_MAGIC)
        return fail(BANKMIX_E_MAGIC);
    if (h.version != BANKMIX_VERSION)
        return fail(BANKMIX_E_VERSION);
    if (h.len < sizeof h || h.len > len)
        return fail(BANKMIX_E_LEN);
    if (bankmix_crc32(res + 12, h.len - 12u) != h.crc)
        return fail(BANKMIX_E_CRC);
    /* faite pour cette banque Sonivox ? */
    if (h.lib_attr != sv->libAttr || h.sv_regions != sv->numWTRegions || h.sv_arts != sv->numArticulations ||
        h.sv_waves != sv->numSamples || h.n_regions < h.sv_regions || h.n_arts < h.sv_arts || h.n_waves < h.sv_waves)
        return fail(BANKMIX_E_BUILD);
    if (((uintptr_t)res & 3u) || h.n_waves > BANKMIX_MAX_WAVES || h.n_regions > REGION_INDEX_MASK ||
        !in(h.o_prog, h.nprog * (uint32_t)sizeof *pr, 4u, h.len) ||
        !in(h.o_regions, h.n_regions * (uint32_t)sizeof *rg, 4u, h.len) ||
        !in(h.o_arts, h.n_arts * (uint32_t)sizeof(S_ARTICULATION), 4u, h.len) ||
        !in(h.o_lens, h.n_waves * 4u, 4u, h.len) || !in(h.o_offs, (h.n_waves - h.sv_waves) * 4u, 4u, h.len) ||
        !in(h.o_samples, h.samples_len, 4u, h.len))
        return fail(BANKMIX_E_LAYOUT);
    /* la section application de cette construction : longueur et CRC attendus par la region */
    if (h.app_len && (!app || ((uintptr_t)app & 3u) || app_len < h.app_len || bankmix_crc32(app, h.app_len) != h.app_crc))
        return fail(BANKMIX_E_APP);
    rg = (const S_WT_REGION *)(res + h.o_regions);
    lens = (const EAS_U32 *)(res + h.o_lens);
    rel = (const EAS_U32 *)(res + h.o_offs);
    pr = (const bankmix_prog_t *)(res + h.o_prog);
    smp = res + h.o_samples;
    /* la copie de Sonivox, octet par octet : les 102 autres programmes et la batterie jouent ce qu'ils jouaient */
    if (memcmp(rg, sv->pWTRegions, h.sv_regions * sizeof *rg) ||
        memcmp(res + h.o_arts, sv->pArticulations, h.sv_arts * sizeof(S_ARTICULATION)) ||
        memcmp(lens, sv->pSampleLen, h.sv_waves * 4u))
        return fail(BANKMIX_E_BUILD);
    /* les remplacants : echantillons dans leur section, regions vers des articulations et des echantillons existants */
    for (i = h.sv_waves; i < h.n_waves; i++) {
        uint32_t o = rel[i - h.sv_waves], end = h.samples_len;
        if (o & BANKMIX_OFF_APP)
            o &= ~BANKMIX_OFF_APP, end = h.app_len;
        /* (sans debordement : longueur + garde dans ce qui reste apres o ; une longueur nulle mettrait la fin d'un
         * echantillon non boucle avant son debut, eas_wtsynth.c WT_StartVoice) */
        if (o > end || end - o < BANKMIX_WAVE_PAD || lens[i] == 0u || lens[i] > end - o - BANKMIX_WAVE_PAD ||
            (o & (sizeof(EAS_SAMPLE) - 1u)))
            return fail(BANKMIX_E_REGION);
    }
    for (i = h.sv_regions; i < h.n_regions; i++) {
        const S_WT_REGION *r = &rg[i];
        uint32_t n;
        if (r->artIndex >= h.n_arts || r->region.rangeLow > r->region.rangeHigh || r->region.rangeHigh > 127u)
            return fail(BANKMIX_E_REGION);
        if (r->region.keyGroupAndFlags & REGION_FLAG_USE_WAVE_GENERATOR)
            continue;
        if (r->waveIndex >= h.n_waves)
            return fail(BANKMIX_E_REGION);
        n = lens[r->waveIndex] / (uint32_t)sizeof(EAS_SAMPLE);
        if ((r->region.keyGroupAndFlags & REGION_FLAG_IS_LOOPED) &&
            (r->loopStart < 1u || r->loopStart >= r->loopEnd || r->loopEnd > n))
            return fail(BANKMIX_E_REGION);
    }
    /* les programmes : melodiques, une fois chacun, vers une suite de regions qui se termine */
    for (i = 0; i < h.nprog; i++) {
        uint32_t r = pr[i].region, j;
        if (pr[i].program > 127u || r >= h.n_regions)
            return fail(BANKMIX_E_PROG);
        for (j = 0; j < i; j++)
            if (pr[j].program == pr[i].program)
                return fail(BANKMIX_E_PROG);
        while (r < h.n_regions && !(rg[r].region.keyGroupAndFlags & REGION_FLAG_LAST_REGION))
            r++;
        if (r >= h.n_regions)
            return fail(BANKMIX_E_PROG);
    }
    /* les decalages : EAS lit pSamples + decalage (U32, en octets) ; la base est la plus basse des trois adresses
     * (Sonivox, region, section application si elle sert) */
    a_sv = (uintptr_t)sv->pSamples, a_res = (uintptr_t)smp, a_app = h.app_len ? (uintptr_t)app : a_res;
    base = a_sv < a_res ? a_sv : a_res;
    if (a_app < base)
        base = a_app;
    for (i = 0; i < h.sv_waves; i++)
        if (sv->pSampleOffsets[i] + sv->pSampleLen[i] > sv_end)
            sv_end = sv->pSampleOffsets[i] + sv->pSampleLen[i];
    if ((uint64_t)(a_sv - base) + sv_end > 0xFFFFFFFFu || (uint64_t)(a_res - base) + h.samples_len > 0xFFFFFFFFu ||
        (uint64_t)(a_app - base) + h.app_len > 0xFFFFFFFFu ||
        ((a_sv - base) | (a_res - base) | (a_app - base)) & (sizeof(EAS_SAMPLE) - 1u))
        return fail(BANKMIX_E_ADDR);
    for (i = 0; i < h.sv_waves; i++)
        offs[i] = sv->pSampleOffsets[i] + (EAS_U32)(a_sv - base);
    for (; i < h.n_waves; i++) {
        uint32_t o = rel[i - h.sv_waves];
        offs[i] = (o & BANKMIX_OFF_APP) ? (o & ~BANKMIX_OFF_APP) + (EAS_U32)(a_app - base) : o + (EAS_U32)(a_res - base);
    }
    /* la banque melodique de Sonivox, et les seuls programmes listes rediriges */
    for (i = 0; i < sv->numBanks && sv->pBanks[i].locale != BANKMIX_MELODIC; i++)
        ;
    if (i >= sv->numBanks)
        return fail(BANKMIX_E_BUILD);
    memcpy(&bank, &sv->pBanks[i], sizeof bank);
    for (i = 0; i < h.nprog; i++)
        bank.regionIndex[pr[i].program] = pr[i].region;
    {
        S_EAS t = {sv->identifier, sv->libAttr, &bank, sv->pPrograms, rg,
                   (const S_ARTICULATION *)(res + h.o_arts), lens, offs, (const EAS_SAMPLE *)base, 0,
                   1, sv->numPrograms, h.n_regions, h.n_arts, h.n_waves, 0};
        memcpy(&lib, &t, sizeof lib);
    }
    active = 1, count = h.nprog, reason = 0;
    return 0;
}

int bankmix_active(void) { return active; }
uint32_t bankmix_count(void) { return count; }
int bankmix_reason(void) { return reason; }
const void *bankmix_lib(void) { return active ? &lib : 0; }
void bankmix_off(int r) { fail(r); }
