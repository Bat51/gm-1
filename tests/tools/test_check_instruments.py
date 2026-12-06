# SPDX-License-Identifier: GPL-3.0-only
"""Controles automatiques des instruments (tools/check_instruments.py) sur des signaux synthetiques."""
import json
import os
import subprocess
import sys
import tempfile
import unittest
import wave

import numpy as np

HERE = os.path.dirname(os.path.abspath(__file__))
TOOLS = os.path.join(HERE, '..', '..', 'tools')
sys.path.insert(0, TOOLS)
import check_instruments as ci  # noqa: E402

SR = 44100


def tone(f, secs, amp=0.3, sr=SR):
    t = np.arange(int(secs * sr)) / sr
    return amp * np.sin(2 * np.pi * f * t)


def harmonic(f0, secs, amp=0.3, sr=SR, n=8):
    t = np.arange(int(secs * sr)) / sr
    return sum(amp / k * np.sin(2 * np.pi * f0 * k * t + k) for k in range(1, n + 1))


def piano(secs, sr=SR, seed=1):
    """une attaque de piano : silence, marteau (bruit bref), harmoniques qui decroissent"""
    rng = np.random.default_rng(seed)
    pre = np.zeros(int(0.3 * sr))
    n = int(secs * sr)
    t = np.arange(n) / sr
    body = sum(0.5 / k * np.exp(-t * (2 + k)) * np.sin(2 * np.pi * 261.6 * k * t) for k in range(1, 12))
    ham = np.zeros(n)
    m = int(0.004 * sr)
    ham[:m] = rng.standard_normal(m) * 0.2 * np.exp(-np.arange(m) / (0.001 * sr))
    return np.concatenate([pre, body + ham])


def write_wav(path, x, sr=SR):
    q = np.clip(np.round(x * 32767), -32768, 32767).astype('<i2')
    st = np.repeat(q, 2)
    with wave.open(path, 'wb') as w:
        w.setnchannels(2)
        w.setsampwidth(2)
        w.setframerate(sr)
        w.writeframes(st.tobytes())


class Flatness(unittest.TestCase):
    def test_white_noise_is_flat(self):
        x = np.random.default_rng(0).standard_normal(SR) * 0.2
        self.assertGreater(ci.flatness(x, SR), 0.5)

    def test_sine_is_not_flat(self):
        self.assertLess(ci.flatness(tone(440, 1.0), SR), 0.05)

    def test_harmonic_chord_is_not_flat(self):
        x = harmonic(130.8, 1.0) + harmonic(164.8, 1.0) + harmonic(196.0, 1.0)
        self.assertLess(ci.flatness(x, SR), 0.05)


class Clicks(unittest.TestCase):
    def test_click_in_sustained_tone_is_found(self):
        x = harmonic(220, 2.0, amp=0.2)
        i = int(1.234 * SR)
        x[i] += 0.15
        c = ci.find_clicks(x, SR)
        self.assertTrue(any(abs(t - 1.234) < 0.005 for t in c), c)

    def test_loop_seam_step_is_found(self):
        x = harmonic(220, 2.0, amp=0.2)
        x[int(0.8 * SR):] += 0.05        # une marche : la couture d'une boucle mal faite
        c = ci.find_clicks(x, SR)
        self.assertTrue(any(abs(t - 0.8) < 0.005 for t in c), c)

    def test_clean_tone_has_no_click(self):
        self.assertEqual(ci.find_clicks(harmonic(220, 2.0, amp=0.2), SR), [])

    def test_piano_attack_is_not_a_click(self):
        self.assertEqual(ci.find_clicks(piano(2.0), SR), [])

    def test_noise_is_not_a_click(self):
        x = np.random.default_rng(3).standard_normal(2 * SR) * 0.1
        self.assertEqual(ci.find_clicks(x, SR), [])


class Rms(unittest.TestCase):
    def test_gap_in_db(self):
        x = harmonic(220, 1.0)
        self.assertAlmostEqual(ci.rms_gap_db(0.5 * x, x), -6.02, places=1)
        self.assertAlmostEqual(ci.rms_gap_db(x, x), 0.0, places=6)


class Minutage(unittest.TestCase):
    def test_parse_demo_order(self):
        txt = ('Ordre des instruments\nChaque phrase : ...\n\n'
               '0:00  Piano acoustique (Acoustic Grand), programme 0\n'
               '0:06  Lead carre (Square Lead), programme 80\n'
               '0:12  Batterie GM (canal 10) : groove\n')
        m = ci.parse_minutage(txt)
        self.assertEqual([(e['t'], e['gm']) for e in m], [(0.0, 1), (6.0, 81), (12.0, None)])

    def test_parse_gm_numbers_and_seconds(self):
        m = ci.parse_minutage('12.5  Rain, GM 97\n0:04    2  Bright Piano\n')
        self.assertEqual([(e['t'], e['gm']) for e in m], [(12.5, 97), (4.0, 2)])


class Verdict(unittest.TestCase):
    def test_thresholds(self):
        self.assertEqual(ci.verdict(81, 0.10, [], 1.0)[0], 'OK')
        self.assertEqual(ci.verdict(81, 0.30, [], 1.0)[0], 'KO')
        self.assertEqual(ci.verdict(81, 0.10, [1.0], 1.0)[0], 'KO')
        self.assertEqual(ci.verdict(81, 0.10, [], 2.5)[0], 'KO')
        self.assertEqual(ci.verdict(81, 0.10, [], None)[0], 'OK')
        # bruitages : la planeite n'est pas jugee
        self.assertEqual(ci.verdict(97, 0.80, [], 0.5)[0], 'OK')
        self.assertEqual(ci.verdict(122, 0.80, [2.0], 0.5)[0], 'KO')


class Cli(unittest.TestCase):
    def test_end_to_end(self):
        seg = 6.0
        good = np.zeros(int(2 * seg * SR))
        ref = np.zeros_like(good)
        # deux phrases : un accord propre a 4,25-5,25 s ; le second porte un clic dans son accord
        for j in range(2):
            o = int((j * seg + 0.25) * SR)
            ph = harmonic(261.6, 5.0, amp=0.15) + harmonic(329.6, 5.0, amp=0.15)
            ph[-int(0.05 * SR):] *= np.linspace(1, 0, int(0.05 * SR))      # relache
            good[o:o + len(ph)] += ph
            ref[o:o + len(ph)] += ph * 10 ** (-1 / 20)       # la reference est 1 dB plus basse
        good[int((seg + 4.8) * SR)] += 0.3
        with tempfile.TemporaryDirectory() as d:
            w, r, m = (os.path.join(d, n) for n in ('rendu.wav', 'ref.wav', 'minutage.txt'))
            write_wav(w, good)
            write_wav(r, ref)
            with open(m, 'w') as f:
                f.write('0:00  Lead, GM 81\n0:06  Orgue, GM 17\n')
            out = subprocess.run([sys.executable, os.path.join(TOOLS, 'check_instruments.py'), w, m, '--ref', r],
                                 capture_output=True, text=True, check=True).stdout
            res = json.loads(out)
        self.assertEqual([e['gm'] for e in res['instruments']], [81, 17])
        a, b = res['instruments']
        self.assertEqual(a['verdict'], 'OK', a)
        self.assertAlmostEqual(a['ecart_rms_db'], 1.0, delta=0.1)
        self.assertLess(a['planeite'], 0.2)
        self.assertEqual(b['verdict'], 'KO', b)
        self.assertTrue(b['clics'])


if __name__ == '__main__':
    unittest.main()
