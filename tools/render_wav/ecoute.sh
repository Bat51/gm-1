#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-only
# Ecoute comparative des banques (spike banques, phase 4) : convertit les SoundFonts (tools/sf2_to_eas.py), compile un
# render_wav par banque (tools/render_wav/build.sh) et rend, pour chaque banque, un morceau MIDI, la demonstration des
# instruments (tools/make_demo_mid.py) et la flute de pan seule.
#   GU=GeneralUser-GS.sf2 FLUID=FluidR3_GM.sf2 MORCEAU=morceau.mid tools/render_wav/ecoute.sh SORTIE [secondes]
# Gains : GAIN_GU, GAIN_GU600, GAIN_GU16, GAIN_FLUID (defaut 1.0 ; pour egaliser le volume avec la banque actuelle).
set -eu
cd "$(dirname "$0")/../.."
OUT="$1"
SECS="${2:-120}"
B=build/banques
R=build/render_wav
mkdir -p "$OUT" $B $R
python3 tools/make_demo_mid.py $B/demo-instruments.mid --ordre "$OUT/ordre-des-instruments.txt"
python3 tools/make_demo_mid.py $B/flute-de-pan.mid --seul 75
conv() {   # conv NOM SF2 GAIN [options]
    n="$1"; sf="$2"; g="$3"; shift 3
    python3 -I tools/sf2_to_eas.py "$sf" $B/$n.c --gain "$g" --report $B/$n.txt "$@"
}
conv generaluser-390k "$GU" "${GAIN_GU:-1.0}"
conv generaluser-600k "$GU" "${GAIN_GU600:-1.0}" --budget 600000
conv generaluser-390k-16bits "$GU" "${GAIN_GU16:-1.0}" --bits 16
conv fluidr3-390k "$FLUID" "${GAIN_FLUID:-1.0}"
tools/render_wav/build.sh >/dev/null
for n in generaluser-390k generaluser-600k fluidr3-390k; do
    tools/render_wav/build.sh $B/$n.c $R/render_wav-$n >/dev/null
done
tools/render_wav/build.sh $B/generaluser-390k-16bits.c $R/render_wav-generaluser-390k-16bits 16 >/dev/null
for n in actuelle generaluser-390k fluidr3-390k generaluser-600k generaluser-390k-16bits; do
    $R/render_wav-$n "$MORCEAU" "$OUT/bohemian-rhapsody-$n.wav" "$SECS"
    $R/render_wav-$n $B/demo-instruments.mid "$OUT/instruments-$n.wav"
    $R/render_wav-$n $B/flute-de-pan.mid "$OUT/flute-de-pan-$n.wav"
done
