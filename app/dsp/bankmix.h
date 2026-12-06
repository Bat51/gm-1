/* SPDX-License-Identifier: GPL-3.0-only */
/* La banque d'appoint (phase 4) : des instruments de remplacement AJOUTES a la banque Sonivox, qui reste entiere dans
 * le firmware. Ils sont lus en place dans la region de ressources de fm1-base (plat_res : ce que le chargeur de mise a
 * jour ecrit avec le paquet). Au demarrage, une region valide redirige les programmes qu'elle liste vers ses
 * instruments ; sinon (absente, dechiree, d'une autre construction, refusee ici) rien ne change : le comportement de
 * la 0.4.1, a l'echantillon pres. Format et choix : docs/notes/phase4-faisabilite.md.
 *
 * Le moteur ne connait qu'une banque, aux index contigus (programme -> premiere region, region -> articulation et
 * echantillon) : la region porte donc une COPIE des tables Sonivox (regions, articulations, longueurs), verifiee
 * octet par octet contre celles du firmware, suivie des remplacants ; une banque fusionnee (S_EAS en RAM) pointe sur
 * ces tables en place. Seuls la table des programmes melodiques (258 o) et celle des decalages d'echantillons
 * (4 o par echantillon) sont en RAM : les decalages, relatifs a pSamples dans EAS, sont resolus ici (la region n'a
 * que des decalages, aucun pointeur absolu). La batterie (pPrograms) reste celle de Sonivox.
 *
 * Fil : bankmix_init une fois, avant gm_init et le premier rendu (app_init) ; ensuite lecture seule. La region n'est
 * jamais reecrite pendant que le firmware s'en sert : fm1-base ne l'ecrit que si elle n'est pas deja la bonne (res.c
 * res_rx), donc jamais quand bankmix est actif, et le chargeur l'ecrit hors de l'application.
 *
 * Version 2 : la region ne suffit pas aux 26 remplacants (~268 Ko) ; une seconde section d'echantillons est compilee
 * dans la zone application (bankmix_app, dsp/bankmix_app.c, generee depuis res/bankmix-app.bin). L'en-tete de la region
 * porte sa longueur et son CRC : une section absente, plus courte ou differente (autre construction) fait refuser la
 * banque d'appoint (BANKMIX_E_APP, Sonivox seule) ; sans region valide, la section ne sert a rien. Un decalage
 * d'echantillon de remplacant avec BANKMIX_OFF_APP est lu dans la section application, sinon dans la region. */
#pragma once
#include <stdint.h>

#define BANKMIX_MAGIC 0x4B424D47u        /* "GMBK" */
#define BANKMIX_VERSION 2u
#define BANKMIX_MAX_WAVES 512u           /* echantillons de la banque fusionnee (Sonivox : 150) : la table en RAM */
#define BANKMIX_WAVE_PAD 4u              /* octets lus apres la fin d'un echantillon (interpolation) : recopies */
#define BANKMIX_MELODIC 0x7900u          /* le locale de la banque melodique de Sonivox (la batterie : 0x780000) */
#define BANKMIX_OFF_APP 0x80000000u      /* un decalage d'echantillon (o_offs) dans la section application */

/* l'en-tete, au debut de la charge de la region (petit-boutiste, comme le FM-1 et l'hote) ; tous les o_* sont des
 * decalages depuis le debut de l'en-tete, alignes sur 4 */
