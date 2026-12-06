/* SPDX-License-Identifier: GPL-3.0-only */
/* La section de la banque d'appoint dans la zone application (dsp/bankmix.h, version 2) : les echantillons des
 * remplacants qui ne tiennent pas dans la region de ressources. Ses octets viennent de res/bankmix-app.bin, ecrite
 * avec res/bankmix.bin par tools/banque_appoint.sh ; tools/bankmix/gen_app.py en fait bankmix_app_data.h (fm1.toml gen,
 * dossier genere de la construction). Constante : en flash, lue en place comme les echantillons de Sonivox. */
#include <stdint.h>
#include "bankmix.h"
#include "bankmix_app_data.h"
