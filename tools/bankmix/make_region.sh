#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-only
# La region de la banque d'appoint (app/dsp/bankmix.h, version 2) : la banque Sonivox du firmware, puis les programmes
# GM donnes pris dans une ou plusieurs banques converties par tools/sf2_to_eas.py. Compile tools/bankmix/pack.c avec
# les banques (chaque source est renommee bankmix_srcN) et l'execute. Ecrit SORTIE.bin (la charge de la region) et
# SORTIE-app.bin (la section de la zone application : les echantillons qui ne tiennent pas dans --place).
#   tools/bankmix/make_region.sh [--place N] [--place-app M] BANQUE.c SORTIE.bin GM...      (GM : numeros 1..128)
#   tools/bankmix/make_region.sh [--place N] [--place-app M] SORTIE.bin A.c:3,7,81 B.c:14,42
# Sans --place : tout dans la region (1 Mo au plus) ; sans --place-app : pas de section application. Trop grand :
# code 3 et « excedent N » (octets d'echantillons qui ne tiennent nulle part).
# Exemple (Task 1, le prototype du 81 Square Lead depuis GeneralUser GS v2.0.3) :
#   python3 -I tools/sf2_to_eas.py GeneralUser-GS.sf2 build/banques/gu-600k.c --budget 600000
# Source : GeneralUser GS v2.0.3 de S. Christian Collins, https://github.com/mrbumpy409/GeneralUser-GS
#   (GeneralUser-GS.sf2, SHA-256 9575028c7a1f589f5770fccc8cff2734566af40cd26ed836944e9a5152688cfe) ;
#   licence : tools/licences/GeneralUser-GS-LICENSE.txt (documentation/LICENSE.txt de la publication)
#   tools/bankmix/make_region.sh build/banques/gu-600k.c app/res/bankmix.bin 81
# La banque d'appoint complete du firmware : tools/banque_appoint.sh.
set -eu
cd "$(dirname "$0")/../.."
OPTS=""
while [ $# -gt 0 ]; do
    case "$1" in
        --place|--place-app) OPTS="$OPTS $1 $2"; shift 2 ;;
        *) break ;;
    esac
done
[ $# -ge 2 ] || { echo "usage: $0 [--place N] [--place-app M] BANQUE.c SORTIE.bin GM... | SORTIE.bin A.c:GM,GM..."; exit 2; }
D=app/dsp
CC="${CC:-cc}"
B="${BANKMIX_BUILD:-build/bankmix}"          # objets intermediaires (tools/sf2_to_eas.py : un dossier par appel)
F="-std=gnu99 -O1 -w -DPLAT_HOST -I$D -I$D/eas"
case "$1" in
    *.c)                                      # une source : BANQUE.c SORTIE.bin GM...
        [ $# -ge 3 ] || { echo "usage: $0 BANQUE.c SORTIE.bin GM..."; exit 2; }
        SRCS="$1"; OUT="$2"; shift 2; PROGS="$*" ;;
    *)
        OUT="$1"; shift; SRCS=""; PROGS=""; k=0
        for a in "$@"; do
            f="${a%%:*}"; l="${a#*:}"
            [ "$f" != "$a" ] && [ -n "$l" ] || { echo "make_region: $a n'est pas BANQUE.c:GM,GM..."; exit 2; }
            SRCS="$SRCS $f"
            for g in $(echo "$l" | tr "," " "); do PROGS="$PROGS $k:$g"; done
            k=$((k + 1))
        done ;;
esac
mkdir -p "$B" "$(dirname "$OUT")"
OBJS=""; k=0
for f in $SRCS; do
    $CC $F -c -Deaslib_wt_200k_g=bankmix_src$k -o $B/src$k.o "$f"
    OBJS="$OBJS $B/src$k.o"; k=$((k + 1))
done
[ $k -le 4 ] || { echo "make_region: 4 sources au plus"; exit 2; }
$CC $F -c -o $B/sonivox.o $D/eas/wt_200k_G.c
$CC $F -DBANKMIX_NSRC=$k -o $B/pack tools/bankmix/pack.c $D/bankmix.c $OBJS $B/sonivox.o
# shellcheck disable=SC2086
$B/pack "$OUT" $OPTS $PROGS
