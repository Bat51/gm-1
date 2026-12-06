/* SPDX-License-Identifier: GPL-3.0-only */
/* La detection de perte de port, pure (testee sur l'hote) : a chaque passage de la boucle principale, on lui donne
 * ce que la plateforme dit des liaisons ; elle rend les ports qui viennent de disparaitre. USB : le numero de
 * connexion (plat_midi_out_link) ou celui de session (plat_usb_session, 0 = pas d'ordinateur) a change, ou "USB actif"
 * (alimente et non suspendu) tombe : un cable arrache ne change ni la connexion ni la session.
 * Bluetooth : plat_ble_connected passe de 1 a 0. La prise TRS n'a pas de lien. */
#pragma once
#include <stdint.h>

typedef struct {
    uint32_t link, session;
    uint8_t ble, up, seen;
} gmlink_t;

/* rend un masque de ports perdus (1 << PORT_xxx) ; le premier appel ne fait que memoriser l'etat et rend 0 */
uint32_t gmlink_poll(gmlink_t *s, uint32_t usb_link, uint32_t usb_session, int usb_up, int ble_connected);
