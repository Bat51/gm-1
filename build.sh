#!/bin/sh
# SPDX-License-Identifier: GPL-3.0-only
# Construit GM-1 avec fm1-base (base/, sous-module git), sur le modele de celui de Polly.
#   ./build.sh [--release X.Y] [--host]
#   JIELI_TOOLCHAIN  toolchain Linux de JieLi (defaut : ~/.jieli/toolchain)
#   AC79_SDK         depot du SDK JieLi AC79 (defaut : ~/fw-AC79_AIoT_SDK ; seuls cpu/wl82/tools/{uboot.boot,cfg_tool.bin,cfg/eq_cfg_hw.bin} servent)
#   PYTHON           un Python avec Pillow (defaut : .venv/bin/python s'il existe, sinon python3)
set -e
cd "$(dirname "$0")"
export JIELI_TOOLCHAIN="${JIELI_TOOLCHAIN:-$HOME/.jieli/toolchain}"
export AC79_SDK="${AC79_SDK:-$HOME/fw-AC79_AIoT_SDK}"
if [ -z "${PYTHON:-}" ] && [ -x .venv/bin/python ]; then PYTHON=.venv/bin/python; fi
PY="${PYTHON:-python3}"
[ -f base/tools/build.py ] || { echo "build.sh: pas de fm1-base dans base/ (git submodule update --init --recursive)"; exit 1; }
"$PY" -c 'import PIL' 2>/dev/null || { echo "build.sh: $PY n'a pas Pillow (pip3 install Pillow)"; exit 1; }
exec "$PY" base/tools/build.py app "$@"