typedef struct {
    uint32_t magic;                      /* BANKMIX_MAGIC */
    uint32_t len;                        /* octets de la banque d'appoint, en-tete compris (<= la charge) */
    uint32_t crc;                        /* CRC-32 (celui de zlib) des octets [12, len) */
    uint16_t version;                    /* BANKMIX_VERSION */
    uint16_t nprog;                      /* programmes rediriges (bankmix_prog_t a o_prog) */
    uint32_t lib_attr;                   /* libAttr de la banque Sonivox (profondeur, frequence) */
    uint16_t sv_regions, sv_arts, sv_waves;   /* la banque Sonivox recopiee en tete (377, 185, 150) */
    uint16_t n_regions, n_arts, n_waves;      /* les totaux, remplacants compris */
    uint32_t o_prog;                     /* bankmix_prog_t[nprog] */
    uint32_t o_regions;                  /* S_WT_REGION[n_regions] : Sonivox puis remplacants */
    uint32_t o_arts;                     /* S_ARTICULATION[n_arts] */
    uint32_t o_lens;                     /* EAS_U32[n_waves] : longueurs en octets */
    uint32_t o_offs;                     /* uint32_t[n_waves - sv_waves] : decalages des remplacants depuis o_samples,
                                          * ou (BANKMIX_OFF_APP) depuis le debut de la section application */
    uint32_t o_samples;                  /* les echantillons des remplacants qui sont dans la region */
    uint32_t samples_len;                /* leurs octets (BANKMIX_WAVE_PAD compris) */
    uint32_t app_len;                    /* octets de la section application attendue (0 : aucune) */
    uint32_t app_crc;                    /* son CRC-32 (zlib) */
} bankmix_hdr_t;

typedef struct {
    uint8_t program;                     /* programme MIDI 0..127 (numero GM - 1), banque melodique */
    uint8_t rsv;                         /* 0 */
    uint16_t region;                     /* sa premiere region dans la banque fusionnee */
} bankmix_prog_t;

/* les raisons d'un repli (bankmix_init < 0) */
enum {
    BANKMIX_E_NONE = -1,                 /* pas de region (plat_res 0) */
    BANKMIX_E_MAGIC = -2,
    BANKMIX_E_VERSION = -3,
    BANKMIX_E_LEN = -4,                  /* tronquee, ou plus longue que la charge */
    BANKMIX_E_CRC = -5,                  /* dechiree */
    BANKMIX_E_BUILD = -6,                /* faite pour une autre banque Sonivox (format, comptes, copie differente) */
    BANKMIX_E_LAYOUT = -7,               /* sections hors de la charge ou mal alignees */
    BANKMIX_E_REGION = -8,               /* une region, une articulation ou un echantillon hors limites */
    BANKMIX_E_PROG = -9,                 /* un programme invalide */
    BANKMIX_E_ADDR = -10,                /* adresses de la region et de la flash trop eloignees pour les decalages EAS */
    BANKMIX_E_ENGINE = -11,              /* EAS a refuse la banque fusionnee (gm_init) */
    BANKMIX_E_APP = -12                  /* la section application absente, trop courte ou d'une autre construction */
};

/* 0 = remplacants actifs ; < 0 = repli (BANKMIX_E_*), la banque Sonivox seule. res, len : la charge de la region
 * (plat_res) ; app, app_len : la section application (bankmix_app, bankmix_app_len ; 0, 0 : aucune). Appelee une
 * fois, avant le premier rendu ; un nouvel appel repart de zero (tests) */
int bankmix_init(const uint8_t *res, uint32_t len, const uint8_t *app, uint32_t app_len);
int bankmix_active(void);                /* 1 : la banque fusionnee est en service */
uint32_t bankmix_count(void);            /* programmes rediriges (0 en repli) */
int bankmix_reason(void);                /* le resultat du dernier bankmix_init (ou bankmix_off) */
const void *bankmix_lib(void);           /* la banque fusionnee (const S_EAS *), 0 en repli : pour EAS_SetSoundLibrary */
void bankmix_off(int reason);            /* repli apres coup (EAS a refuse la banque) */
uint32_t bankmix_crc32(const void *p, uint32_t n);   /* le CRC-32 de zlib (aussi pour tools/bankmix/pack.c) */

/* la section application du firmware et du simulateur (dsp/bankmix_app.c, alignee sur 4) */
extern const uint8_t bankmix_app[];
extern const uint32_t bankmix_app_len;
