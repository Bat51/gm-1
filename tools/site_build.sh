#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-only
# Le site GitHub Pages de GM-1 (https://bat51.github.io/gm-1/) : page d'accueil (app/site/landing.md), installateur web,
# emulateur dans le navigateur (lien « play » de fmhub.json), telechargements. Outils de fm1-base (build.py --web,
# make_site.py) ; la publication pousse app/build/site sur la branche gh-pages du depot public (ce depot-ci n'a pas
# de remote : voir docs/notes/publication-github.md).
#   tools/site_build.sh X.Y[.Z] [--publish]
#   Emscripten : emcc dans le PATH, sinon ~/emsdk/upstream/emscripten (git clone https://github.com/emscripten-core/emsdk,
#     ./emsdk install latest, ./emsdk activate latest)
#   FM1_READER : le dossier web de fm1-reader, la voix du lecteur d'ecran (defaut ~/.cache/fm1-reader/web, clone
#     de https://github.com/charlesvestal/fm1-reader, MIT ; sans lui, l'ecran est lu en texte seul)
set -e
cd "$(dirname "$0")/.."
V="${1:?usage: tools/site_build.sh X.Y [--publish]}"
PUBLIC=https://github.com/Bat51/gm-1
command -v emcc >/dev/null 2>&1 || { [ -x "$HOME/emsdk/upstream/emscripten/emcc" ] && export EMSDK="$HOME/emsdk" PATH="$HOME/emsdk:$HOME/emsdk/upstream/emscripten:$PATH"; }
command -v emcc >/dev/null 2>&1 || { echo "site_build.sh: pas d'emcc (Emscripten)"; exit 1; }
export FM1_READER="${FM1_READER:-$HOME/.cache/fm1-reader/web}"
[ -d "$FM1_READER" ] || git clone -q --depth 1 https://github.com/charlesvestal/fm1-reader "$(dirname "$FM1_READER")"
if [ -z "${PYTHON:-}" ] && [ -x .venv/bin/python ]; then PYTHON=.venv/bin/python; fi
PY="${PYTHON:-python3}"
./build.sh --release "$V"
./build.sh --web --release "$V"
rm -rf app/build/site
# le manuel est a la racine (docs/MANUAL.md, ses images docs/img) ; make_site.py le cherche dans APP_DIR/docs : un
# lien le temps de la construction
[ -e app/docs ] && { echo "site_build.sh: app/docs existe deja"; exit 1; }
ln -s ../docs app/docs
trap 'rm -f app/docs' EXIT
"$PY" base/tools/make_site.py app "app/build/gm1-$V.fwsc" "$V" app/build/site
rm -f app/docs
# le nom affiche dans les pages : make_site.py et build.py --web prennent celui des fichiers (GM1, fm1.toml name) ;
# on affiche celui du firmware (GM-1). Garde : name: "GM1" de la page de sauvegarde (il nomme les fichiers .bak).
# Le lien « accueil » de la page d'accueil remontait au-dessus du site (../) : il pointe sur elle-meme.
"$PY" - app/build/site <<'EOF'
import pathlib, sys
for f in pathlib.Path(sys.argv[1]).rglob("*.html"):
    s = f.read_text(encoding="utf-8")
    t = s.replace('name: "GM1"', "\0KEEP\0").replace("GM1", "GM-1").replace("\0KEEP\0", 'name: "GM1"')
    if f.parent == pathlib.Path(sys.argv[1]):
        t = t.replace('<a class="home" href="../">', '<a class="home" href="./">')
    if t != s:
        f.write_text(t, encoding="utf-8")
EOF
grep -q "<h1>GM-1</h1>" app/build/site/emu/index.html || { echo "site_build.sh: nom de l'emulateur non corrige"; exit 1; }
# les objets intermediaires de la construction de l'emulateur, copies avec lui par make_site.py : inutiles a la page
rm -rf app/build/site/emu/o2 app/build/site/emu/web
echo "site_build.sh: app/build/site"
[ "${2:-}" = "--publish" ] || exit 0
SHA="$(git rev-parse --short HEAD)"
cd app/build/site
rm -rf .git
git init -q -b gh-pages
git add -A
git -c user.name="Laurent Massy" -c user.email="68742806+Bat51@users.noreply.github.com" commit -q -m "Site for GM-1 $V"
git push -q -f "$PUBLIC" gh-pages
rm -rf .git
gh api -X POST repos/Bat51/gm-1/pages/builds >/dev/null 2>&1 || echo "(GitHub Pages : construction non demandee, voir les reglages Pages du depot)"
echo "site_build.sh: publie sur la branche gh-pages de $PUBLIC (commit prive $SHA)"
