#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""Controles automatiques des instruments remplaces (phase 4, banque d'appoint) sur un rendu WAV de tools/render_wav :
planeite spectrale de l'accord tenu (le bruit 8 bits, les grattements), clics (sauts isoles), ecart de niveau RMS avec
le rendu de reference (l'instrument Sonivox remplace, meme fichier MIDI), verdict OK / KO selon les seuils du plan
(docs/superpowers/plans/2026-11-24-gm1-phase4-banque-hybride.md, Global Constraints).

    python3 tools/check_instruments.py RENDU.wav MINUTAGE.txt [--ref REF.wav] [--out R.json]
                                       [--segment 6] [--accord 4.25,1.0]

MINUTAGE.txt : une ligne par instrument, « M:SS[.s] nom ... » ou « SECONDES nom ... », le programme donne par
« GM N » (numero 1..128), « programme N » (programme MIDI 0..127, la forme de tools/make_demo_mid.py --ordre) ou un
nombre juste apres le temps (numero GM, la forme de revue-128-instruments-temps.txt : « 0:04    2  Bright Piano ») ;
les lignes sans programme (batterie, commentaires) sont ignorees. Chaque instrument occupe son segment (jusqu'a la
ligne suivante, ou --segment secondes) ; l'accord tenu est a --accord DEBUT,DUREE secondes du debut du segment (la
phrase de tools/make_demo_mid.py : 8 croches, deux noires, une blanche, puis l'accord d'1 s a 4,25 s).

Mesures :
- planeite : moyenne geometrique / moyenne arithmetique du spectre d'AMPLITUDE (moyenne de Welch des puissances,
  Hann 2048 a 44,1 kHz, puis racine), bande 100 Hz - 11,025 kHz (la bande du moteur), sur l'accord tenu sans ses
  150 premieres ms. Bruit blanc ~0,9, sinus < 0,01. Etalonnee sur la revue des 128 instruments Sonivox du 24/11
  (revue-128-instruments-actuelle.wav) : mediane 0,108, 81 Square Lead 0,585 (les 0,10 / 0,54 de la spec) ; la
  planeite de puissance donnait 0,002 / 0,072, inutilisable avec le seuil de 0,20.
