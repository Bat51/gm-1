#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""Identite des programmes non remplaces (phase 4, Global Constraints du plan) : chaque programme GM que la banque
d'appoint ne liste pas, et la batterie, rendus SEULS dans un moteur neuf (un render_wav par rendu) sans puis avec la
banque d'appoint (region REGION.bin et sa section REGION-app.bin) : les WAV doivent etre identiques a l'octet. Les
programmes remplaces doivent, eux, sonner autrement (la redirection a bien eu lieu).

    tools/bankmix/identite.py RENDER_WAV REGION.bin        (RENDER_WAV : tools/render_wav/build.sh, banque du firmware)

La phrase : celle de tools/make_demo_mid.py --programmes (montee, note tenue, accord) ; la batterie : son groove.
Dans une demo enchainee la queue d'un remplacant deborde legitimement sur la suite : d'ou un rendu par programme.
"""
import os
import struct
import subprocess
import sys
import tempfile
from concurrent.futures import ThreadPoolExecutor

sys.dont_write_bytecode = True
sys.path.insert(0, os.path.join(os.path.dirname(os.path.abspath(__file__)), '..'))
import make_demo_mid as mdm  # noqa: E402

HDR = '<IIIHHIHHHHHHIIIIIIIII'           # bankmix_hdr_t (app/dsp/bankmix.h, version 2, 68 o)


def programmes(region):
    """les programmes MIDI rediriges par la region"""
    data = open(region, 'rb').read()
    h = struct.unpack_from(HDR, data)
    nprog, o_prog = h[4], h[12]
    return sorted(data[o_prog + 4 * i] for i in range(nprog))


def main():
    rw, region = sys.argv[1], os.path.abspath(sys.argv[2])
    listed = programmes(region)
    with tempfile.TemporaryDirectory() as d:
        jobs = []
        for p in range(128):
            mid = os.path.join(d, 'p%d.mid' % p)
            open(mid, 'wb').write(mdm.build_programmes([p])[0])
            jobs.append(('GM %d' % (p + 1), p, mid))
        mid = os.path.join(d, 'batterie.mid')
        open(mid, 'wb').write(mdm.build_batterie())
        jobs.append(('batterie', -1, mid))

        def render(job, with_region):
            name, p, mid = job
            out = mid[:-4] + ('-appoint' if with_region else '-sonivox') + '.wav'
            env = dict(os.environ)
            env.pop('BANKMIX', None)
            env.pop('BANKMIX_APP', None)
            if with_region:
                env['BANKMIX'] = region
            subprocess.run([rw, mid, out], check=True, capture_output=True, env=env)
            return open(out, 'rb').read()

        with ThreadPoolExecutor(os.cpu_count() or 4) as ex:
            a = list(ex.map(lambda j: render(j, False), jobs))
            b = list(ex.map(lambda j: render(j, True), jobs))
    same_bad, diff_bad = [], []
    for (name, p, _), x, y in zip(jobs, a, b):
        if p in listed:
            if x == y:
                same_bad.append(name)
        elif x != y:
            diff_bad.append(name)
    kept = len(jobs) - len(listed)
    print('identite : %d programmes non remplaces + batterie, %d identiques a l\'octet ; %d remplaces, %d differents'
          % (kept - 1, kept - len(diff_bad), len(listed), len(listed) - len(same_bad)))
    if diff_bad:
        print('DIFFERENTS (non remplaces) : %s' % ', '.join(diff_bad))
    if same_bad:
        print('INCHANGES (remplaces) : %s' % ', '.join(same_bad))
    return 1 if diff_bad or same_bad else 0


if __name__ == '__main__':
    sys.exit(main())
