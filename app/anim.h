/* SPDX-License-Identifier: GPL-3.0-only */
/* Le demarrage pixel-art et l'ecran de veille de GM-1, dessines dans le LCD virtuel (lcdv.h), et la regle de veille.
 * Pur C, teste sur l'hote (tests/host/anim_test.c). Les fonctions de dessin ne font que dessiner : l'appelant les
 * place entre lcdv_begin() et lcdv_end() (ui.c compose). */
#pragma once
#include <stdint.h>

#define ANIM_BOOT_MS 1500u               /* la duree du demarrage */
#define VEILLE_MS 60000u                 /* la veille apres une minute sans activite */

/* le logo "GM-1" en gros points qui se dessine point par point, t_ms depuis le debut (0 .. ANIM_BOOT_MS ; au-dela :
 * l'image finale) */
void anim_boot_draw(uint32_t t_ms);
int anim_boot_done(uint32_t t_ms);
/* l'animation de veille, t_ms depuis l'entree en veille : le logo qui derive tres lentement et une onde douce en
 * bas, la remanence du LCD virtuel fait les trainees. Peu de lignes changent d'une image a l'autre. */
void anim_sleep_draw(uint32_t t_ms);
/* veille : au moins VEILLE_MS depuis la derniere activite (le passage de l'horloge par zero compris) */
int veille_active(uint32_t now_ms, uint32_t last_activity_ms);
/* un paquet MIDI entrant (format USB-MIDI de plat_midi_in : CIN, statut, d1, d2) reveille-t-il l'ecran ? Messages de
 * canal et SysEx : oui ; temps reel (horloge F8, Active Sensing FE, Start / Stop...) et autres messages systeme : non */
int veille_pkt_wakes(uint32_t pkt);