- clics : derivee seconde |x[n] - 2 x[n-1] + x[n-2]|, maximum par bloc d'1 ms ; un bloc est un clic s'il depasse de
  plus de 6 dB (x2) le maximum des 25 ms qui precedent ET des 25 ms qui suivent (bloc voisin exclu : une marche
  s'etale sur deux blocs), au-dessus d'un plancher de 0,003 (-50 dB pleine echelle). Hors attaques : 50 ms apres
  chaque montee d'enveloppe (RMS par 5 ms) de plus de 3 dB qui dure (les 20 ms suivantes restent au-dessus).
- ecart RMS : 20 log10(RMS rendu / RMS reference) sur le segment.
"""
import argparse
import json
import math
import re
import sys
import wave

import numpy as np

FLAT_MAX = 0.20                       # planeite de l'accord tenu
RMS_MAX_DB = 2.0                      # ecart de niveau avec l'instrument Sonivox remplace
NOISES = {97, 119, 122, 124}          # bruitages (GM) : pas de seuil de planeite
CLICK_RATIO = 2.0                     # 6 dB
CLICK_FLOOR = 0.003
NEIGH = 25                            # ms de voisinage de chaque cote : plus qu'une periode de la note la plus grave
                                      # (40 Hz) ; avec 10 ms, l'arete de chaque periode d'un tuba (note 36, 15 ms)
                                      # passait pour un clic

def read_wav(path):
    """-> (mono float -1..1, frequence)"""
    with wave.open(path, 'rb') as w:
        if w.getsampwidth() != 2:
            raise SystemExit('%s : WAV 16 bits attendu' % path)
        n, ch, sr = w.getnframes(), w.getnchannels(), w.getframerate()
        x = np.frombuffer(w.readframes(n), dtype='<i2').astype(np.float64) / 32768.0
    return x.reshape(-1, ch).mean(axis=1), sr


def flatness(x, sr, fmin=100.0, fmax=11025.0):
    nfft = 2048 if sr > 30000 else 1024
    hop = nfft // 2
    if len(x) < nfft:
        x = np.concatenate([x, np.zeros(nfft - len(x))])
    win = np.hanning(nfft)
    frames = [x[i:i + nfft] * win for i in range(0, len(x) - nfft + 1, hop)]
    p = np.mean([np.abs(np.fft.rfft(f)) ** 2 for f in frames], axis=0)
    f = np.arange(len(p)) * sr / nfft
    p = np.sqrt(p[(f >= fmin) & (f <= fmax)])          # le spectre d'amplitude (cf. la mesure du 24/11)
    if p.max() <= 0:
        return 0.0
    p = p + p.max() * 1e-15
    return float(np.exp(np.mean(np.log(p))) / np.mean(p))


def _onsets(x, sr):
    """les debuts d'attaque (indices) : l'enveloppe RMS par 5 ms monte de plus de 3 dB et y reste 20 ms"""
    fr = max(1, int(0.005 * sr))
    n = len(x) // fr
    if n < 2:
        return []
    env = np.sqrt(np.mean(x[:n * fr].reshape(n, fr) ** 2, axis=1)) + 1e-6
    out = []
    for i in range(1, n):
        prev = env[max(0, i - 4):i].max()
        nxt = env[i:i + 4]
        if env[i] > 1.41 * prev and nxt.min() > 1.2 * prev:
            out.append(i * fr)
    return out


def find_clicks(x, sr):
    """les instants (s) des sauts isoles, hors attaques"""
    d = np.zeros(len(x))
    d[2:] = np.abs(x[2:] - 2 * x[1:-1] + x[:-2])
    bl = max(1, int(0.001 * sr))
    n = len(d) // bl
    if n < 3:
        return []
    bm = d[:n * bl].reshape(n, bl).max(axis=1)
    excl = np.zeros(n, dtype=bool)
    for o in _onsets(x, sr):
        excl[max(0, o // bl - 2):o // bl + int(0.05 * sr) // bl + 1] = True
    out = []
    for i in range(n):
        if excl[i] or bm[i] < CLICK_FLOOR:
            continue
        before = bm[max(0, i - NEIGH - 1):max(0, i - 1)]
        after = bm[i + 2:i + NEIGH + 2]
        ref = max(before.max() if len(before) else 0.0, after.max() if len(after) else 0.0)
        if bm[i] > CLICK_RATIO * ref:
            j = i * bl + int(np.argmax(d[i * bl:(i + 1) * bl]))
            t = j / sr
            if not out or t - out[-1] > 0.003:      # une marche : deux blocs voisins, un seul clic
                out.append(round(t, 4))
    return out


def rms(x):
    return float(np.sqrt(np.mean(x * x))) if len(x) else 0.0


def rms_gap_db(x, ref):
    return 20 * math.log10(max(rms(x), 1e-12) / max(rms(ref), 1e-12))


def parse_minutage(text):
    out = []
    for line in text.splitlines():
        m = re.match(r'\s*(?:(\d+):(\d+(?:\.\d+)?)|(\d+(?:\.\d+)?))\s+(.*)$', line)
        if not m:
            continue
        t = int(m.group(1)) * 60 + float(m.group(2)) if m.group(1) is not None else float(m.group(3))
        rest = m.group(4)
        g = re.search(r'\bGM\s+(\d+)', rest)
        p = re.search(r'\bprogramme\s+(\d+)', rest)
        n = re.match(r'(\d+)\s', rest + ' ')
        gm = int(g.group(1)) if g else (int(p.group(1)) + 1 if p else (int(n.group(1)) if n else None))
        if gm is not None and not 1 <= gm <= 128:
            gm = None
        out.append({'t': float(t), 'nom': rest.strip(), 'gm': gm})
    return out


def verdict(gm, flat, clicks, gap):
    """-> ('OK' | 'KO', [raisons])"""
    why = []
    if gm not in NOISES and flat is not None and flat > FLAT_MAX:
        why.append('planeite %.2f > %.2f' % (flat, FLAT_MAX))
    if clicks:
        why.append('%d clic(s)' % len(clicks))
    if gap is not None and abs(gap) > RMS_MAX_DB:
        why.append('niveau %+.1f dB' % gap)
    return ('KO' if why else 'OK'), why


def analyse(x, sr, entries, ref=None, segment=6.0, chord=(4.25, 1.0)):
    res = []
    for i, e in enumerate(entries):
        if e['gm'] is None:
            continue
        t0 = e['t']
        t1 = entries[i + 1]['t'] if i + 1 < len(entries) else t0 + segment
        a, b = int(t0 * sr), min(len(x), int(t1 * sr))
        seg = x[a:b]
        ca = int((t0 + chord[0] + 0.15) * sr)
        cb = min(b, int((t0 + chord[0] + chord[1] - 0.05) * sr))
        flat = flatness(x[ca:cb], sr) if cb - ca > 1024 else None
        clicks = [round(t0 + c, 4) for c in find_clicks(seg, sr)]
        gap = rms_gap_db(seg, ref[a:b]) if ref is not None else None
        v, why = verdict(e['gm'], flat, clicks, gap)
        res.append({'gm': e['gm'], 'nom': e['nom'], 't': t0,
                    'planeite': None if flat is None else round(flat, 4),
                    'clics': clicks, 'ecart_rms_db': None if gap is None else round(gap, 2),
                    'rms_db': round(20 * math.log10(max(rms(seg), 1e-12)), 2),
                    'verdict': v, 'raisons': why})
    return res


def main():
    ap = argparse.ArgumentParser(description=__doc__.split('\n')[0])
    ap.add_argument('rendu')
    ap.add_argument('minutage')
    ap.add_argument('--ref', help='rendu de reference (banque Sonivox), meme MIDI')
    ap.add_argument('--out', help='ecrit le JSON dans ce fichier (sinon sur la sortie)')
    ap.add_argument('--segment', type=float, default=6.0, help='duree du dernier segment (s)')
    ap.add_argument('--accord', default='4.25,1.0', help='DEBUT,DUREE de l\'accord tenu dans le segment (s)')
    a = ap.parse_args()
    x, sr = read_wav(a.rendu)
    ref = None
    if a.ref:
        ref, sr2 = read_wav(a.ref)
        if sr2 != sr:
            raise SystemExit('frequences differentes')
        if len(ref) < len(x):
            ref = np.concatenate([ref, np.zeros(len(x) - len(ref))])
    chord = tuple(float(v) for v in a.accord.split(','))
    res = analyse(x, sr, parse_minutage(open(a.minutage).read()), ref, a.segment, chord)
    out = {'rendu': a.rendu, 'ref': a.ref, 'seuils': {'planeite': FLAT_MAX, 'ecart_rms_db': RMS_MAX_DB,
                                                     'clic_db': 6, 'bruitages': sorted(NOISES)},
           'instruments': res, 'ko': [r['gm'] for r in res if r['verdict'] == 'KO']}
    s = json.dumps(out, indent=1, ensure_ascii=False)
    if a.out:
        open(a.out, 'w').write(s + '\n')
    else:
        print(s)
    return 0


if __name__ == '__main__':
    sys.exit(main())
