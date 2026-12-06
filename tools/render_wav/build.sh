#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-only
# Compile render_wav (tools/render_wav/render_wav.c) avec une banque EAS : une compilation par banque.
#   tools/render_wav/build.sh                         banque du firmware (app/dsp/eas/wt_200k_G.c), 8 bits
#   tools/render_wav/build.sh BANQUE.c SORTIE [16]    banque generee par tools/sf2_to_eas.py (16 : echantillons 16 bits)
# La banque d'appoint (BANKMIX=REGION.bin au rendu) ne va qu'avec la banque du firmware (sa copie y est verifiee).
# Memes options que le moteur des tests (tests/run_tests.sh) : -O2, pool EAS de 32 Ko, PLAT_HOST.
set -eu
cd "$(dirname "$0")/../.."
D=app/dsp
CC="${CC:-cc}"
BANK="${1:-$D/eas/wt_200k_G.c}"
OUT="${2:-build/render_wav/render_wav-actuelle}"
BITS="${3:-8}"
mkdir -p "$(dirname "$OUT")"
# EAS sans les banques (wt_22khz et wt_200k_samples sont inclus par wt_200k_G.c)
EAS="$(ls $D/eas/*.c | grep -v "wt_22khz\|wt_200k_samples\|wt_200k_G" | tr "\n" " ")"
EXTRA=""
if [ "$BANK" != "$D/eas/wt_200k_G.c" ]; then
    EXTRA="-DEAS_SAMPLES_GIVEN=0xFFFFFFFFu"       # la rustine de Polly ne vise que les donnees du jeu de 200 Ko
fi
if [ "$BITS" = 16 ]; then
    EXTRA="$EXTRA -D_16_BIT_SAMPLES"
fi
$CC -std=gnu99 -O2 -ffp-contract=off -w -DPLAT_HOST -DEAS_POOL_BYTES=32768 $EXTRA -Iapp -I$D -I$D/eas \
    -o "$OUT" tools/render_wav/render_wav.c app/gmctl.c $D/gm.c $D/bankmix.c $EAS "$BANK" -lm
echo "$OUT"
