#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""La banque d'appoint des 26 instruments (phase 4) : les etapes de tools/banque_appoint.sh.

    appoint.py params CHOIX.json SOURCE SORTIE.json        reglages de conversion d'une source (generaluser|fluidr3)
    appoint.py programmes CHOIX.json                       les numeros GM a remplacer (3,7,...)
    appoint.py revue RENDER_WAV DOSSIER GU.bin FL.bin VERDICTS.json
                     la revue d'ecoute : pour chaque programme, Sonivox puis GeneralUser puis FluidR3 (la phrase de
                     tools/make_demo_mid.py --revue, 3 octaves, chaque rendu seul dans un moteur neuf), un WAV et son
                     minutage (une ligne par programme : les trois temps, les verdicts automatiques, « Note : ») ;
                     verdicts de tools/check_instruments.py contre Sonivox sur la meme phrase
    appoint.py region CHOIX.json VERDICTS.json GU.bin FL.bin SORTIE.bin [--sf2-gu F --sf2-fl F] [--reconvertir]
                     la region du firmware selon les choix : SORTIE.bin et SORTIE-app.bin (tools/bankmix/pack.c),
                     programmes pris dans les candidates ; si le melange ne tient pas (ou avec --reconvertir : moins
                     de programmes que les candidates, le budget complet leur revient), chaque source est reconvertie
                     pour ses seuls programmes avec sa part du budget
    appoint.py finale RENDER_WAV DOSSIER REGION.bin
                     la revue finale : chaque programme remplace par REGION.bin, dans l'ordre, la phrase de revue
                     (5,25 s), revue-finale.wav et revue-finale-temps.txt (verdicts automatiques contre Sonivox)

