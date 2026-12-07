# SPDX-License-Identifier: GPL-3.0-only
"""Conversion SoundFont -> banque d'appoint (tools/sf2_to_eas.py) sur des signaux et une SoundFont synthetiques."""
import json
import os
import struct
import zlib
import subprocess
import sys
import tempfile
import unittest

import numpy as np

HERE = os.path.dirname(os.path.abspath(__file__))
TOOLS = os.path.join(HERE, '..', '..', 'tools')
sys.path.insert(0, TOOLS)
import sf2_to_eas as s2e  # noqa: E402

SR = 22050


def sine(P, secs, sr=SR, amp=0.8, attack=0.02):
    n = int(secs * sr)
    x = amp * np.sin(2 * np.pi * np.arange(n) / P)
    a = int(attack * sr)
    x[:a] *= np.linspace(0, 1, a)
    return x


def mean_period(p):
    """periode moyenne par passages a zero montants (interpoles)"""
    s = np.nonzero((p[:-1] < 0) & (p[1:] >= 0))[0]
    z = s + (-p[s]) / (p[s + 1] - p[s])
    return (z[-1] - z[0]) / (len(z) - 1)


class Loop(unittest.TestCase):
    def check(self, P, ls, le, rate, loop_s, head_s=1.0):
        x = sine(P, 1.5)
        w = s2e.make_wave(x, SR, rate, ls, le, P, loop_s, head_s)
        self.assertIsNotNone(w.loop)
        self.assertLess(s2e.seam_excess(w.data, w.loop), 0.01)
        # accord : la periode jouee (ramenee a la frequence d'origine) est celle de la source, a 1 cent pres
        a, b = w.loop
        p = s2e.played(w.data, w.loop, a + 6 * (b - a))[a:]
        cents = 1200 * np.log2(mean_period(p) * SR / w.rate / P)
        self.assertLess(abs(cents), 1.0)
        return w

    def test_non_integer_period_long_sf2_loop(self):
        w = self.check(37.3, 6000, 6000 + 10000, SR, 0.25)
        a, b = w.loop
        self.assertGreater((b - a) / w.rate, 0.2)          # une boucle longue, pas 40 ms

    def test_non_integer_period_resampled(self):
        self.check(37.3, 6000, 6000 + 10000, 16000, 0.25)

    def test_misaligned_short_sf2_loop(self):
        w = self.check(51.77, 8000, 8000 + 1500, SR, 0.25)
        a, b = w.loop
        self.assertLessEqual(b - a, 1500)

    def test_full_attack_kept(self):
        P = 37.3
        x = sine(P, 1.5, attack=0.2)
        w = s2e.make_wave(x, SR, SR, 6000, 16000, P, 0.2, 1.0)
        # l'attaque (0,2 s) est rendue telle quelle (au pas de sortie pres : la boucle tombe sur un nombre entier
        # d'echantillons), sans coupe ni fondu
        n = 4000
        t = np.arange(64, n) * (SR / w.rate)
        ideal = 0.8 * np.sin(2 * np.pi * t / P) * np.minimum(1, t / (0.2 * SR))
        self.assertLess(float(np.max(np.abs(w.data[64:n] - ideal))), 2e-3)
        self.assertGreater(w.loop[0], 5900)

    def test_head_cut_still_seamless_and_in_tune(self):
        # attaque plafonnee a 50 ms alors que la boucle SoundFont commence a 0,5 s : raccord en fondu, en phase
        P = 37.3
        x = sine(P, 1.5)
        w = s2e.make_wave(x, SR, SR, 11025, 11025 + 8000, P, 0.2, 0.05)
        self.assertLess(w.loop[0], int(0.05 * SR) + 0.25 * SR)
        p = s2e.played(w.data, w.loop, w.loop[1] + 3 * (w.loop[1] - w.loop[0]))
        d2 = np.abs(np.diff(p, 2))
        self.assertLess(float(d2.max()), (2 * np.pi / P) ** 2 * 0.8 + 0.01)

    def test_tuning_measured(self):
        # l'echantillon est 10 cents trop haut par rapport a sa note declaree : correction de -10 cents
        P = 37.3
        x = sine(P, 1.5)
        w = s2e.make_wave(x, SR, SR, 6000, 16000, P * 2 ** (10 / 1200), 0.2, 1.0)
        self.assertAlmostEqual(w.info['accord_cents'], -10.0, delta=0.5)
        # le meme ecart deja compense par l'accord fin de la zone (FluidR3) : rien a corriger
        w = s2e.make_wave(x, SR, SR, 6000, 16000, P * 2 ** (10 / 1200), 0.2, 1.0, fine=-10)
        self.assertEqual(w.info['accord_cents'], 0.0)

    def test_guards_after_quantization(self):
        w = s2e.make_wave(sine(37.3, 1.5), SR, SR, 6000, 16000, 37.3, 0.2, 1.0)
        for mode in ('aucune', 'tpdf', 'ns'):
            q, peak = s2e.quantize(w.data, w.loop, 8, mode)
            a, b = w.loop
            self.assertEqual(q[b - 1], q[a - 1])
            self.assertEqual(q[b], q[a])
            self.assertLessEqual(int(np.max(np.abs(q))), 128)
            self.assertGreater(peak, 0.7)
        # marge pour le filtre d'EAS : la moitie de la pleine echelle, crete (donc gain de la region) doublee
        q, peak = s2e.quantize(w.data, w.loop, 8, 'aucune', scale=0.5)
        self.assertLessEqual(int(np.max(np.abs(q))), 64)
        self.assertGreater(peak, 1.4)


