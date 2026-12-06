/* SPDX-License-Identifier: GPL-3.0-only */
/* La prise d'echantillons de l'oscilloscope : l'interruption audio y copie une valeur (G + D) / 2 toutes les
 * SCOPE_DECIM trames dans un anneau de SCOPE_N valeurs ; la boucle principale lit les dernieres. Un producteur
 * (interruption), un consommateur (boucle principale), sans verrou : l'index d'ecriture est publie apres les donnees. */
#pragma once
#include <stdint.h>

#define SCOPE_N 256u        /* taille de l'anneau (puissance de 2) */
#define SCOPE_DECIM 4u      /* une valeur toutes les 4 trames */

/* interruption audio, apres le gain : lr = n trames stereo entrelacees (G, D), 24 bits signes */
void scope_feed(const int32_t *lr, uint32_t n);
/* boucle principale : copie les n dernieres valeurs (n <= SCOPE_N), de la plus ancienne a la plus recente, mises a
 * l'echelle 16 bits ; rend le nombre copie (moins de n si l'anneau n'a pas encore autant de valeurs) */
uint32_t scope_read(int16_t *out, uint32_t n);