choix-instruments.json : "choix" {GM: "auto" | "GU" | "FL" | "SONIVOX"} (auto : la candidate qui passe les controles,
GeneralUser si les deux passent, GeneralUser signalee si aucune) ; "generaluser" / "fluidr3" {GM: reglages de
tools/sf2_to_eas.py --choix}.
"""
import json
import os
import shutil
import struct
import subprocess
import sys
import tempfile
import wave
from concurrent.futures import ThreadPoolExecutor

import numpy as np

sys.dont_write_bytecode = True
HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.normpath(os.path.join(HERE, '..', '..'))
sys.path.insert(0, os.path.join(ROOT, 'tools'))
import check_instruments as ci  # noqa: E402
import make_demo_mid as mdm  # noqa: E402
import sf2_to_eas as s2e  # noqa: E402

SOURCES = {'GU': 'generaluser', 'FL': 'fluidr3'}
NOMS = {'GU': 'GeneralUser', 'FL': 'FluidR3', 'SONIVOX': 'Sonivox'}


def gm_names():
    text = open(os.path.join(ROOT, 'app', 'gm_names.h')).read()
    body = text[text.index('GM_PROGRAM[128]'):]
    body = body[body.index('{') + 1:body.index('};')]
    names = [s.split('"')[1] for s in body.split('",') if '"' in s]
    return names


def load(path):
    return json.load(open(path))


def programmes(choix):
    return sorted(int(k) for k in choix['choix'])


def app_path(res):
    return (res[:-4] if res.endswith('.bin') else res) + '-app.bin'


# ---------------------------------------------------------------------------------------------- la revue ---
def render(rw, mid, out, region=None):
    env = dict(os.environ)
    env.pop('BANKMIX', None)
    env.pop('BANKMIX_APP', None)
    if region:
        env['BANKMIX'] = os.path.abspath(region)
    subprocess.run([rw, mid, out], check=True, capture_output=True, env=env)
    x, sr = ci.read_wav(out)
    with wave.open(out, 'rb') as w:
        st = np.frombuffer(w.readframes(w.getnframes()), dtype='<i2').reshape(-1, 2)
    return x, st, sr


def clip(st, sr):
    """le clip de REVUE_LEN s, fondu de 50 ms a la fin (la queue coupee ne claque pas)"""
    n = int(round(mdm.REVUE_LEN * sr))
    c = np.zeros((n, 2), dtype=np.float64)
    m = min(n, len(st))
    c[:m] = st[:m]
    f = int(0.05 * sr)
    c[n - f:] *= np.linspace(1.0, 0.0, f)[:, None]
    return c


def tc(t):
    return '%d:%04.1f' % (int(t) // 60, t - 60 * (int(t) // 60))


def verdict_text(v):
    return v['verdict'] + (' (%s)' % ', '.join(v['raisons']) if v['raisons'] else '')


def cmd_revue(rw, outdir, gu, fl, verdicts_path, progs=None):
    progs = sorted(progs or [int(k) for k in load(gu[:-4] + '.json')['programmes']])   # (le rapport de conversion)
    names = gm_names()
    os.makedirs(outdir, exist_ok=True)
    with tempfile.TemporaryDirectory() as d:
        jobs = []
        for g in progs:
            mid = os.path.join(d, 'r%d.mid' % g)
            open(mid, 'wb').write(mdm.build_revue(g - 1))
            for key, reg in (('SONIVOX', None), ('GU', gu), ('FL', fl)):
                jobs.append((g, key, mid, os.path.join(d, 'r%d-%s.wav' % (g, key)), reg))
        with ThreadPoolExecutor(os.cpu_count() or 4) as ex:
            outs = list(ex.map(lambda j: render(rw, j[2], j[3], j[4]), jobs))
    res = {}
    for (g, key, _, _, _), o in zip(jobs, outs):
        res[(g, key)] = o
    sr = outs[0][2]
    pieces, lines, verdicts, t = [], [], {}, 0.0
    for g in progs:
        mono = {k: res[(g, k)][0] for k in ('SONIVOX', 'GU', 'FL')}
        n = int(round(mdm.REVUE_LEN * sr))
        ref = np.pad(mono['SONIVOX'], (0, max(0, n - len(mono['SONIVOX']))))[:n]
        v = {}
        for k in ('SONIVOX', 'GU', 'FL'):
            x = np.pad(mono[k], (0, max(0, n - len(mono[k]))))[:n]
            v[k] = ci.analyse(x, sr, [{'t': 0.0, 'nom': 'GM %d' % g, 'gm': g}], None if k == 'SONIVOX' else ref,
                              segment=mdm.REVUE_LEN, chord=mdm.REVUE_CHORD)[0]
        starts = {}
        for k in ('SONIVOX', 'GU', 'FL'):
            starts[k] = t
            pieces.append(clip(res[(g, k)][1], sr))
            t += mdm.REVUE_LEN
        verdicts[str(g)] = {'nom': names[g - 1], 'temps': {k: round(starts[k], 2) for k in starts},
                            'GU': v['GU'], 'FL': v['FL'], 'SONIVOX': v['SONIVOX']}
        lines.append('%3d  %-15s Sonivox %s   GU %s   FL %s   | GU %s ; FL %s | Note : ' % (
            g, names[g - 1], tc(starts['SONIVOX']), tc(starts['GU']), tc(starts['FL']),
            verdict_text(v['GU']), verdict_text(v['FL'])))
    allw = np.concatenate(pieces)
    wav = os.path.join(outdir, 'revue-remplacants.wav')
    with wave.open(wav, 'wb') as w:
        w.setnchannels(2)
        w.setsampwidth(2)
        w.setframerate(sr)
        w.writeframes(np.clip(np.round(allw), -32768, 32767).astype('<i2').tobytes())
    head = [
        'Revue des 26 instruments remplacés (fichier revue-remplacants.wav, %s)' % tc(len(allw) / sr),
        'Pour chaque programme : Sonivox (actuel), puis GeneralUser GS, puis FluidR3, %s s chacun : arpège do-mi-sol '
        'sur 3 octaves, do aigu tenu, accord tenu, 1 s de silence. Numéro = programme GM (1 à 128).'
        % ('%.2f' % mdm.REVUE_LEN).replace('.', ','),
        'Verdicts automatiques (tools/check_instruments.py, contre Sonivox sur la même phrase) : planéité de l\'accord '
        '<= 0,20 (sauf bruitages 97, 119, 122, 124), aucun clic, niveau à ±2 dB.',
        'Note : GU, FL, SONIVOX (garder l\'actuel), ou une remarque (voir LISEZMOI.txt).', '']
    open(os.path.join(outdir, 'revue-remplacants-temps.txt'), 'w').write('\n'.join(head + lines) + '\n')
    json.dump({'programmes': verdicts, 'fichier': wav}, open(verdicts_path, 'w'), indent=1, ensure_ascii=False)
    print('%s : %d programmes, %s' % (wav, len(progs), tc(len(allw) / sr)))
    for g in progs:
        vv = verdicts[str(g)]
        print('  %3d %-15s GU %-40s FL %s' % (g, vv['nom'], verdict_text(vv['GU']), verdict_text(vv['FL'])))


def cmd_finale(rw, outdir, region):
    """les remplacants retenus, dans l'ordre, chacun seul dans un moteur neuf (la phrase de revue)"""
    import identite
    progs = [p + 1 for p in identite.programmes(region)]
    names = gm_names()
    os.makedirs(outdir, exist_ok=True)
    with tempfile.TemporaryDirectory() as d:
        jobs = []
        for g in progs:
            mid = os.path.join(d, 'r%d.mid' % g)
            open(mid, 'wb').write(mdm.build_revue(g - 1))
            jobs.append((mid, os.path.join(d, 'r%d-s.wav' % g), None))
            jobs.append((mid, os.path.join(d, 'r%d-a.wav' % g), region))
        with ThreadPoolExecutor(os.cpu_count() or 4) as ex:
            outs = list(ex.map(lambda j: render(rw, j[0], j[1], j[2]), jobs))
    sr = outs[0][2]
    n = int(round(mdm.REVUE_LEN * sr))
    pieces, lines, t = [], [], 0.0
    for i, g in enumerate(progs):
        ref, rep = outs[2 * i][0], outs[2 * i + 1]
        ref = np.pad(ref, (0, max(0, n - len(ref))))[:n]
        x = np.pad(rep[0], (0, max(0, n - len(rep[0]))))[:n]
        v = ci.analyse(x, sr, [{'t': 0.0, 'nom': 'GM %d' % g, 'gm': g}], ref, segment=mdm.REVUE_LEN,
                       chord=mdm.REVUE_CHORD)[0]
        pieces.append(clip(rep[1], sr))
        lines.append('%3d  %-15s %s   %s' % (g, names[g - 1], tc(t), verdict_text(v)))
        t += mdm.REVUE_LEN
    allw = np.concatenate(pieces)
    wav = os.path.join(outdir, 'revue-finale.wav')
    with wave.open(wav, 'wb') as w:
        w.setnchannels(2)
        w.setsampwidth(2)
        w.setframerate(sr)
        w.writeframes(np.clip(np.round(allw), -32768, 32767).astype('<i2').tobytes())
    head = ['Revue finale : les %d instruments remplacés du firmware (fichier revue-finale.wav, %s)'
            % (len(progs), tc(len(allw) / sr)),
            'Chaque programme une fois, dans l\'ordre, %s s : arpège do-mi-sol sur 3 octaves, do aigu tenu, accord tenu, '
            '1 s de silence. Numéro = programme GM (1 à 128) ; temps de début ; verdict automatique contre Sonivox.'
            % ('%.2f' % mdm.REVUE_LEN).replace('.', ','), '']
    open(os.path.join(outdir, 'revue-finale-temps.txt'), 'w').write('\n'.join(head + lines) + '\n')
    print('%s : %d programmes, %s' % (wav, len(progs), tc(len(allw) / sr)))
    print('\n'.join(lines))