# --- une SoundFont minimale ---------------------------------------------------------------------------------------
def chunk(cid, data):
    return cid + struct.pack('<I', len(data)) + data + (b'\0' if len(data) & 1 else b'')


def lst(kind, body):
    return chunk(b'LIST', kind + body)


def make_sf2(path, bad=None):
    """programme 0 (GM 1) : trois zones de clavier (sinus) ; programme 80 (GM 81) : une zone (dents de scie douce)"""
    sr = 44100
    waves, shdr = [], []
    pos = 0
    def add(name, root, gen):
        nonlocal pos
        n = int(1.5 * sr)
        f = 440.0 * 2 ** ((root - 69) / 12)
        t = np.arange(n) / sr
        x = gen(f, t) * np.minimum(1, t / 0.01)
        q = np.round(x * 20000).astype('<i2')
        ls, le = pos + int(0.4 * sr), pos + int(0.4 * sr) + int(0.5 * sr) + 7   # boucle non alignee sur la periode
        shdr.append(struct.pack('<20sIIIIIBbHH', name.encode(), pos, pos + n, ls, le, sr, root, 0, 0, 1))
        waves.append(q.tobytes() + b'\0' * 92)
        pos += n + 46
    sinus = lambda f, t: np.sin(2 * np.pi * f * t)
    saw = lambda f, t: sum(np.sin(2 * np.pi * f * k * t) / k for k in range(1, 6)) * 0.6
    add('s48', 48, sinus)
    add('s64', 64, sinus)
    add('s84', 84, sinus)
    add('saw72', 72, saw)
    shdr.append(struct.pack('<20sIIIIIBbHH', b'EOS', 0, 0, 0, 0, 0, 0, 0, 0, 0))
    smpl = b''.join(waves)
    # instruments : 0 = trois zones, 1 = une zone
    igen, ibag, inst = [], [], []
    def izone(lo, hi, sid, root):
        ibag.append(struct.pack('<HH', len(igen), 0))
        igen.extend([struct.pack('<HH', 43, lo | hi << 8), struct.pack('<Hh', 54, 1), struct.pack('<Hh', 58, root),
                     struct.pack('<Hh', 53, sid)])
    inst.append(struct.pack('<20sH', b'trois', len(ibag)))
    izone(0, 56, 0, 48)
    izone(57, 76, 1, 64)
    izone(77, 127, 99 if bad == 'sample_id' else 2, 84)     # 99 : echantillon hors table
    inst.append(struct.pack('<20sH', b'scie', len(ibag)))
    izone(0, 127, 3, 72)
    inst.append(struct.pack('<20sH', b'EOI', len(ibag)))
    ibag.append(struct.pack('<HH', len(igen), 0))
    igen.append(struct.pack('<Hh', 0, 0))
    pgen, pbag, phdr = [], [], []
    for prog, ins in ((0, 0), (80, 1)):
        phdr.append(struct.pack('<20sHHHIII', b'p', prog, 0, len(pbag), 0, 0, 0))
        pbag.append(struct.pack('<HH', len(pgen), 0))
        pgen.append(struct.pack('<Hh', 41, ins))
    phdr.append(struct.pack('<20sHHHIII', b'EOP', 0, 0, len(pbag), 0, 0, 0))
    pbag.append(struct.pack('<HH', len(pgen), 0))
    pgen.append(struct.pack('<Hh', 0, 0))
    mod = struct.pack('<HHhHH', 0, 0, 0, 0, 0)
    ph = chunk(b'phdr', b''.join(phdr))
    if bad == 'huge_size':
        ph = ph[:4] + struct.pack('<I', 0xFFFFFFFF) + ph[8:]
    pdta = b''.join([ph, chunk(b'pbag', b''.join(pbag)), chunk(b'pmod', mod),
                     chunk(b'pgen', b''.join(pgen)), chunk(b'inst', b''.join(inst)), chunk(b'ibag', b''.join(ibag)),
                     chunk(b'imod', mod), chunk(b'igen', b''.join(igen)), chunk(b'shdr', b''.join(shdr))])
    body = b'sfbk' + lst(b'INFO', chunk(b'ifil', struct.pack('<HH', 2, 1)) + chunk(b'INAM', b'test\0\0')) + \
        lst(b'sdta', chunk(b'smpl', smpl)) + lst(b'pdta', pdta)
    data = b'RIFF' + struct.pack('<I', len(body)) + body
    if bad == 'truncated':
        data = data[:len(data) // 2]                     # coupe au milieu des echantillons
    with open(path, 'wb') as f:
        f.write(data)


class Malformed(unittest.TestCase):
    def check(self, bad):
        with tempfile.TemporaryDirectory() as d:
            sf = os.path.join(d, 't.sf2')
            make_sf2(sf, bad)
            r = subprocess.run([sys.executable, '-B', os.path.join(TOOLS, 'sf2_to_eas.py'), sf, '--programmes',
                                '1,81', '--budget', '30000', '--out-res', os.path.join(d, 'r.bin'),
                                '--sans-niveau'], capture_output=True, text=True)
        self.assertNotEqual(r.returncode, 0)
        self.assertNotIn('Traceback', r.stderr)
        self.assertIn('fichier SoundFont invalide', r.stderr)

    def test_huge_chunk_size(self):
        self.check('huge_size')

    def test_truncated_samples(self):
        self.check('truncated')

    def test_sample_index_out_of_range(self):
        self.check('sample_id')


class Filter(unittest.TestCase):
    """la marge sous le filtre d'EAS : mesuree par simulation (tools/bankmix/filtpeak.c), seulement si besoin"""
    def test_square_through_resonant_filter_needs_headroom(self):
        P = 64
        x = np.where((np.arange(SR) % P) < P // 2, 1.0, -1.0)
        q = np.round(x * 127).astype(np.int32)
        peak = s2e.filter_peak(q, (1001, 1001 + 10 * P), [(7000, 20, 1.0)])
        self.assertGreater(peak, 1.0)
        sc = s2e.filter_scale(q, (1001, 1001 + 10 * P), [(7000, 20, 1.0)])
        self.assertLess(sc, 1.0)
        q2 = np.round(x * 127 * sc).astype(np.int32)
        self.assertLessEqual(s2e.filter_peak(q2, (1001, 1001 + 10 * P), [(7000, 20, 1.0)]), 1.0)

    def test_smooth_sine_keeps_its_scale(self):
        # un sinus (110 Hz) bien sous la coupure (~465 Hz), a 0,9 de la pleine echelle : aucune marge prise
        q = np.round(np.sin(2 * np.pi * np.arange(SR) / 200.0) * 127 * 0.9).astype(np.int32)
        self.assertEqual(s2e.filter_scale(q, (1001, 1201), [(7000, 0, 1.0)]), 1.0)
        # a pleine echelle, la petite bosse du filtre d'EAS sous sa coupure (+0,2 dB) : juste ce qu'il faut
        q = np.round(np.sin(2 * np.pi * np.arange(SR) / 200.0) * 127).astype(np.int32)
        self.assertGreater(s2e.filter_scale(q, (1001, 1201), [(7000, 0, 1.0)]), 0.93)

    def test_interior_notes_are_simulated(self):
        # GeneralUser 61 : le debordement est a la note 48, ni aux extremes de la zone (0, 65) ni a sa racine (63)
        w = s2e.Wave(np.zeros(10), 11025.0, None)
        f = s2e.note_factors({'lo': 0, 'hi': 65, 'root': 63, 'scale': 100, 'tune_extra': 0}, w)
        self.assertTrue(any(abs(v - 2 ** ((48 - 63) / 12)) < 1e-9 for v in f))
        self.assertGreater(len(f), 20)

    def test_inaudible_filter_is_removed(self):
        # coupure (~2,6 kHz) au-dessus de tout ce que l'echantillon contient (4 kHz stocke : 2 kHz, a sa racine)
        art = ((32767,) * 4, (32767,) * 4, 0, 0, 949, 0, 0, 10000, 0, 0, 0)
        self.assertTrue(s2e.filter_inaudible(art, 4000.0, [1.0]))
        self.assertFalse(s2e.filter_inaudible(art, 4000.0, [1.0, 2.0]))      # une octave plus haut : 4 kHz
        self.assertFalse(s2e.filter_inaudible(art, 22050.0, [1.0]))

    def test_filter_dropped_by_choice(self):
        # --choix {"78": {"filtre": false}} : le filtre retire meme s'il s'entend (la marge qu'il impose disparait)
        art = ((32767,) * 4, (32767,) * 4, 0, 0, 949, 0, 0, 10000, 0, 0, 0)
        w = s2e.Wave(np.zeros(10), 22050.0, None)
        r = {'lo': 0, 'hi': 127, 'root': 60, 'scale': 100, 'tune_extra': 0}
        a, gone = s2e.region_filter(art, dict(r), w)
        self.assertTrue(a[7] and not gone)
        a, gone = s2e.region_filter(art, dict(r, sans_filtre=True), w)
        self.assertTrue(gone)
        self.assertEqual(a[7], 0)
        q = s2e.Quality(0.5, 2, {'filtre': False})
        self.assertFalse(q.filtre)
        self.assertNotEqual(q.key(), s2e.Quality(0.5, 2).key())


class Region(unittest.TestCase):
    def run_conv(self, d, extra):
        sf = os.path.join(d, 't.sf2')
        make_sf2(sf)
        res, rep = os.path.join(d, 'r.bin'), os.path.join(d, 'r.json')
        subprocess.run([sys.executable, os.path.join(TOOLS, 'sf2_to_eas.py'), sf, '--programmes', '1,81',
                        '--budget', '30000', '--out-res', res, '--report', rep] + extra, check=True,
                       capture_output=True, text=True)
        with open(res, 'rb') as f, open(rep) as g:
            return f.read(), json.load(g)

    def test_region_and_report(self):
        with tempfile.TemporaryDirectory() as d:
            data, rep = self.run_conv(d, ['--sans-niveau'])
        magic, length, crc, version, nprog = struct.unpack_from('<IIIHH', data)
        self.assertEqual((magic, version, nprog), (0x4B424D47, 2, 2))
        self.assertEqual(length, len(data))
        p1, p81 = rep['programmes']['1'], rep['programmes']['81']
        self.assertGreaterEqual(len(p1['zones']), 2)            # plusieurs zones si le budget le permet
        self.assertLessEqual(rep['octets_echantillons'], 30000)
        for z in p1['zones'] + p81['zones']:
            self.assertGreater(z['boucle_s'], 0.1)
            self.assertLess(z['saut_couture'], 0.01)

    def test_region_fits_its_place(self):
        # la place de la region (copie Sonivox comprise) est plus petite que budget + tables, pas de section
        # application : budget reduit
        with tempfile.TemporaryDirectory() as d:
            data, rep = self.run_conv(d, ['--sans-niveau', '--place', '36000', '--place-app', '0'])
            with open(os.path.join(d, 'r-app.bin'), 'rb') as f:
                app = f.read()
        self.assertLessEqual(len(data), 36000)
        self.assertEqual(len(app), 0)
        self.assertLess(rep['budget'], 30000)

    def test_samples_overflow_into_app_section(self):
        # version 2 : ce qui ne tient pas dans la region va dans la section application, budget inchange
        with tempfile.TemporaryDirectory() as d:
            data, rep = self.run_conv(d, ['--sans-niveau', '--place', '20000', '--place-app', '30000'])
            with open(os.path.join(d, 'r-app.bin'), 'rb') as f:
                app = f.read()
        self.assertLessEqual(len(data), 20000)
        self.assertGreater(len(app), 0)
        self.assertLessEqual(len(app), 30000)
        self.assertEqual(rep['budget'], 30000)
        self.assertEqual(rep['octets_app'], len(app))
        app_len, app_crc = struct.unpack_from('<II', data, 60)
        self.assertEqual((app_len, app_crc), (len(app), zlib.crc32(app)))

    def test_level_matched_to_sonivox(self):
        with tempfile.TemporaryDirectory() as d:
            data, rep = self.run_conv(d, [])
        for gm in ('1', '81'):
            p = rep['programmes'][gm]
            self.assertIn('ecart_rms_db', p)
            if not p.get('gain_plafonne'):
                self.assertLess(abs(p['ecart_rms_db']), 1.0, p)
            self.assertEqual(p['niveau'], 'OK' if abs(p['ecart_rms_db']) <= 2.0 else 'KO')
        self.assertEqual(rep['ko_niveau'], [g for g in (1, 81) if rep['programmes'][str(g)]['niveau'] == 'KO'])

    def test_level_verdict(self):
        # un gain qui devrait monter mais bute sur le maximum : KO, pas seulement signale
        self.assertEqual(s2e.level_verdict(-3.0, True), 'KO')
        self.assertEqual(s2e.level_verdict(-1.0, True), 'OK')
        self.assertEqual(s2e.level_verdict(None, True), 'KO')
        self.assertEqual(s2e.level_verdict(None, False), 'OK')
        self.assertEqual(s2e.level_verdict(2.5, False), 'KO')


class StereoPair(unittest.TestCase):
    """stereo_partner : la paire stereo d'une zone (gauche + droite, memes plages de notes et de velocites), par le lien
    de l'echantillon, ou par le type complementaire quand le lien manque (FluidR3_GM : Drawbar Organ, Synth Brass 2,
    Atmosphere ont des liens a 0, d'ou un son colle a gauche, issue #1)"""

    class FakeSF:
        def __init__(self, samples):
            # shdr : [8] = echantillon lie, [9] = type (1 mono, 2 droite, 4 gauche)
            self.shdr = [(b'', 0, 0, 0, 0, 0, 0, 0, link, typ) for link, typ in samples]

    @staticmethod
    def zone(sample, keys=(0, 127), vels=(0, 127), pan=0):
        return {s2e.G_SAMPLE: sample, s2e.G_KEYRANGE: keys, s2e.G_VELRANGE: vels, s2e.G_PAN: pan}

    def test_linked_pair(self):
        sf = self.FakeSF([(1, 4), (0, 2)])
        zones = [self.zone(0, pan=-500), self.zone(1, pan=500)]
        self.assertEqual(s2e.stereo_partner(sf, zones, 0), 1)
        self.assertEqual(s2e.stereo_partner(sf, zones, 1), 0)

    def test_broken_link_found_by_complementary_type(self):
        sf = self.FakeSF([(0, 4), (0, 2)])          # liens a 0 : seul le type dit gauche / droite
        zones = [self.zone(0, pan=-500), self.zone(1, pan=500)]
        self.assertEqual(s2e.stereo_partner(sf, zones, 0), 1)
        self.assertEqual(s2e.stereo_partner(sf, zones, 1), 0)

    def test_broken_link_pairs_by_velocity_layer(self):
        sf = self.FakeSF([(0, 4), (0, 2)])
        zones = [self.zone(0, vels=(65, 127)), self.zone(1, vels=(65, 127)), self.zone(0, vels=(0, 64)), self.zone(1, vels=(0, 64))]
        self.assertEqual(s2e.stereo_partner(sf, zones, 2), 3)

    def test_mono_and_other_ranges_not_paired(self):
        sf = self.FakeSF([(0, 1), (0, 4), (0, 2)])
        zones = [self.zone(0), self.zone(1, keys=(0, 59)), self.zone(2, keys=(60, 127))]
        self.assertIsNone(s2e.stereo_partner(sf, zones, 0))
        self.assertIsNone(s2e.stereo_partner(sf, zones, 1))

    def test_paired_zone_is_centred(self):
        """la paire gauche / droite de FluidR3 (pans -500 / +500) : la region convertie est au centre"""
        sf = self.FakeSF([(0, 4), (0, 2)])
        zones = [self.zone(0, pan=-500), self.zone(1, pan=500)]
        pj = s2e.stereo_partner(sf, zones, 0)
        self.assertIsNotNone(pj)
        self.assertEqual((zones[0][s2e.G_PAN] + zones[pj][s2e.G_PAN]) // 2, 0)


if __name__ == '__main__':
    unittest.main()
