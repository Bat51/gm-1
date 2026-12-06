/* SPDX-License-Identifier: GPL-3.0-only */
/* Les touches lumineuses du canal du clavier (pur, teste sur l'hote) : la touche k (0..26) est la note 53 + k ; une
 * note hors de ces 27 se replie par octaves sur la meme note de la plage ; un compteur par touche (deux notes repliees
 * sur une meme touche : elle reste allumee tant que l'une tient). Suit les Note On / Note Off, pas la pedale. */
#pragma once
#include <stdint.h>

#define KEYLED_N 27
#define KEYLED_BASE 53

int keyled_key_of(uint8_t note);           /* la touche d'une note : directe dans 53..79, sinon repliee dans 65..76 (touches 12..23) */
void keyled_note(uint8_t note, int on);    /* Note On (on != 0) ou Note Off ; un Note Off sans Note On est ignore */
void keyled_clear(void);                   /* tout eteint, compteurs a zero */
uint32_t keyled_mask(void);                /* bit k = touche k allumee */