# -------------------------------------------------------------------------------------------- les choix ---
def decide(choix, verdicts):
    """-> {GM: ('GU' | 'FL' | 'SONIVOX', pourquoi)}"""
    out = {}
    for g in programmes(choix):
        c = str(choix['choix'].get(str(g), 'auto')).upper()
        if c in ('GU', 'FL', 'SONIVOX'):
            out[g] = (c, 'choix de l\'auteur')
            continue
        v = verdicts['programmes'].get(str(g))
        if v is None:
            out[g] = ('GU', 'pas de verdict : GeneralUser')
        elif v['GU']['verdict'] == 'OK':
            out[g] = ('GU', 'GU OK')
        elif v['FL']['verdict'] == 'OK':
            out[g] = ('FL', 'GU KO, FL OK')
        else:
            out[g] = ('GU', 'aucune candidate OK : GeneralUser par defaut, a trancher')
    return out


def mix(out, parts):
    """make_region.sh avec les places du firmware -> excedent (0 : ecrit)"""
    args = ['sh', os.path.join(ROOT, 'tools', 'bankmix', 'make_region.sh'), '--place', str(s2e.REGION_CAP),
            '--place-app', str(s2e.APP_CAP), out] + ['%s:%s' % (c, ','.join(map(str, gs))) for c, gs in parts if gs]
    r = subprocess.run(args, capture_output=True, text=True, cwd=ROOT,
                       env=dict(os.environ, BANKMIX_BUILD=os.path.join(ROOT, 'build', 'bankmix-appoint')))
    if r.returncode == 3 and 'excedent' in r.stdout:
        return int(r.stdout.split('excedent')[1].split()[0])
    if r.returncode:
        raise SystemExit('make_region.sh : %s%s' % (r.stdout, r.stderr))
    print(r.stdout.strip())
    return 0


