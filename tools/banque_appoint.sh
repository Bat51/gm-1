#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-only
# La banque d'appoint des 26 instruments (phase 4, app/dsp/bankmix.h) : deux candidates (GeneralUser GS et FluidR3,
# les 26 au budget complet : region de ressources + section de la zone application), la revue d'ecoute, puis la region
# du firmware selon tools/choix-instruments.json (app/res/bankmix.bin et app/res/bankmix-app.bin).
#   GU=GeneralUser-GS.sf2 FLUID=FluidR3_GM.sf2 tools/banque_appoint.sh [ETAPE...]
#     candidats   convertit les deux SoundFonts (build/appoint/{gu,fl}.bin, rapports .json, journaux .log)
#     revue       revue d'ecoute dans $REVUE : revue-remplacants.wav et -temps.txt (Sonivox, GU, FL par programme),
#                 verdicts automatiques build/appoint/verdicts.json
#     region      la region du firmware selon les choix (et les verdicts pour « auto ») ; rapport app/res/bankmix.json ;
#                 chaque source est reconvertie pour ses seuls programmes au budget complet (RECONVERTIR=0 : melange
#                 des candidates tel quel, reconversion seulement s'il deborde)
#     morceau     $MORCEAU rendu avec cette region ($SECS s) dans $REVUE
#     finale      revue-finale.wav et -temps.txt dans $REVUE : les remplacants retenus, dans l'ordre
#   sans ETAPE : les cinq. Les SoundFonts sont des donnees telechargees : python3 -I.
# Sources : GeneralUser GS v2.0.3 (S. Christian Collins, tools/licences/GeneralUser-GS-LICENSE.txt, SHA-256 dans
# tools/bankmix/make_region.sh), FluidR3_GM (Frank Wen, MIT, tools/licences/FluidR3_GM-LICENSE.txt).
set -eu
cd "$(dirname "$0")/.."
B=build/appoint
CHOIX=tools/choix-instruments.json
REVUE="${REVUE:-build/appoint/revue}"
MORCEAU="${MORCEAU:-}"   # un fichier MIDI de reference, exige par l'etape morceau
SECS="${SECS:-120}"
RW=build/render_wav/render_wav-actuelle
mkdir -p $B
STEPS="${*:-candidats revue region morceau finale}"
PROGS=$(python3 -B tools/bankmix/appoint.py programmes $CHOIX)
for step in $STEPS; do
    case $step in
        candidats)
            : "${GU:?GU=GeneralUser-GS.sf2}" "${FLUID:?FLUID=FluidR3_GM.sf2}"
            python3 -B tools/bankmix/appoint.py params $CHOIX generaluser $B/gu-params.json
            python3 -B tools/bankmix/appoint.py params $CHOIX fluidr3 $B/fl-params.json
            python3 -I tools/sf2_to_eas.py "$GU" --programmes "$PROGS" --choix $B/gu-params.json \
                --out-res $B/gu.bin --report $B/gu.json > $B/gu.log 2>&1 &
            P1=$!
            python3 -I tools/sf2_to_eas.py "$FLUID" --programmes "$PROGS" --choix $B/fl-params.json \
                --out-res $B/fl.bin --report $B/fl.json > $B/fl.log 2>&1 &
            P2=$!
            r=0; wait $P1 || r=1; wait $P2 || r=1
            [ $r -eq 0 ] || { tail -n 5 $B/gu.log $B/fl.log; exit 1; }
            tail -n 2 $B/gu.log $B/fl.log ;;
        revue)
            tools/render_wav/build.sh > /dev/null
            python3 -B tools/bankmix/appoint.py revue $RW "$REVUE" $B/gu.bin $B/fl.bin $B/verdicts.json ;;
        region)
            python3 -B tools/bankmix/appoint.py region $CHOIX $B/verdicts.json $B/gu.bin $B/fl.bin app/res/bankmix.bin \
                --sf2-gu "${GU:-}" --sf2-fl "${FLUID:-}" $([ "${RECONVERTIR:-1}" = 0 ] || echo --reconvertir) ;;
        morceau)
            tools/render_wav/build.sh > /dev/null
            [ -n "$MORCEAU" ] || { echo "banque_appoint.sh: MORCEAU=fichier.mid pour l'etape morceau"; exit 1; }
            BANKMIX=app/res/bankmix.bin $RW "$MORCEAU" "$REVUE/bohemian-rhapsody-appoint.wav" "$SECS" ;;
        finale)
            tools/render_wav/build.sh > /dev/null
            python3 -B tools/bankmix/appoint.py finale $RW "$REVUE" app/res/bankmix.bin ;;
        *) echo "banque_appoint.sh : etape inconnue $step"; exit 2 ;;
    esac
done
