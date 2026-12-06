#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-only
# Tests de GM-1 : le moteur GM (gm.c et Sonivox EAS, sur le pool de 32 Ko du firmware), la construction hote (build.sh --host), puis chaque scenario app/tests/*.txt dans le simulateur de
# fm1-base (captures et audio dans app/build/scenarios/<nom>/). Tests propres a fm1-base : base/tests/run_tests.sh.
#   tests/run_tests.sh
set -u
cd "$(dirname "$0")/.."
B=app/build
OUT=$B/tests
CC="${CC:-cc}"
D=app/dsp
FAIL=0
mkdir -p "$OUT" $B/scenarios
run() {
    name="$1"; shift
    if "$@" > "$OUT/$name.log" 2>&1; then
        echo "  ok   $name"
    else
        echo "  FAIL $name (voir $OUT/$name.log)"
        tail -15 "$OUT/$name.log" | sed 's/^/       /'
        FAIL=1
    fi
}
# le moteur GM : tous les .c d'EAS sauf wt_22khz (autre jeu de sons) et wt_200k_samples (inclus par wt_200k_G.c)
EAS="$(ls $D/eas/*.c | grep -v "wt_22khz\|wt_200k_samples" | tr "\n" " ")"
run gm sh -c "$CC -std=gnu99 -O2 -ffp-contract=off -w -DPLAT_HOST -DEAS_POOL_BYTES=32768 -Iapp -I$D -I$D/eas -o $OUT/gm_test tests/host/gm_test.c $D/bankmix.c $EAS -lm && $OUT/gm_test"
# la banque d'appoint : repli sans region valide, redirection des seuls programmes listes (rendus par gm.c et EAS),
# la region du depot (app/res/bankmix.bin et sa section app/res/bankmix-app.bin) valide
run bankmix sh -c "$CC -std=gnu99 -O2 -ffp-contract=off -w -DPLAT_HOST -DEAS_POOL_BYTES=32768 -DBANKMIX_PACK_NO_MAIN -Iapp -I$D -I$D/eas -o $OUT/bankmix_test tests/host/bankmix_test.c tools/bankmix/pack.c $D/bankmix.c $D/gm.c $EAS -lm && $OUT/bankmix_test app/res/bankmix.bin app/res/bankmix-app.bin"
# l'identite des programmes non remplaces (phase 4) : chacun, et la batterie, rendu seul dans un moteur neuf par
# render_wav sans puis avec la banque d'appoint du depot : WAV identiques a l'octet ; les remplaces, differents
run identite sh -c "tools/render_wav/build.sh app/dsp/eas/wt_200k_G.c $OUT/render_wav > /dev/null && python3 -B tools/bankmix/identite.py $OUT/render_wav app/res/bankmix.bin"
# la couche GM pure (SysEx, valeurs par defaut, ports) sur un faux moteur
run gmctl sh -c "$CC -std=c99 -Wall -Wextra -Werror -Iapp -o $OUT/gmctl_test tests/host/gmctl_test.c app/gmctl.c && $OUT/gmctl_test"
# la detection de perte de port (USB : connexion, session ; Bluetooth : lien)
run gmlink sh -c "$CC -std=c99 -Wall -Wextra -Werror -Iapp -o $OUT/gmlink_test tests/host/gmlink_test.c app/gmlink.c && $OUT/gmlink_test"
# le LCD virtuel, ses polices et les noms courts (le journal montre les glyphes en art ASCII)
run lcdv sh -c "$CC -std=c99 -Wall -Wextra -Werror -Iapp -o $OUT/lcdv_test tests/host/lcdv_test.c app/lcdv.c && $OUT/lcdv_test"
# la prise d'echantillons de l'oscilloscope
run scope sh -c "$CC -std=c99 -Wall -Wextra -Werror -Iapp -o $OUT/scope_test tests/host/scope_test.c app/scope.c && $OUT/scope_test"
# le demarrage pixel-art et la veille : progression du logo, seuil, ce qui reveille, cout en bandes
run anim sh -c "$CC -std=c99 -Wall -Wextra -Werror -Iapp -o $OUT/anim_test tests/host/anim_test.c app/anim.c app/lcdv.c && $OUT/anim_test"
# les touches lumineuses : repli par octaves, compteur par touche
run keyled sh -c "$CC -std=c99 -Wall -Wextra -Werror -Iapp -o $OUT/keyled_test tests/host/keyled_test.c app/keyled.c && $OUT/keyled_test"
# l'icone de batterie : niveaux, fiche USB, clignotement a 0 barre
run battery sh -c "$CC -std=c99 -Wall -Wextra -Werror -Iapp -o $OUT/battery_test tests/host/battery_test.c && $OUT/battery_test"
# les regles pures de l'ecran : reglages versionnes (0.1.1 -> teinte grise), cretes des barres
run ui_rules sh -c "$CC -std=c99 -Wall -Wextra -Werror -Iapp -o $OUT/ui_test tests/host/ui_test.c && $OUT/ui_test"
# le fichier de stress des mesures sur appareil (docs/notes/mesures.md) : ecrit puis relu
run stress-mid python3 tools/make_stress_mid.py --check $B/stress.mid
# les outils de la banque d'appoint (phase 4), sur des signaux et une SoundFont synthetiques : controles automatiques
# (planeite, clics, ecart RMS), puis conversion (boucles, accord, region, niveau egalise sur Sonivox par render_wav)
run check-instruments python3 -B -m unittest tests/tools/test_check_instruments.py
run sf2-to-eas python3 -B -m unittest tests/tools/test_sf2_to_eas.py
run host-build sh build.sh --host
for s in app/tests/*.txt; do
    [ -f "$s" ] || continue
    n=$(basename "$s" .txt)
    mkdir -p "$B/scenarios/$n"
    run "$n" $B/host/gm1_host "$s" "$B/scenarios/$n"
done
[ $FAIL -eq 0 ] && echo "all tests passed" || echo "TESTS FAILED"
exit $FAIL
