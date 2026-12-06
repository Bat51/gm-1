#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""La section application de la banque d'appoint (app/dsp/bankmix_app.c) en C : bankmix_app[] (alignee sur 4) et
bankmix_app_len, depuis res/bankmix-app.bin (tools/banque_appoint.sh). Lance par la construction (fm1.toml gen).

    tools/bankmix/gen_app.py ENTREE.bin SORTIE.h
"""
import sys


def main():
    src, dst = sys.argv[1], sys.argv[2]
    data = open(src, 'rb').read()
    n = len(data)
    body = data + b'\0' * ((-n) % 4 or (4 if n == 0 else 0))    # (jamais vide : un tableau de taille nulle)
    rows = ',\n'.join(','.join(str(b) for b in body[i:i + 32]) for i in range(0, len(body), 32))
    text = ('/* genere par tools/bankmix/gen_app.py depuis %s : ne pas modifier */\n#pragma once\n'
            'const uint8_t bankmix_app[%d] __attribute__((aligned(4))) = {\n%s};\n'
            'const uint32_t bankmix_app_len = %du;\n' % (src, len(body), rows, n))
    try:
        if open(dst).read() == text:
            return 0
    except OSError:
        pass
    open(dst, 'w').write(text)
    return 0


if __name__ == '__main__':
    sys.exit(main())
