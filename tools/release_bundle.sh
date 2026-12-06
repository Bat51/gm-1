#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-only
# Construit une version publiable et rassemble les fichiers a joindre a la release GitHub, avec leurs licences.
#   tools/release_bundle.sh X.Y[.Z]   ->  app/build/release-X.Y/
# Contenu : gm1-X.Y.fwsc, gm1-X.Y-res.bin, firmware.json, gm1-X.Y-licences.zip (LICENSE, THIRD-PARTY-NOTICES.md,
# LICENSES/), SHA256SUMS.
set -e
cd "$(dirname "$0")/.."
V="${1:?usage: tools/release_bundle.sh X.Y}"
./build.sh --release "$V"
B=app/build
OUT="$B/release-$V"
rm -rf "$OUT"
mkdir -p "$OUT"
for f in "$B/gm1-$V.fwsc" "$B/gm1-$V-res.bin" firmware.json; do
    [ -f "$f" ] || { echo "release_bundle.sh: $f manquant"; exit 1; }
    cp "$f" "$OUT/"
done
zip -q -r "$OUT/gm1-$V-licences.zip" LICENSE THIRD-PARTY-NOTICES.md LICENSES
(cd "$OUT" && sha256sum gm1-"$V".fwsc gm1-"$V"-res.bin firmware.json gm1-"$V"-licences.zip > SHA256SUMS)
echo "release_bundle.sh: $OUT"
ls -l "$OUT"
