/* SPDX-License-Identifier: GPL-3.0-only */
/* Le LCD virtuel de la phase 2 : une grille de 120 x 120 points, facon LCD a matrice de points des synthes des annees
 * 80. Chaque point est un octet : intensite 0-15 (un point dessine vaut 15). Pur C, teste sur l'hote.
 *
 * Cycle par image : lcdv_begin() (tout marque "non redessine") -> dessins -> lcdv_end() (les points non redessines
 * perdent 4 d'intensite : remanence). Puis, pour l'envoi au panneau, lcdv_dirty_rows() dit quelles lignes de points
 * ont change depuis le dernier rendu et lcdv_render_band() les rend en RGB565 par bandes de pixels (blocs 2 x 2,
 * pixel en bas a droite attenue d'un quart vers le fond : le "point visible"). */
#pragma once
#include <stdint.h>

#define LCDV_W 120
#define LCDV_H 120

enum lcdv_tint { TINT_GRIS, TINT_VERT, TINT_AMBRE, TINT_BLEU, TINT_N };

/* tout eteint tout de suite (sans remanence) */
void lcdv_clear(void);
/* un point : on = 1 l'allume (15), on = 0 l'eteint tout de suite ; hors de la grille : rien */
void lcdv_px(int x, int y, int on);
/* un rectangle plein, allume ou eteint */
void lcdv_rect(int x, int y, int w, int h, int on);
/* le contour d'un rectangle (un point d'epaisseur), allume */
void lcdv_frame(int x, int y, int w, int h);
/* texte en 5 x 7 (police HD44780), avance 6 ; inverse : pave allume d'un point de marge autour, lettres eteintes.
 * Rend le x qui suit le dernier caractere. */
int lcdv_text5(int x, int y, const char *s, int inverse);
/* texte en 3 x 5 (minuscules lues en majuscules), avance 4 ; inverse comme lcdv_text5 */
int lcdv_text3(int x, int y, const char *s, int inverse);

void lcdv_begin(void);
void lcdv_end(void);
/* les points non redessines depuis lcdv_begin : intensite - 4, plancher 0 (lcdv_end l'appelle) */
void lcdv_decay(void);

/* intensite d'un point (0-15 ; 0 hors grille), pour les tests */
int lcdv_get(int x, int y);
/* les lignes de points changees depuis leur dernier rendu : rows120[y] = 1 ou 0 (rows120 peut etre nul) ; rend leur
 * nombre */
uint32_t lcdv_dirty_rows(uint8_t *rows120);
/* toutes les lignes a renvoyer (changement de teinte, ecran repeint par ailleurs) */
void lcdv_invalidate(void);
/* rend les lignes de pixels y_px .. y_px + h_px - 1 du panneau 240 x 240 dans out (240 * h_px valeurs), en RGB565
 * natif. lcd_blit de fm1-base (device/lcd.c, comme le simulateur) envoie les octets du tampon tels quels : l'appelant
 * echange les deux octets de chaque valeur avant (ui.c, comme gfx.c le fait pour son canevas). Les lignes de points
 * entierement couvertes ne sont plus "changees". */
void lcdv_render_band(int y_px, int h_px, uint16_t *out, enum lcdv_tint t);
/* couleur RGB565 d'un point d'intensite 0 (fond) a 15 (encre) dans une teinte */
uint16_t lcdv_color(enum lcdv_tint t, int intensity);
/* la memoire du LCD virtuel, en octets */
uint32_t lcdv_ram_bytes(void);