def cmd_region(choix_path, verdicts_path, gu, fl, out, sf2, force=False):
    choix, verdicts = load(choix_path), load(verdicts_path)
    dec = decide(choix, verdicts)
    by = {k: [g for g in sorted(dec) if dec[g][0] == k] for k in ('GU', 'FL', 'SONIVOX')}
    for g in sorted(dec):
        print('  %3d %-8s %s' % (g, NOMS[dec[g][0]], dec[g][1]))
    if not by['GU'] and not by['FL']:
        raise SystemExit('aucun remplacant choisi')
    cand = {'GU': gu, 'FL': fl}
    tmp = out + '.tmp.bin'
    excess = 1 if force else mix(tmp, [(cand[k] + '.c', by[k]) for k in ('GU', 'FL')])
    if excess:
        # le melange ne tient pas : chaque source reconvertie pour ses seuls programmes, sa part du budget
        n = len(by['GU']) + len(by['FL'])
        budget = s2e.REGION_BUDGET
        work = os.path.join(ROOT, 'build', 'appoint', 'melange')
        os.makedirs(work, exist_ok=True)
        for attempt in range(3):
            print('%s : reconversion (budget %d)' % ('reconversion demandee' if force and not attempt else
                                                     'melange trop grand de %d octets' % excess, budget), flush=True)
            parts = []
            for k in ('GU', 'FL'):
                if not by[k]:
                    continue
                params = os.path.join(work, '%s-params.json' % k)
                json.dump({'programmes': choix.get(SOURCES[k], {})}, open(params, 'w'))
                res = os.path.join(work, '%s.bin' % k.lower())
                subprocess.run([sys.executable, '-I', os.path.join(ROOT, 'tools', 'sf2_to_eas.py'), sf2[k],
                                '--programmes', ','.join(map(str, by[k])), '--budget',
                                str(budget * len(by[k]) // n), '--place', '0', '--choix', params, '--out-res', res,
                                '--report', res[:-4] + '.json'], check=True, cwd=ROOT)
                parts.append((res + '.c', by[k]))
            excess = mix(tmp, parts)
            if not excess:
                break
            budget -= excess + 1024
        if excess:
            raise SystemExit('melange toujours trop grand (%d octets)' % excess)
    shutil.move(tmp, out)
    shutil.move(app_path(tmp), app_path(out))
    data = open(out, 'rb').read()
    app = open(app_path(out), 'rb').read()
    hdr = struct.unpack_from('<IIIHHIHHHHHHIIIIIIIII', data)
    smp = hdr[18] + hdr[19]
    rep = {'region': out, 'octets_region': len(data), 'octets_echantillons_region': hdr[18],
           'section_app': app_path(out), 'octets_app': len(app), 'octets_echantillons': smp,
           'par_instrument': round(smp / max(1, len(by['GU']) + len(by['FL']))),
           'choix': {str(g): {'source': dec[g][0], 'pourquoi': dec[g][1]} for g in sorted(dec)}}
    json.dump(rep, open(out[:-4] + '.json' if out.endswith('.bin') else out + '.json', 'w'), indent=1,
              ensure_ascii=False)
    print('%s : %d o (dont %d d\'echantillons), %s : %d o ; %d o d\'echantillons par instrument (%d remplaces : %d GU, '
          '%d FL ; %d gardes Sonivox)' % (out, len(data), hdr[18], app_path(out), len(app), rep['par_instrument'],
                                          len(by['GU']) + len(by['FL']), len(by['GU']), len(by['FL']),
                                          len(by['SONIVOX'])))


def main():
    a = sys.argv[1:]
    if not a:
        print(__doc__)
        return 2
    if a[0] == 'params':
        d = load(a[1]).get(a[2], {})
        json.dump({'programmes': d}, open(a[3], 'w'))
    elif a[0] == 'programmes':
        print(','.join(map(str, programmes(load(a[1])))))
    elif a[0] == 'revue':
        cmd_revue(a[1], a[2], a[3], a[4], a[5])
    elif a[0] == 'finale':
        cmd_finale(a[1], a[2], a[3])
    elif a[0] == 'region':
        sf2 = {}
        rest = a[6:]
        force = '--reconvertir' in rest
        rest = [x for x in rest if x != '--reconvertir']
        while rest:
            if rest[0] == '--sf2-gu':
                sf2['GU'] = rest[1]
            elif rest[0] == '--sf2-fl':
                sf2['FL'] = rest[1]
            rest = rest[2:]
        cmd_region(a[1], a[2], a[3], a[4], a[5], sf2, force)
    else:
        print(__doc__)
        return 2
    return 0


if __name__ == '__main__':
    sys.exit(main())
