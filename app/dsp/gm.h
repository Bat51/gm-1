/* SPDX-License-Identifier: GPL-3.0-only */
/* Le module GM : Sonivox EAS (dsp/eas/, Apache-2.0 ; le synthe MIDI d'origine d'Android) et son jeu General MIDI de
 * 200 Ko (128 programmes et la batterie du canal 10, echantillons 8 bits a 22,05 kHz), rendu a 22,05 kHz et double
 * vers les 44,1 kHz du FM-1. Repris de fm1-polly (dsp/gm.{c,h}, sans l'arrangeur) avec gm_skip / gm_overload de
 * fm1-ctl.
 *
 * Fils : gm_render() tourne dans l'interruption audio et est le seul a appeler la bibliotheque. Le MIDI est poste
 * (gm_midi, un seul producteur : la boucle principale) et remis a EAS au debut d'un rendu. L'etat marque (UI) est
 * ecrit par le rendu. */
#pragma once
#include <stdint.h>

#define GM_NCH 16
#define GM_VOICES 24                       /* la polyphonie (~60 % du CPU a 22,05 kHz, toutes les voix sonnant) */
#define GM_VOICES_MIN 8                    /* le plancher de la protection de surcharge */

int gm_init(void);                         /* 0 = pret */
void gm_midi(uint32_t st, uint32_t d1, uint32_t d2);   /* un message de canal (2 ou 3 octets) */
void gm_panic(void);                       /* toutes les notes coupees, tous les canaux */
/* un GM reset : UNE entree de la file (dans l'ordre des gm_midi) ; au rendu, sur les 16 canaux : tous les sons
 * coupes, controleurs remis a zero, programme 0, CC7 100, CC10 64, CC11 127, CC91 40, CC93 0, plage du pitch bend
 * 2 demi-tons. Garde par gm_skip comme une seule entree (ce qui le precede y est oublie) */
void gm_reset_all(void);
/* les effets maitres que les envois des canaux (CC 91, CC 93) alimentent : reverb 0 coupee, 1..4 (grande salle,
 * salle, chambre, piece) et son niveau, chorus 0..3 et son niveau (0..127 ; 0 coupe) ; pris au rendu suivant */
void gm_fx(uint32_t rev_type, uint32_t rev_level, uint32_t cho_type, uint32_t cho_level);
void gm_render(int32_t *out_lr, uint32_t n, uint32_t gain_q12);   /* l'interruption audio : n trames stereo */
/* l'interruption audio, a la place de gm_render : du silence, sans la bibliotheque (ni son code ni ses echantillons
 * lus en flash) ; les notes arrivees entre-temps sont jetees (programmes, controleurs et bends gardes pour le
 * prochain gm_render), et le prochain gm_render commence toutes notes coupees */
void gm_skip(int32_t *out_lr, uint32_t n);
/* l'interruption audio, apres un rendu qui a presque epuise son temps : 4 voix de moins (jusqu'a GM_VOICES_MIN),
 * pour que l'interruption ne prenne jamais tout le CPU ; les signaux des 2 rendus suivant une baisse sont ignores (les
 * voix volees s'estompent encore). Apres 2 s sans surcharge, une voix revient toutes les 200 ms
 * jusqu'a GM_VOICES */
void gm_overload(void);

/* (UI) */
extern volatile uint32_t gm_dropped;       /* les messages jetes, la file pleine (gm_midi, gm_reset_all) */
extern volatile uint8_t gm_voices;         /* voix qui sonnent */
extern volatile uint8_t gm_poly;           /* la polyphonie courante (GM_VOICES_MIN..GM_VOICES) */
/* la memoire de Sonivox (eas_host_fm1.c : un pool fixe, distribue au demarrage et jamais libere) : octets pris, et
 * la taille du pool (EAS_POOL_BYTES) */
uint32_t gm_mem_used(void);
uint32_t gm_mem_size(void);
extern volatile uint8_t gm_program[GM_NCH];/* le programme de chaque canal, tel que le MIDI l'a regle */
extern volatile float gm_level;            /* la crete de la sortie, 0..1, decroissante */
