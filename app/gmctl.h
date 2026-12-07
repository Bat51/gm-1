/* SPDX-License-Identifier: GPL-3.0-only */
/* La couche GM, pure (aucune dependance de plateforme, testee sur l'hote) : elle decode les paquets USB-MIDI de
 * 4 octets de fm1-base, applique les valeurs par defaut General MIDI, reconnait les SysEx GM System On et Master
 * Volume (ignore les autres, sans tampon qui deborde) et passe les messages de canal au moteur. Le moteur lui est
 * donne par gmctl_init (pointeurs de fonction), ce qui la rend testable avec un faux moteur. */
#pragma once
#include <stdint.h>

/* GM System On et Master Volume : reconnus par l'USB et le Bluetooth seulement (la prise TRS de fm1-base jette les SysEx) */
/* les ports sont les PORT_* de fm1-base (plat.h : PORT_USB 0, PORT_BLE 1, PORT_TRS 2) ; l'etat SysEx est separe par port */
#define GMCTL_NPORTS 3

typedef struct {
    void (*midi)(uint32_t st, uint32_t d1, uint32_t d2);   /* un message de canal (gm_midi) */
    void (*panic)(void);                                   /* toutes les notes coupees (gm_panic) */
    void (*reset)(void);                                   /* les valeurs par defaut GM, 16 canaux (gm_reset_all) */
} gmctl_sink;

void gmctl_init(const gmctl_sink *sink);                   /* applique un GM reset (non compte par gmctl_resets) */
/* un paquet USB-MIDI : octet 0 = cable / CIN (poids faible), puis statut, donnee 1, donnee 2 */
void gmctl_packet(uint32_t pkt, int port);
void gmctl_gm_reset(void);                                 /* les valeurs par defaut GM sur les 16 canaux (sink->reset), Master Volume maximal */
void gmctl_port_lost(int port);                            /* un port disparait : toutes les notes coupees, SysEx du port abandonne */
uint32_t gmctl_master_q12(void);                           /* le Master Volume en Q12 (4096 = maximal), applique en plus de MASTER */
uint32_t gmctl_resets(void);                               /* les GM System On recus depuis gmctl_init */

/* Corrections de piste par-dessus le fichier : la couche retient la derniere valeur de CC7, CC10, CC91, CC74 envoyee par canal
 * (defauts GM sinon : 100, 64, 40, 64) et transmet au moteur la valeur corrigee. Les corrections reviennent au neutre sur GM
 * System On et gmctl_gm_reset ; Reset All Controllers (CC121) remet les valeurs du fichier aux defauts GM mais garde les corrections. */
enum gmctl_trim { TRIM_VOL, TRIM_PAN, TRIM_REV, TRIM_BRI, TRIM_N };
/* applique des crans (volume : 5 % par cran, 0..200 ; pan -64..+63, reverb -127..+127, brillance -64..+63), borne, renvoie au moteur le CC corrige */
void gmctl_trim_step(uint8_t ch, enum gmctl_trim t, int32_t detents);
int32_t gmctl_trim_get(uint8_t ch, enum gmctl_trim t);     /* volume en pour cent (100 = neutre), les autres en decalage (0 = neutre) */
int gmctl_trimmed(uint8_t ch);                             /* 1 si au moins une correction du canal n'est pas neutre */
uint8_t gmctl_effective(uint8_t ch, enum gmctl_trim t);    /* la valeur 0..127 envoyee au moteur (0 pour un canal invalide) */

/* Programme choisi a la main (molette PRESET de la page principale) : la couche retient le dernier Program Change de
 * chaque canal (celui du fichier ou de PRESET ; piano 0 apres GM System On et gmctl_gm_reset). gmctl_program_step avance
 * de detents crans en bouclant sur 0..127 et envoie au moteur un Program Change, comme ceux du fichier : un Program
 * Change recu ensuite reprend la main (comportement General MIDI). Canal 10 (la batterie, ch 9) et canal invalide : sans
 * effet. Renvoie le programme du canal. Rien n'est conserve a l'extinction. */
uint8_t gmctl_program_step(uint8_t ch, int32_t detents);
uint8_t gmctl_program(uint8_t ch);                         /* le programme 0..127 du canal (0 pour un canal invalide) */
