#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""Convertit une SoundFont 2 en instruments Sonivox EAS : soit la region de la banque d'appoint du firmware (phase 4,
app/dsp/bankmix.h, quelques programmes GM qui remplacent ceux de Sonivox), soit une banque EAS complete (le format de
app/dsp/eas/wt_200k_G.c, pour l'ecoute comparative du spike banques).

    python3 -I tools/sf2_to_eas.py BANQUE.sf2 --programmes 3,7,81 --budget 440000 --out-res REGION.bin
                                   --report RAPPORT.json [--choix CHOIX.json] [--sans-niveau] [--quantif aucune]
                                   [--place 282592] [--place-app 180000]
    python3 -I tools/sf2_to_eas.py BANQUE.sf2 SORTIE.c [--budget 390000] [--bits 8|16] [--gain 1.0] [--report R.txt]

Banque d'appoint (--programmes, numeros GM 1..128) : chaque programme a sa part du budget (octets d'echantillons de la
region, garde de 4 o et alignement compris ; --choix peut la changer) ; la banque EAS des seuls programmes demandes
est ecrite a cote de la region (REGION.bin.c), puis tools/bankmix/make_region.sh la recopie a la suite de Sonivox :
REGION.bin (la region de ressources, --place octets au plus) et REGION-app.bin (la section de la zone application,
version 2 : les echantillons qui ne tiennent pas dans la region, --place-app octets au plus). Si tout ne tient pas, le
budget est reduit de l'excedent et la conversion refaite.
Le niveau est ensuite egalise avec l'instrument Sonivox remplace : rendu de la meme phrase (tools/make_demo_mid.py
--programmes) par tools/render_wav avec et sans la region, ecart RMS corrige sur le gain des regions du programme,
deux passes au plus (--sans-niveau : pas de rendu, gains de la SoundFont). Rapport JSON par programme : zones de
clavier, frequence, octets, attaque, boucle (duree, periodes, correlation, saut a la couture), accord corrige, gain,
ecart RMS final.

--choix (JSON) : {"81": {"zones": 3, "budget": 20000, "boucle_s": 0.3, "attaque_s": 0.4, "frequence": 16000,
"quantif": "ns", "gain_db": 1.5, "bruit": true, "accord": false, "filtre": false}} (cles : numeros GM ; toutes
facultatives ; "bruit" : bruitage, boucle sans periode ; "accord" : false = pas de correction d'accord mesuree ;
"filtre" : false = filtre SF2 retire, pour un remplacant trop faible dont le gain est au maximum).

Ce que le moteur impose (lu dans app/dsp/eas, cf. eas_wtsynth.c, eas_wtengine.c, eas_voicemgt.c) et les choix faits :

- Une seule region par note : VMStartNote prend la PREMIERE region dont la plage contient la note (pas de couches,
  pas de plages de velocite). Donc, par programme, une partition du clavier : pour chaque note on garde la zone SF2
  qui couvre la velocite de reference 100 (une seule couche de velocite) ; deux zones qui se chevauchent (couches) :
  une paire stereo L/R est mixee en mono, sinon on garde la plus forte (attenuation la plus faible).
- Zones de clavier : au plus N echantillons distincts par programme, choisis regulierement le long du clavier ;
  chaque note prend la zone gardee la plus proche (le moteur transpose). N et les durees sont cherches ensemble :
  le plus de zones possible tant que la qualite (attaque, boucle) reste au-dessus d'un plancher.
- Echantillons a la frequence du moteur (22 050 Hz) au plus. Reechantillonnage par sinc fenetre (Blackman), avec
  filtre anti-repliement, evalue a des instants quelconques (le fondu et le saut d'attaque sont faits pendant le
  reechantillonnage, sans arrondi a l'echantillon).
- Boucles (make_wave) : la periode exacte est MESUREE sur la boucle SoundFont (correlation a k periodes, k grand :
  precision ~1/1000 d'echantillon), la boucle fait un nombre entier k de periodes (k * periode, reel) et le pas de
  reechantillonnage est choisi pour qu'elle tombe sur un nombre entier d'echantillons de sortie : pas d'ecart d'accord
  (le spike arrondissait la boucle a l'echantillon source : jusqu'a ~8 cents sur une boucle courte). Sa position est
  cherchee par correlation de la forme d'onde autour des points de boucle de la SoundFont ; la couture est un fondu
  enchaine sur ~40 ms (a gain constant si les deux bords sont correles, a puissance constante sinon), en phase
  puisque la boucle fait k periodes exactes. Longueur visee : 0,06 a 0,56 s selon le budget (le spike : 15 a 40 ms,
  ce qui s'entendait comme une perturbation reguliere), jamais plus que la boucle SoundFont.
- Attaque : gardee entiere (tout ce qui precede la boucle) si le budget le permet ; sinon coupee et raccordee en
  fondu a la boucle par un saut d'un nombre entier de periodes (en phase). Son qui decroit vers une boucle de fin
  (piano...) : boucle prise au point de coupe, sa decroissance aplanie, et rendue par l'enveloppe EG1.
- Accord : l'ecart entre la periode mesuree et la note declaree (racine + correction SF2) est corrige s'il est
  franc (correlation > 0,9, 1 a 50 cents).
- Profondeur : le build du firmware est en 8 bits (eas_options.h : _8_BIT_SAMPLES). Chaque echantillon est
  normalise a la pleine echelle (baisse juste de ce qu'il faut s'il passe par le filtre d'EAS, dont la sortie
  deborde sinon : crete simulee avec les coefficients du moteur, filter_scale) ; son niveau d'origine va dans le gain de la region (Q15). Quantification : 'aucune' (arrondi,
  par defaut), 'ns' (erreur reinjectee au premier ordre, bruit pousse vers l'aigu) ou 'tpdf' (dither triangulaire).
  Mesure du 24/11 (6 programmes GeneralUser, planeite du rendu) : 'aucune' 0,4 a 0,7 point sous 'ns' et 'tpdf' ;
  l'essentiel du souffle 8 bits vient d'ailleurs : boucle 8 a 18 dB sous la crete de l'attaque (resolution
  perdue) et echantillons a 11 kHz dont l'interpolation lineaire du moteur replie le bruit entre 5,5 et 11 kHz.
- Articulations (par region, evaluees a la note centrale de la region) : enveloppe de volume SF2 -> EG1 (attaque
  lineaire, decroissance et relache exponentielles par bloc de 128 echantillons a 22 050 Hz ; 100 dB par duree SF2 ;
  delay et hold ignores ; keynumToVolEnvDecay applique a la note centrale) ; enveloppe de modulation -> EG2 (lineaire)
  vers la hauteur et le filtre ; un seul LFO : le vibrato SF2 s'il module la hauteur, sinon le LFO de modulation
  (hauteur, volume) ; filtre passe-bas seulement si la coupure SF2 est sous ~3,5 kHz (au-dessus, le filtre EAS, borne
  a fs/6 = 3,7 kHz, assombrirait le son) ; Q : 1 cran EAS par 1,5 dB ; pan SF2 -> -63..63 ; attenuation initiale
  SF2 x 0,4 (comme FluidSynth, pour lequel ces banques sont reglees) ; exclusiveClass -> groupe de touches EAS.
- Ignores : modulateurs SF2 (y compris velocite -> filtre), effets (le moteur a ses envois CC91/CC93), banques GS
  autres que 0 (melodique) et 128 programme 0 (batterie), velocite fixe, note fixe.
- Region v2 : les echantillons remplissent la region, puis la section de la zone application (le partage est fait
  par le packer, tools/bankmix/pack.c, echantillon par echantillon).
"""
import argparse
import json
import math
import os
import struct
import subprocess
import sys
import tempfile

import numpy as np

ENGINE_RATE = 22050
BLOCK_RATE = ENGINE_RATE / 128.0          # les enveloppes et le LFO d'EAS avancent par bloc
REF_VEL = 100
WAVE_PAD = 4                              # BANKMIX_WAVE_PAD (app/dsp/bankmix.h) : garde recopiee apres un echantillon
ROOT = os.path.normpath(os.path.join(os.path.dirname(os.path.abspath(__file__)), '..'))

# generateurs SF2
G_START, G_END, G_LSTART, G_LEND, G_START_C = 0, 1, 2, 3, 4
G_MODLFO_PITCH, G_VIBLFO_PITCH, G_MODENV_PITCH, G_FC, G_Q = 5, 6, 7, 8, 9
G_MODLFO_FC, G_MODENV_FC, G_END_C, G_MODLFO_VOL = 10, 11, 12, 13
G_PAN = 17
G_DELAY_MODLFO, G_FREQ_MODLFO, G_DELAY_VIBLFO, G_FREQ_VIBLFO = 21, 22, 23, 24
G_DELAY_MODENV, G_ATT_MODENV, G_HOLD_MODENV, G_DEC_MODENV, G_SUS_MODENV, G_REL_MODENV = 25, 26, 27, 28, 29, 30
G_DELAY_VOLENV, G_ATT_VOLENV, G_HOLD_VOLENV, G_DEC_VOLENV, G_SUS_VOLENV, G_REL_VOLENV = 33, 34, 35, 36, 37, 38
G_KEY_VOLDEC = 40
G_INSTRUMENT, G_KEYRANGE, G_VELRANGE, G_LSTART_C = 41, 43, 44, 45
G_ATTEN, G_LEND_C, G_COARSE, G_FINE, G_SAMPLE, G_MODES, G_SCALE, G_EXCL, G_ROOT = 48, 50, 51, 52, 53, 54, 56, 57, 58

DEFAULTS = {G_FC: 13500, G_SCALE: 100, G_ROOT: -1,
            G_DELAY_MODLFO: -12000, G_DELAY_VIBLFO: -12000,
            G_DELAY_MODENV: -12000, G_ATT_MODENV: -12000, G_HOLD_MODENV: -12000, G_DEC_MODENV: -12000,
            G_REL_MODENV: -12000, G_DELAY_VOLENV: -12000, G_ATT_VOLENV: -12000, G_HOLD_VOLENV: -12000,
            G_DEC_VOLENV: -12000, G_REL_VOLENV: -12000}
RANGE_GENS = (G_KEYRANGE, G_VELRANGE)
NOT_ADDITIVE = (G_INSTRUMENT, G_SAMPLE, G_KEYRANGE, G_VELRANGE, G_MODES, G_EXCL, G_ROOT, 46, 47,
                G_START, G_END, G_LSTART, G_LEND, G_START_C, G_END_C, G_LSTART_C, G_LEND_C)
NOISES = {97, 119, 122, 124}              # bruitages GM (numeros 1..128) : boucles sans periode


# --------------------------------------------------------------------------------------------------------------
# lecture SF2
# --------------------------------------------------------------------------------------------------------------
def bad_sf2(why):
    """arret propre sur une SoundFont malformee (donnees non fiables : jamais de trace Python)"""
    return SystemExit('sf2_to_eas: fichier SoundFont invalide : %s' % why)


class SF2:
    """lecture d'une SoundFont 2, entierement verifiee a l'ouverture : tailles de chunk bornees par leur parent,
    profondeur de LIST bornee, chaque index (sac, generateur, instrument, echantillon) et chaque echantillon dans
    sa table ; tout defaut -> SystemExit('sf2_to_eas: fichier SoundFont invalide : ...')"""
    MAX_DEPTH = 8

    def __init__(self, path):
        try:
            with open(path, 'rb') as f:
                data = f.read()
        except OSError as e:
            raise bad_sf2('%s (%s)' % (path, e.strerror))
        try:
            self._parse(data)
        except SystemExit:
            raise
        except (struct.error, ValueError, KeyError, IndexError, TypeError) as e:
            raise bad_sf2('%s (%s)' % (type(e).__name__, e))

    def _parse(self, data):
        if len(data) < 12 or data[:4] != b'RIFF' or data[8:12] != b'sfbk':
            raise bad_sf2('pas une SoundFont 2 (en-tete RIFF sfbk)')
        self.chunks = {}
        end = min(len(data), 8 + struct.unpack_from('<I', data, 4)[0])
        self._walk(data, 12, end, 0)
        for cid in (b'smpl', b'phdr', b'pbag', b'pgen', b'inst', b'ibag', b'igen', b'shdr'):
            if cid not in self.chunks:
                raise bad_sf2('chunk %s absent' % cid.decode())
        smpl = self.chunks[b'smpl']
        self.smpl = np.frombuffer(data, dtype='<i2', count=smpl[1] // 2, offset=smpl[0]).astype(np.float64) / 32768.0
        self.raw = data
        self.phdr = self._recs(b'phdr', '<20sHHHIII')
        self.pbag = self._recs(b'pbag', '<HH')
        self.pgen = self._recs(b'pgen', '<Hh')
        self.inst = self._recs(b'inst', '<20sH')
        self.ibag = self._recs(b'ibag', '<HH')
        self.igen = self._recs(b'igen', '<Hh')
        self.shdr = self._recs(b'shdr', '<20sIIIIIBbHH')
        self._check()

    def _walk(self, d, a, b, depth):
        if depth > self.MAX_DEPTH:
            raise bad_sf2('LIST imbriquees sur plus de %d niveaux' % self.MAX_DEPTH)
        while a + 8 <= b:
            cid, size = d[a:a + 4], struct.unpack_from('<I', d, a + 4)[0]
            size = min(size, b - (a + 8))                  # bornee par le parent
            if cid == b'LIST':
                if size < 4:
                    raise bad_sf2('LIST trop courte')
                self._walk(d, a + 12, a + 8 + size, depth + 1)
            else:
                self.chunks[cid] = (a + 8, size)
            a += 8 + size + (size & 1)

    def _recs(self, cid, fmt):
        off, size = self.chunks[cid]
        n = struct.calcsize(fmt)
        return [struct.unpack_from(fmt, self.raw, off + i * n) for i in range(size // n)]

    def _check(self):
        """chaque index dans sa table, chaque echantillon dans smpl"""
        def need(ok, why):
            if not ok:
                raise bad_sf2(why)
        for name, t in (('phdr', self.phdr), ('pbag', self.pbag), ('pgen', self.pgen), ('inst', self.inst),
                        ('ibag', self.ibag), ('igen', self.igen), ('shdr', self.shdr)):
            need(len(t) >= 1, 'table %s vide (sans son enregistrement final)' % name)
        def bags(hdr, bag_i, bags_t, gens_t, name):
            for i in range(len(hdr) - 1):
                need(hdr[i][bag_i] <= hdr[i + 1][bag_i] <= len(bags_t) - 1,
                     '%s %d : sacs %d..%d hors de la table (%d)' % (name, i, hdr[i][bag_i], hdr[i + 1][bag_i],
                                                                   len(bags_t)))
            for i in range(len(bags_t) - 1):
                need(bags_t[i][0] <= bags_t[i + 1][0] <= len(gens_t),
                     'sac %s %d : generateurs hors de la table' % (name, i))
        bags(self.phdr, 3, self.pbag, self.pgen, 'preset')
        bags(self.inst, 1, self.ibag, self.igen, 'instrument')
        for i, (oper, amt) in enumerate(self.pgen):
            if oper == G_INSTRUMENT:
                need(0 <= amt < len(self.inst) - 1, 'preset : instrument %d hors de la table (%d)' % (
                    amt, len(self.inst) - 1))
        for i, (oper, amt) in enumerate(self.igen):
            if oper == G_SAMPLE:
                need(0 <= amt < len(self.shdr) - 1, 'instrument : echantillon %d hors de la table (%d)' % (
                    amt, len(self.shdr) - 1))
        n = len(self.smpl)
        for i, h in enumerate(self.shdr[:-1]):
            if h[9] & 0x8000:                               # echantillon en ROM : pas dans smpl, jamais lu
                continue
            need(h[1] <= h[2] <= n, 'echantillon %d : %d..%d hors des %d points de smpl' % (i, h[1], h[2], n))

    @staticmethod
    def _gens(genlist, a, b):
        g = {}
        for oper, amt in genlist[a:b]:
            if oper in RANGE_GENS:
                lo, hi = amt & 0xFF, (amt >> 8) & 0xFF
                g[oper] = (lo, hi)
            else:
                g[oper] = amt
        return g

    def _zones(self, bags, gens, a, b, terminal):
        """les zones (dict de generateurs) d'un preset / instrument : (globale, [locales])"""
        zs = []
        for i in range(a, b):
            g0, g1 = bags[i][0], bags[i + 1][0]
            zs.append(self._gens(gens, g0, g1))
        glob = {}
        if zs and terminal not in zs[0]:
            glob = zs.pop(0)
        return glob, [z for z in zs if terminal in z]

    def preset_zones(self, bank, prog):
        """zones finales (instrument + preset) du preset : liste de dict de generateurs resolus"""
        for i, p in enumerate(self.phdr[:-1]):
            if p[1] == prog and p[2] == bank:
                break
        else:
            return None
        pglob, pzones = self._zones(self.pbag, self.pgen, self.phdr[i][3], self.phdr[i + 1][3], G_INSTRUMENT)
        out = []
        for pz in pzones:
            pg = dict(pglob)
            pg.update(pz)
            ii = pg[G_INSTRUMENT]
            iglob, izones = self._zones(self.ibag, self.igen, self.inst[ii][1], self.inst[ii + 1][1], G_SAMPLE)
            for iz in izones:
                ig = dict(DEFAULTS)
                ig.update(iglob)
                ig.update(iz)
                kr = _isect(ig.get(G_KEYRANGE, (0, 127)), pg.get(G_KEYRANGE, (0, 127)))
                vr = _isect(ig.get(G_VELRANGE, (0, 127)), pg.get(G_VELRANGE, (0, 127)))
                if kr is None or vr is None:
                    continue
                z = dict(ig)
                for k, v in pg.items():
                    if k in NOT_ADDITIVE:
                        continue
                    z[k] = z.get(k, DEFAULTS.get(k, 0)) + v
                z[G_KEYRANGE], z[G_VELRANGE] = kr, vr
                out.append(z)
        return out


def _isect(a, b):
    lo, hi = max(a[0], b[0]), min(a[1], b[1])
    return (lo, hi) if lo <= hi else None


def tc_sec(tc):
    return 0.0 if tc <= -12000 else 2.0 ** (tc / 1200.0)


# --------------------------------------------------------------------------------------------------------------
# reglages selon la qualite q
# --------------------------------------------------------------------------------------------------------------
class Quality:
    """les reglages de reduction : splits (echantillons distincts par programme) et q (0 = minimum, 1 = genereux)
    pour toutes les durees et la frequence plafond ; over : forcages par programme (--choix)"""
    def __init__(self, q, splits, over=None):
        over = over or {}
        self.q = q
        self.splits = splits
        self.pre = over.get('attaque_s', 0.03 + 0.8 * q)          # attaque gardee avant la boucle (s)
        self.loop = over.get('boucle_s', 0.06 + 0.5 * q)          # longueur de boucle visee (s)
        self.shot = over.get('non_boucle_s', 0.25 + 1.5 * q)      # non boucles melodiques (s)
        self.drum = 0.08 + 0.6 * q                                # percussions (s), x2,5 pour les cymbales
        self.rate = over.get('frequence', ENGINE_RATE * (0.5 + 0.5 * min(1.0, q / 0.15)))   # frequence plafond
        self.noise = bool(over.get('bruit', False))
        self.tune = over.get('accord', True)
        self.filtre = bool(over.get('filtre', True))              # False : filtre SF2 retire (region_filter)

    def key(self):
        return (round(self.q, 6), self.splits, self.pre, self.loop, self.shot, self.rate, self.noise, self.tune,
                self.filtre)

    def __str__(self):
        return ('q=%.3f : %d echantillons max par programme, attaque %.3f s, boucle %.3f s, non boucles %.2f s, '
                'percussions %.2f s, frequence max %d Hz' % (self.q, self.splits, self.pre, self.loop, self.shot,
                                                          self.drum, self.rate))


CYMBALS = {49, 51, 52, 53, 55, 57, 59}


# --------------------------------------------------------------------------------------------------------------
# selection des zones par programme
# --------------------------------------------------------------------------------------------------------------
def zone_sample(sf, z):
    """l'echantillon d'une zone avec ses decalages : (start, end, ls, le, rate, pitch, corr, type, link) ;
    debut / fin hors de smpl (decalages de la zone) : SoundFont invalide"""
    name, st, en, ls, le, rate, pitch, corr, link, stype = sf.shdr[z[G_SAMPLE]]
    st += z.get(G_START, 0) + 32768 * z.get(G_START_C, 0)
    en += z.get(G_END, 0) + 32768 * z.get(G_END_C, 0)
    ls += z.get(G_LSTART, 0) + 32768 * z.get(G_LSTART_C, 0)
    le += z.get(G_LEND, 0) + 32768 * z.get(G_LEND_C, 0)
    if not (0 <= st < en <= len(sf.smpl)) or not 1000 <= rate <= 384000:
        raise bad_sf2('echantillon %d : %d..%d a %d Hz (smpl : %d points)' % (z[G_SAMPLE], st, en, rate,
                                                                               len(sf.smpl)))
    return st, en, ls, le, rate, pitch, corr, stype, link


def pick_zones(sf, zones):
    """par note 0..127, la zone a jouer (index dans zones) ou None ; mixe les paires stereo"""
    per_key = [None] * 128
    for k in range(128):
        cands = [i for i, z in enumerate(zones)
                 if z[G_KEYRANGE][0] <= k <= z[G_KEYRANGE][1] and z[G_VELRANGE][0] <= REF_VEL <= z[G_VELRANGE][1]]
        if not cands:   # rien a 100 : la couche la plus proche
            cands = [i for i, z in enumerate(zones) if z[G_KEYRANGE][0] <= k <= z[G_KEYRANGE][1]]
            if cands:
                dv = lambda i: min(abs(zones[i][G_VELRANGE][0] - REF_VEL), abs(zones[i][G_VELRANGE][1] - REF_VEL))
                best = min(dv(i) for i in cands)
                cands = [i for i in cands if dv(i) == best]
        if not cands:
            continue
        per_key[k] = min(cands, key=lambda i: (zones[i].get(G_ATTEN, 0), i))
    return per_key


def stereo_partner(sf, zones, i):
    """la zone partenaire d'une paire stereo (memes plages, echantillon lie), ou None. Lien absent ou faux (FluidR3_GM :
    Drawbar Organ, Synth Brass 2, Atmosphere ont des liens a 0) : la zone de memes plages dont l'echantillon est du type
    complementaire (gauche 4 / droite 2) ; sans cela, la moitie gauche seule restait, son pan colle a gauche"""
    z = zones[i]
    s = sf.shdr[z[G_SAMPLE]]
    t = s[9] & 0x0F
    if t not in (2, 4):
        return None
    same = [j for j, y in enumerate(zones)
            if j != i and y[G_KEYRANGE] == z[G_KEYRANGE] and y[G_VELRANGE] == z[G_VELRANGE]]
    for j in same:
        if zones[j][G_SAMPLE] == s[8]:
            return j
    for j in same:
        if sf.shdr[zones[j][G_SAMPLE]][9] & 0x0F == (2 if t == 4 else 4):
            return j
    return None


def reduce_splits(zones, per_key, nmax, dur):
    used = sorted(set(i for i in per_key if i is not None),
                  key=lambda i: (zones[i][G_KEYRANGE][0] + zones[i][G_KEYRANGE][1]))
    if len(used) <= nmax:
        return per_key
    # les candidates : pas les echantillons minuscules (bouche-trous des extremes du clavier, cycles uniques)
    med = float(np.median([dur(i) for i in used]))
    cand = [i for i in used if dur(i) >= 0.2 * med] or used
    # aux quantiles (i + 0,5) / nmax : pas les zones extremes du clavier
    keep = sorted(set(cand[int((i + 0.5) * len(cand) / nmax)] for i in range(min(nmax, len(cand)))))
    out = [None] * 128
    for k in range(128):
        if per_key[k] is None:
            continue
        if per_key[k] in keep:
            out[k] = per_key[k]
            continue
        def dist(i):
            lo, hi = zones[i][G_KEYRANGE]
            return 0 if lo <= k <= hi else (lo - k if k < lo else k - hi)
        out[k] = min(keep, key=lambda i: (dist(i), i))
    return out


# --------------------------------------------------------------------------------------------------------------
# traitement des echantillons
# --------------------------------------------------------------------------------------------------------------
def half_width(step):
    return int(math.ceil(12 / (min(1.0, 1.0 / step) * 0.94)))


def interp(x, t, step=1.0):
    """x aux instants t (reels, en echantillons de x) par sinc fenetre (Blackman) ; anti-repliement pour un
    reechantillonnage de pas step > 1 ; zeros hors de x"""
    t = np.asarray(t, dtype=np.float64)
    fc = min(1.0, 1.0 / step) * 0.94
    half = half_width(step)
    base = np.floor(t).astype(np.int64)
    frac = t - base
    out = np.zeros(len(t))
    xp = np.concatenate([np.zeros(half + 1), x, np.zeros(half + 2)])
    for k in range(-half, half + 1):
        d = frac - k
        w = 0.42 + 0.5 * np.cos(np.pi * d / (half + 1)) + 0.08 * np.cos(2 * np.pi * d / (half + 1))
        out += xp[np.clip(base + k + half + 1, 0, len(xp) - 1)] * (fc * np.sinc(fc * d) * w)
    return out


def resample(x, step, n_out):
    """y[n] = x(n * step)"""
    return interp(x, np.arange(n_out) * step, step)


def fade(n, correlated):
    """les poids (sortant, entrant) d'un fondu enchaine de n echantillons : a gain constant pour deux signaux en
    phase (pas de bosse), a puissance constante sinon (pas de creux)"""
    w = (np.arange(n) + 0.5) / n
    if correlated:
        b = 0.5 - 0.5 * np.cos(np.pi * w)
        return 1 - b, b
    return np.cos(w * np.pi / 2), np.sin(w * np.pi / 2)


def xfade(a, b):
    wa, wb = fade(len(a), False)
    return a * wa + b * wb


def rms_db(x):
    return 20 * math.log10(max(1e-9, float(np.sqrt(np.mean(x * x))) if len(x) else 1e-9))


def rolloff_rate(x, sr):
    """la frequence d'echantillonnage qui garde 99,9 % de l'energie du debut de l'echantillon (11 025 Hz au moins)"""
    seg = x[:min(len(x), sr // 2)]
    if len(seg) < 64:
        return sr
    p = np.abs(np.fft.rfft(seg * np.hanning(len(seg)))) ** 2
    c = np.cumsum(p)
    if c[-1] <= 0:
        return sr
    f = np.searchsorted(c, 0.999 * c[-1]) * sr / (2.0 * (len(p) - 1))
    return max(11025.0, min(float(sr), 2.3 * f))


def _ncorr(a, b):
    return float(np.dot(a, b) / (np.sqrt(np.dot(a, a) * np.dot(b, b)) + 1e-12))


def local_period(x, pos, P):
    """la periode locale autour de pos (autocorrelation sur ~3 periodes, +-8 %, interpolation parabolique)"""
    w = int(3 * P)
    lags = np.arange(max(2, int(P * 0.92)), int(P * 1.08) + 2)
    if pos < 0 or pos + w + lags[-1] + 1 >= len(x):
        return P
    a = x[pos:pos + w]
    c = np.array([_ncorr(a, x[pos + l:pos + l + w]) for l in lags])
    i = int(np.argmax(c))
    if 0 < i < len(c) - 1:
        d = c[i - 1] - 2 * c[i] + c[i + 1]
        return lags[i] + (0.5 * (c[i - 1] - c[i + 1]) / d if d < 0 else 0)
    return float(lags[i])


def measure_period(x, a, b, P0):
    """la periode de x sur [a, b) pres de P0 : (periode, correlation). Correlation entre le debut de la plage et
    son decalage de k periodes, k croissant (4, 16, 64...) : chaque niveau affine le precedent (precision ~ 1/k).
    On garde le dernier niveau encore bien correle (> 0,8) ; correlation < 0,5 : son sans periode stable"""
    if P0 < 2 or b - a < 3 * P0:
        return float(P0), 0.0
    pos = range(a, max(a + 1, b - int(4 * P0) - 2), max(int(P0), (b - a) // 8 or 1))
    P = float(np.median([local_period(x, p, P0) for p in pos]))
    W = int(max(2 * P, min(2048, (b - a) // 3)))
    maxlag = b - a - W
    best_p, best_c = P, _ncorr(x[a:a + W], x[a + int(round(P)):a + int(round(P)) + W]) if maxlag > P else 0.0
    k = 4
    kmax = int(maxlag / P) if maxlag > 0 else 0
    while kmax >= 1:
        kk = min(k, kmax)
        lag0 = kk * P
        d = max(2.0, min(0.45 * P, 0.01 * lag0 + 2))
        lags = np.arange(max(1, int(lag0 - d)), min(maxlag, int(lag0 + d) + 1) + 1)
        if len(lags) < 3:
            break
        ref = x[a:a + W]
        c = np.array([_ncorr(ref, x[a + l:a + l + W]) for l in lags])
        i = int(np.argmax(c))
        lf = float(lags[i])
        if 0 < i < len(c) - 1:
            dd = c[i - 1] - 2 * c[i] + c[i + 1]
            if dd < 0:
                lf += 0.5 * (c[i - 1] - c[i + 1]) / dd
        if c[i] < 0.8 and kk > 4:
            break
        P = lf / kk
        best_p, best_c = P, float(c[i])
        if kk == kmax:
            break
        k *= 4
    return best_p, best_c


def place_loop(x, lo, hi, Lsrc, P, W, span_max):
    """la fin e (entiere) d'une boucle de Lsrc echantillons (reel) dans [lo, hi] : la plus semblable a ce qui precede
    son debut sur W echantillons (la zone du fondu), de preference tot (attaque plus courte). -> (e, correlation)"""
    e_min = int(math.ceil(max(lo + Lsrc, Lsrc + W + 1)))
    e_max = int(hi)
    if e_min >= e_max:
        e = max(e_max, int(math.ceil(Lsrc + W + 1)))
        cands = [e]
    else:
        span = min(e_max - e_min, int(max(span_max, 6 * P)))
        stp = max(1, int(P / 4) if P else 8, span // 300)
        cands = list(range(e_min, e_min + span + 1, stp))
    W = int(max(8, W))
    best, be = -9.0, cands[0]
    for e in cands:
        if e > len(x):
            continue
        a = x[e - W:e]
        t = np.arange(e - W, e) - Lsrc
        i0 = np.floor(t).astype(np.int64)
        f = t - i0
        b = x[np.clip(i0, 0, len(x) - 1)] * (1 - f) + x[np.clip(i0 + 1, 0, len(x) - 1)] * f
        c = _ncorr(a, b) - 0.05 * (e - cands[0]) / max(1, cands[-1] - cands[0])
        if c > best:
            best, be = c, e
    return be, max(-1.0, best)


def decay_of(x, sr, t0, t1, tail_db):
    """la decroissance de l'enveloppe de x apres t0 (jusqu'a t1, 2 s au plus) : (pente dB/s positive, palier dB <= 0
    relatif au niveau en t0). Ajustement lineaire en dB par trames de 20 ms, sans les 50 premieres ms (transitoire)
    ni ce qui est deja au palier"""
    fr = max(32, int(0.02 * sr))
    t1 = min(t1, len(x), t0 + 2 * sr)
    n = (t1 - t0) // fr
    if n < 4:
        return 0.0, min(0.0, tail_db if tail_db is not None else 0.0)
    env = np.array([rms_db(x[t0 + i * fr:t0 + (i + 1) * fr]) for i in range(n)])
    rel = env - env[0]
    tt = np.arange(n) * fr / sr
    floor = (tail_db if tail_db is not None else -100.0) + 3.0
    sel = (tt >= 0.05) & (rel > max(floor, -70.0))
    if sel.sum() < 3:
        return 0.0, min(0.0, tail_db if tail_db is not None else 0.0)
    slope = -float(np.polyfit(tt[sel], rel[sel], 1)[0])
    tail = -100.0 if tail_db is None else tail_db
    return max(0.0, slope), min(0.0, tail)


class Wave:
    """un echantillon traite : data (-1..1, gardes comprises), rate (Hz), loop (loopStart, loopEnd EAS) ou None,
    decay (None ou (pente dB/s, palier dB) pour EG1), how (texte), info (mesures pour le rapport)"""
    def __init__(self, data, rate, loop, decay=None, how='', info=None):
        self.data, self.rate, self.loop, self.decay, self.how = data, rate, loop, decay, how
        self.info = info or {}


def played(data, loop, n):
    """les n premiers echantillons que le moteur lit (EAS, eas_wtengine.c : boucle data[loopStart-1 : loopEnd-1])"""
    if loop is None:
        return np.asarray(data[:n])
    a, b = loop[0] - 1, loop[1] - 1
    if n <= b:
        return np.asarray(data[:n])
    reps = int(math.ceil((n - b) / (b - a)))
    return np.concatenate([data[:b]] + [data[a:b]] * reps)[:n]


def seam_excess(data, loop):
    """la discontinuite a la couture : derivee seconde a la couture moins son maximum ailleurs dans la boucle
    (fraction de la pleine echelle du signal normalise)"""
    a, b = loop[0] - 1, loop[1] - 1
    L = b - a
    p = played(np.asarray(data) / (np.max(np.abs(data)) or 1.0), loop, b + 3 * L)
    d2 = np.abs(np.diff(p, 2))
    seam = [b - 2, b - 1, b, b + L - 2, b + L - 1, b + L]
    mask = np.ones(len(d2), dtype=bool)
    mask[:a] = False
    mask[seam] = False
    others = d2[mask]
    return float(max(0.0, d2[seam].max() - (others.max() if len(others) else 0.0)))


def true_period(period, ls, le):
    """la periode deduite de la boucle SoundFont : elle en contient un nombre entier (si elle est bien faite)"""
    if period < 2 or le - ls < period * 0.8:
        return period
    m = max(1, int(round((le - ls) / period)))
    p = (le - ls) / m
    return p if abs(p / period - 1) < 0.03 else period


def make_wave(x, sr, rate, ls, le, p_nom, loop_s, head_s, noisy=False, tune=True, period=None, fine=0.0):
    """un echantillon boucle de la boucle SoundFont [ls, le) de x (frequence sr) : frequence de sortie ~rate, boucle
    de ~loop_s s en un nombre entier de periodes (p_nom : periode declaree, en echantillons de x ; 0 : sans hauteur),
    attaque gardee jusqu'a head_s s. period : (periode, correlation) deja mesurees ; fine : accord fin (cents) que la
    SoundFont applique deja a cette zone (FluidR3 y compense le desaccord de ses echantillons). -> Wave"""
    ls, le = int(ls), int(le)
    info = {}
    pitched = p_nom >= 2 and not noisy
    P, conf = period if period is not None else (measure_period(x, ls, le, p_nom) if pitched else (0.0, 0.0))
    if pitched and conf < 0.5:
        # pas de periode mesurable (boucle de quelques periodes, son inharmonique, ensemble) : celle que la boucle
        # SoundFont contient un nombre entier de fois, sinon la periode declaree ; pas de correction d'accord
        P = true_period(p_nom, ls, le)
    cents = 0.0
    if pitched and tune and conf > 0.9:
        c = 1200 * math.log2(P / p_nom) - fine     # l'ecart qui reste apres l'accord fin de la SoundFont
        if 1.0 <= abs(c) <= 50.0:
            cents = c
    info.update(periode=round(P, 4), correlation_periode=round(conf, 3), accord_cents=round(cents, 2))
    L_sf = le - ls
    Lt = loop_s * sr
    Hc = head_s * sr
    xf_s = 0.04 if pitched else 0.08
    decay = None
    jump = ls > Hc + 64
    lo, hi = float(ls), float(le)
    how = 'attaque entiere'
    if jump:
        c = int(0.03 * sr)
        lvl_cut = rms_db(x[max(0, int(Hc) - c):int(Hc)])
        lvl_loop = rms_db(x[ls:le])
        if lvl_loop < lvl_cut - 6:
            # son qui decroit vers une boucle de fin : nouvelle boucle juste avant la coupe, decroissance par EG1
            decay = decay_of(x, sr, int(Hc), ls, lvl_loop - lvl_cut)
            jump = False
            L_sf = 0.6 * Hc
            lo, hi = Hc - L_sf, Hc
            how = 'boucle au point de coupe + decroissance'
        else:
            how = 'attaque raccourcie'
    if pitched:
        k = max(1, min(max(1, int(L_sf / P + 1e-6)), int(round(Lt / P))))
        Lsrc = k * P
    else:
        k = 0
        Lsrc = float(max(16, int(min(Lt, L_sf))))
    Ln = max(16, int(round(Lsrc * rate / sr)))
    step = Lsrc / Ln
    cx = int(max(1, min(xf_s * sr / step, Ln // 3)))
    cxs = cx * step
    e, corr = place_loop(x, max(lo, cxs + 1), hi, Lsrc, P if pitched else 0, cxs, 0.15 * sr)
    s = e - Lsrc
    if jump:
        D = round((s - Hc) / P) * P if pitched else s - Hc
        cut = s - D
    else:
        D, cut = 0.0, s
    a = max(1, int(round(cut / step)))
    s = a * step + D                              # le debut de boucle, a un pas de sortie entier
    xs = x
    if decay is not None:                         # la decroissance aplanie dans la boucle (EG1 la refait)
        h = Lsrc / 2
        sl = (rms_db(x[int(s + h):int(s + Lsrc)]) - rms_db(x[int(s):int(s + h)])) / h
        if sl < 0:
            t0 = s - cxs
            g = np.ones(len(x))
            idx = np.arange(len(x))
            g[idx >= t0] = 10 ** (-sl * np.minimum(idx[idx >= t0] - t0, Lsrc + cxs) / 20)
            xs = x * g
    n = a + Ln
    idx = np.arange(n)
    v = idx * step
    y = interp(xs, np.where(idx < a, v, v + D), step)
    correlated = pitched and corr > 0.7
    if jump:
        cj = int(min(0.02 * sr / step, a // 2))
        if cj > 0:
            j = np.arange(a - cj, a)
            wa, wb = fade(cj, pitched)
            y[j] = wa * y[j] + wb * interp(xs, v[j] + D, step)
    j = np.arange(a + Ln - cx, a + Ln)
    wa, wb = fade(cx, correlated)
    y[j] = wa * y[j] + wb * interp(xs, v[j] + D - Lsrc, step)
    data = np.concatenate([y, y[a:a + 2]])
    loop = (a + 1, a + Ln + 1)
    info.update(attaque_s=round(a * step / sr, 4), boucle_s=round(Lsrc / sr, 4), periodes=k,
                correlation_couture=round(corr, 3), fondu_s=round(cxs / sr, 4),
                saut_couture=round(seam_excess(data, loop), 5))
    return Wave(data, sr / step, loop, decay, how, info)


def make_shot(x, sr, rate, cap_s, cls=None):
    """un echantillon non boucle : silence final retire, coupe a cap_s avec un fondu de sortie ; une cymbale trop
    longue devient une boucle de bruit au point de coupe, sa queue rendue par EG1"""
    x = x.copy()
    pk = np.max(np.abs(x)) if len(x) else 0
    if pk > 0:
        x = x[:np.nonzero(np.abs(x) > pk / 400)[0][-1] + 1]
    cap = int(cap_s * sr)
    how = 'tel quel'
    if len(x) > cap:
        if cls == 'cym' and cap > int(0.1 * sr):
            L = min(max(int(0.06 * sr), cap // 4), cap // 2)
            w = make_wave(x, sr, rate, cap - L, cap, 0, L / sr, cap_s, noisy=True)
            w.decay = decay_of(x, sr, cap, len(x), None)
            w.how = 'boucle de bruit + decroissance'
            return w
        x = x[:cap]
        f = int(min(0.03 * sr, cap // 4))
        x[-f:] *= np.cos(np.linspace(0, np.pi / 2, f))
        how = 'coupe + fondu'
    step = sr / rate
    n = max(2, int(len(x) / step))
    y = resample(x, step, n)
    y[-1] = 0
    return Wave(y, sr / step, None, None, how, {'duree_s': round(n / (sr / step), 4)})


def quantize(data, loop, bits, mode='aucune', seed=1, scale=1.0):
    """-> (entiers, crete) : data normalise a scale x la pleine echelle (crete / scale -> gain de la region) puis
    quantifie ;
    'ns' : erreur reinjectee au premier ordre (bruit pousse vers l'aigu), 'tpdf' : dither triangulaire, 'aucune' ;
    gardes de boucle exactes apres quantification"""
    full = 127 if bits == 8 else 32767
    pk = float(np.max(np.abs(data))) or 1e-9
    u = np.asarray(data) / pk * full * scale
    if mode == 'aucune' or bits != 8:
        q = np.round(u)
    elif mode == 'tpdf':
        r = np.random.default_rng(seed)
        q = np.round(u + r.random(len(u)) - r.random(len(u)))
    elif mode == 'ns':
        q = np.empty(len(u))
        e = 0.0
        for i, v in enumerate(u.tolist()):
            w = v - e
            y = math.floor(w + 0.5)
            y = -full - 1 if y < -full - 1 else (full if y > full else y)
            e = y - w
            if e > 1.0 or e < -1.0:
                e = 0.0
            q[i] = y
    else:
        raise SystemExit('quantification inconnue : %s' % mode)
    q = np.clip(q, -full - 1, full).astype(np.int32)
    if loop:
        a, b = loop
        q[b - 1] = q[a - 1]
        q[b] = q[a]
    return q, pk / scale


# le filtre d'EAS (WT_VoiceFilter) calcule en virgule fixe et ecrit sa sortie en 16 bits : jusqu'en 0.5 elle
# repartait de l'autre cote au-dela de la pleine echelle (un clic) ; depuis 0.5.1 elle sature (ecretage). La marge
# evite quand meme l'ecretage (GeneralUser 61 French Horn, note 48 : un clic a chaque tour de
# boucle, echantillon a pleine echelle). La crete atteinte est simulee (tools/bankmix/filtpeak.c : les coefficients
# du moteur) pour chaque zone filtree, a chacune de ses notes jouables (21..108), enveloppe EG2
# a 0, 1/4, 1/2, 3/4 et 1 ; l'echantillon
# n'est baisse que de ce qu'il faut. Un filtre dont la coupure est au-dessus de tout ce que l'echantillon contient
# est retire de la region.
FILTER_MARGIN = 32000 / 32767             # 2 % de marge (arrondis de la requantification)
_FILTPEAK = {}


def _filtpeak_tool():
    if 'exe' not in _FILTPEAK:
        import atexit
        import shutil
        d = tempfile.mkdtemp(prefix='filtpeak-')
        atexit.register(shutil.rmtree, d, True)
        exe = os.path.join(d, 'filtpeak')
        D = os.path.join(ROOT, 'app', 'dsp')
        r = subprocess.run([os.environ.get('CC', 'cc'), '-std=gnu99', '-O2', '-w', '-DPLAT_HOST', '-I' + D,
                            '-I' + os.path.join(D, 'eas'), '-o', exe, os.path.join(ROOT, 'tools', 'bankmix', 'filtpeak.c'),
                            os.path.join(D, 'eas', 'eas_filter.c'), os.path.join(D, 'eas', 'eas_math.c')],
                           capture_output=True, text=True)
        if r.returncode:
            raise SystemExit('filtpeak : %s' % r.stderr)
        _FILTPEAK['exe'], _FILTPEAK['dir'] = exe, d
    return _FILTPEAK['exe'], _FILTPEAK['dir']


def filter_peak(q, loop, configs):
    """la crete (1 = pleine echelle) a la sortie du filtre d'EAS de l'echantillon 8 bits q (boucle EAS loop ou None)
    pour chaque (coupure en cents, resonance, pas de lecture) de configs : la plus grande"""
    if not configs:
        return 0.0
    exe, d = _filtpeak_tool()
    path = os.path.join(d, 'w.s8')
    np.asarray(q, dtype=np.int8).tofile(path)
    ls, le = loop if loop else (0, 0)
    span = (le + 2 * (le - ls)) if loop else len(q)
    nout = int(min(3 * ENGINE_RATE, span / max(1e-3, min(c[2] for c in configs)) + 1))
    r = subprocess.run([exe, path, str(ls), str(le), str(nout)], capture_output=True, text=True,
                       input=''.join('%d %d %.9f\n' % c for c in configs))
    if r.returncode:
        raise SystemExit('filtpeak : echec (%d)' % r.returncode)
    return max(int(v) for v in r.stdout.split()) / 32767.0


def filter_scale(q, loop, configs):
    """l'echelle a appliquer a q pour que le filtre ne deborde pas : 1 si la crete reste sous la marge"""
    pk = filter_peak(q, loop, configs)
    return 1.0 if pk <= FILTER_MARGIN else FILTER_MARGIN / pk


def filter_inaudible(art, rate, factors):
    """vrai si la coupure (EG2 compris, la plus basse) est au-dessus du contenu de l'echantillon (frequence rate)
    pour chaque transposition de factors (rapports de hauteur des notes jouees)"""
    if not art[7]:
        return False
    fc = 8.176 * 2 ** (min(art[7], art[7] + art[6]) / 1200.0)
    return all(fc >= min(ENGINE_RATE / 2.0, rate / 2.0 * f) for f in factors)


def note_factors(r, w):
    """les rapports de hauteur (1 = l'echantillon a sa frequence) des notes jouables d'une region (21..108,
    chacune) et de sa racine : la crete dans le filtre depend de la ou tombent les harmoniques par rapport a la
    bosse du filtre sous sa coupure, pas seulement des notes extremes"""
    lo, hi = max(r['lo'], 21), min(r['hi'], 108)
    notes = (set(range(lo, hi + 1)) | {hi, min(r['hi'], max(r['lo'], r['root']))}) if lo <= hi else {r['lo'], r['hi']}
    return [2 ** (((n - r['root']) * r['scale'] + r['tune_extra'] + w.info.get('accord_cents', 0.0)) / 1200.0)
            for n in sorted(notes)]


def region_filter(art, r, w):
    """le filtre d'une region retire s'il ne s'entend pas (filter_inaudible) ou si --choix le demande ("filtre":
    false : sa marge contre le debordement baisse l'echantillon, donc le niveau, quand le gain est deja au maximum)
    -> (articulation, retire)"""
    if art[7] and (r.get('sans_filtre') or filter_inaudible(art, w.rate, note_factors(r, w))):
        return without_filter(art), True
    return art, False


def without_filter(art):
    return art[:6] + (0, 0) + art[8:9] + (0,) + art[10:]


def level_verdict(gap, clamped):
    """le niveau d'un remplacant : KO si l'ecart RMS final depasse 2 dB, ou si le gain voulu bute sur le maximum
    sans mesure pour dire ce qu'il manque"""
    if gap is None:
        return 'KO' if clamped else 'OK'
    return 'KO' if abs(gap) > 2.0 else 'OK'


def wave_bytes(n, bits=8):
    """octets d'un echantillon de n points dans la region (garde et alignement sur 4 compris)"""
    return (n * (bits // 8) + WAVE_PAD + 3) & ~3


def articulation(z, key_center, decay):
    def att_inc(tc):
        t = tc_sec(tc)
        return 32767 if t <= 0 else max(1, min(32767, int(round(32767 / (t * BLOCK_RATE)))))

    def factor(db_per_s):
        if db_per_s <= 0:
            return 32767
        return max(0, min(32767, int(round(32768 * 10 ** (-(db_per_s / 20.0) / BLOCK_RATE)))))

    def lin_dec(tc):
        t = tc_sec(tc)
        return 32767 if t <= 0 else max(1, min(32767, int(round(32767 / (t * BLOCK_RATE)))))

    dec_t = tc_sec(z[G_DEC_VOLENV] + z.get(G_KEY_VOLDEC, 0) * (60 - key_center))
    sus_db = min(100.0, max(0, z.get(G_SUS_VOLENV, 0)) / 10.0)
    env_rate = 100.0 / max(dec_t, 0.001)                 # dB/s de la decroissance SF2
    if decay is not None:                                # la decroissance que l'echantillon portait
        s, tail = decay
        if sus_db < 1.0:            # l'enveloppe SF2 tient : la decroissance est celle de l'echantillon
            rate, sus_total = s, -tail
        else:                       # les deux : la pente moyenne sur les 2 premieres secondes
            drop = min(2 * s, -tail) + min(2 * env_rate, sus_db)
            rate, sus_total = drop / 2.0, sus_db - tail
        if rate <= 0:
            rate = 0.0
    else:
        rate, sus_total = (env_rate if sus_db > 0 else 0.0), sus_db
    sus = 0 if sus_total >= 96 else int(round(32767 * 10 ** (-sus_total / 20.0)))
    rel_t = max(0.012, tc_sec(z[G_REL_VOLENV]))
    rel_rate = 100.0 / rel_t
    if decay is not None:       # l'echantillon d'origine decroissait encore apres le Note Off : pas plus lent qu'elle
        rel_rate = max(rel_rate, rate)
    eg1 = (att_inc(z[G_ATT_VOLENV]), factor(rate) if sus < 32767 else 32767, sus, factor(rel_rate))
    msus = int(round(32767 * (1 - min(1000, max(0, z.get(G_SUS_MODENV, 0))) / 1000.0)))
    eg2 = (att_inc(z[G_ATT_MODENV]), lin_dec(z[G_DEC_MODENV]), msus, lin_dec(z[G_REL_MODENV]))
    vib = z.get(G_VIBLFO_PITCH, 0)
    if vib:
        lfo_pitch, lfo_gain = vib, 0
        f, d = z.get(G_FREQ_VIBLFO, 0), z[G_DELAY_VIBLFO]
    else:
        lfo_pitch, lfo_gain = z.get(G_MODLFO_PITCH, 0), z.get(G_MODLFO_VOL, 0)
        f, d = z.get(G_FREQ_MODLFO, 0), z[G_DELAY_MODLFO]
    hz = 8.176 * 2 ** (f / 1200.0)
    lfo_freq = max(1, min(32767, int(round(hz * 32768 / BLOCK_RATE))))
    lfo_delay = int(round(tc_sec(d) * BLOCK_RATE))
    lfo_gain_db = int(round(-lfo_gain / 10.0))      # SF2 : positif = attenuation ; EAS : dB
    fc = z[G_FC]
    eg2fc = z.get(G_MODENV_FC, 0)
    if fc < 10500 or (eg2fc and fc + eg2fc < 10500):
        cutoff = max(1, fc)
        q = min(30, int(round(max(0, z.get(G_Q, 0)) / 10.0 / 1.5)))
    else:
        cutoff, q, eg2fc = 0, 0, 0
    pan = int(round(max(-500, min(500, z.get(G_PAN, 0))) * 63 / 500.0))
    clamp16 = lambda v: max(-32768, min(32767, int(v)))
    return (eg1, eg2, clamp16(lfo_pitch), min(32767, lfo_delay), lfo_freq, clamp16(z.get(G_MODENV_PITCH, 0)),
            clamp16(eg2fc), cutoff, max(-128, min(127, lfo_gain_db)), q, pan)


# --------------------------------------------------------------------------------------------------------------
# construction de la banque
# --------------------------------------------------------------------------------------------------------------
def convert(sf, key, qual, root_hz, cls, fine=0.0):
    """l'echantillon d'une zone, traite selon la qualite : Wave"""
    st, en, ls, le, sr, looped, partner = key
    x = sf.smpl[st:en]
    if partner is not None:
        x2 = sf.smpl[partner[0]:partner[1]]
        if len(x2) == len(x):
            x = 0.5 * (x + x2)
    ls -= st
    le -= st
    rate = min(qual.rate, rolloff_rate(x, sr))
    p_nom = sr / root_hz if root_hz > 0 and cls is None else 0.0
    drum_cap = qual.drum * (2.5 if cls == 'cym' else 1)
    if looped and 0 < ls < le <= len(x) and le - ls >= 8:
        noisy = qual.noise or cls is not None
        per = None
        if not noisy and p_nom >= 2:
            pk = (st, en, ls, le, partner)
            per = sf.period_cache.get(pk)
            if per is None:
                per = sf.period_cache[pk] = measure_period(x, ls, le, p_nom)
        return make_wave(x, sr, rate, ls, le, p_nom, qual.loop, drum_cap if cls else qual.pre, noisy=noisy,
                         tune=qual.tune, period=per, fine=fine)
    return make_shot(x, sr, rate, drum_cap if cls else qual.shot, cls)


def build(sf, quals, programs=None, log=None):
    """les programmes [(kind, prog, [regions])] et leurs echantillons [Wave]. quals : une Quality pour tous, ou
    {programme MIDI: Quality} ; programs : programmes MIDI melodiques a convertir (None : tous, batterie comprise)"""
    progs, waves, wave_keys = [], [], {}
    todo = [('m', 0, p) for p in range(128)] + [('d', 128, 0)] if programs is None else [('m', 0, p) for p in programs]
    for kind, bank, prog in todo:
        qual = quals if isinstance(quals, Quality) else quals[prog]
        zones = sf.zones_cache.get((bank, prog))
        if zones is None:
            zones = sf.zones_cache[(bank, prog)] = sf.preset_zones(bank, prog) or []
        if not zones:
            if log is not None:
                log.append('programme %s%d absent de la SoundFont' % (kind, prog))
            continue
        per_key = pick_zones(sf, zones)
        if kind == 'd':         # le kit GM (35..81) seulement
            per_key = [z if 35 <= k <= 81 else None for k, z in enumerate(per_key)]
        if kind == 'm':
            per_key = reduce_splits(zones, per_key, qual.splits,
                                    lambda i: (lambda s: (s[1] - s[0]) / s[4])(zone_sample(sf, zones[i])))
        regions = []
        k = 0
        while k < 128:
            zi = per_key[k]
            if zi is None:
                k += 1
                continue
            k2 = k
            while k2 + 1 < 128 and per_key[k2 + 1] == zi and kind == 'm':
                k2 += 1
            z = zones[zi]
            st, en, ls, le, sr, pitch, corr, stype, link = zone_sample(sf, z)
            looped = (z.get(G_MODES, 0) & 1) == 1
            pj = stereo_partner(sf, zones, zi)
            partner = None
            if pj is not None:
                z = dict(z)
                z[G_PAN] = (z.get(G_PAN, 0) + zones[pj].get(G_PAN, 0)) // 2   # la paire au centre
                p = zone_sample(sf, zones[pj])
                if p[1] - p[0] == en - st and p[3] - p[2] == le - ls:
                    partner = (p[0], p[1], p[2], p[3])
            root = z[G_ROOT] if z[G_ROOT] >= 0 else (pitch if pitch <= 127 else 60)
            root_hz = 440.0 * 2 ** ((root - 69 - corr / 100.0) / 12.0)
            cls = ('cym' if k in CYMBALS else 'drum') if kind == 'd' else None
            fine = z.get(G_FINE, 0)
            wkey = (st, en, ls, le, sr, looped, partner, cls, qual.key(), root_hz, fine)
            if wkey not in wave_keys:
                w = sf.wave_cache.get(wkey)
                if w is None:
                    w = sf.wave_cache[wkey] = convert(sf, wkey[:7], qual, root_hz, cls, fine)
                wave_keys[wkey] = len(waves)
                waves.append(w)
            widx = wave_keys[wkey]
            scale = z[G_SCALE]
            keys = [(k, k2)] if scale == 100 else [(j, j) for j in range(k, k2 + 1)]
            for lo, hi in keys:
                regions.append(dict(lo=lo, hi=hi, widx=widx, root=root, scale=scale,
                                    tune_extra=corr + 100 * z.get(G_COARSE, 0) + z.get(G_FINE, 0),
                                    atten=z.get(G_ATTEN, 0), excl=z.get(G_EXCL, 0), z=z, center=(lo + hi) // 2,
                                    sans_filtre=not qual.filtre))
            k = k2 + 1
        progs.append((kind, prog, regions))
    return progs, waves


def bank_bytes(waves, bits=8):
    return sum(wave_bytes(len(w.data), bits) for w in waves)


def emit(path, progs, waves, bits, gain, sfname, desc, budget, prog_gain=None, quant='aucune'):
    """la banque EAS (source C) ; -> (octets, echantillons, regions, articulations, {programme: gain plafonne})"""
    prog_gain = prog_gain or {}
    cfgs = [[] for _ in waves]
    for kind, prog, regs in progs:
        for r in regs:
            w = waves[r['widx']]
            art, gone = region_filter(articulation(r['z'], r['center'], w.decay), r, w)
            fac = note_factors(r, w)
            if gone:
                w.info['filtre_retire'] = True
            r['art'] = art
            if art[7]:
                cfgs[r['widx']] += [(art[7] + int(e * art[6]), art[9], w.rate / ENGINE_RATE * f)
                                    for f in fac for e in (0.0, 0.25, 0.5, 0.75, 1.0)]
    datas, peaks = [], []
    for w, cf in zip(waves, cfgs):
        q, pk = quantize(w.data, w.loop, bits, quant)
        h = filter_scale(q, w.loop, sorted(set(cf))) if cf and bits == 8 else 1.0
        if h < 1.0:
            q, pk = quantize(w.data, w.loop, bits, quant, scale=h)
        datas.append(q)
        peaks.append(pk)
        w.info['echelle'] = round(h, 4)
    nbytes = sum(len(d) for d in datas) * (bits // 8)
    arts, art_idx, regions, bank_first, drum_first = [], {}, [], {}, None
    clamped = {}
    for kind, prog, regs in progs:
        first = len(regions)
        for j, r in enumerate(regs):
            w = waves[r['widx']]
            art = r['art']
            if art not in art_idx:
                art_idx[art] = len(arts)
                arts.append(art)
            kk = r['lo'] if r['scale'] != 100 else r['root']
            tuning = (1200 * math.log2(w.rate / ENGINE_RATE) - 100 * kk + (kk - r['root']) * r['scale']
                      + r['tune_extra'] + w.info.get('accord_cents', 0.0))
            g = peaks[r['widx']] * 10 ** (-0.4 * max(0, r['atten']) / 200.0) * gain * prog_gain.get(prog, 1.0)
            gq = max(1, min(32767, int(round(g * 32767))))
            if g > 1.0 and kind == 'm':
                clamped[prog] = True
            flags = (min(127, max(0, r['excl'])) << 8) | (1 if w.loop else 0)
            if j == len(regs) - 1:
                flags |= 0x8000
            ls, le = w.loop if w.loop else (0, 0)
            regions.append((flags, r['lo'], r['hi'], int(round(tuning)), gq, ls, le, r['widx'], art_idx[art]))
        if kind == 'm':
            bank_first[prog] = first
        else:
            drum_first = first
    if len(regions) > 0x3FFF or len(waves) > 0xFFFF:
        raise SystemExit('trop de regions / echantillons pour EAS')
    o = []
    o.append('/* Banque EAS generee par tools/sf2_to_eas.py depuis %s.\n' % sfname)
    o.append(' * %s\n * %d echantillons, %d regions, %d articulations, %d octets d\'echantillons (%d bits, budget %d), '
             'gain %.3f, quantification %s\n * NE PAS EDITER : regenerer. */\n' % (
                 desc, len(waves), len(regions), len(arts), nbytes, bits, budget, gain, quant))
    o.append('#include "eas_options.h"\n#include "eas_sndlib.h"\n\n')
    o.append('#if %s\n#error "banque %d bits : compiler EAS avec %s"\n#endif\n\n' % (
        'defined(_16_BIT_SAMPLES)' if bits == 8 else '!defined(_16_BIT_SAMPLES)', bits,
        '_8_BIT_SAMPLES' if bits == 8 else '_16_BIT_SAMPLES'))
    o.append('static const S_ARTICULATION eas_articulations[] =\n{\n')
    for a in arts:
        o.append('    { { %d, %d, %d, %d }, { %d, %d, %d, %d }, %s },\n' % (a[0] + a[1] + (', '.join(str(v) for v in a[2:]),)))
    o.append('};\n\nstatic const S_WT_REGION eas_regions[] =\n{\n')
    for i, r in enumerate(regions):
        o.append('    { { %d, %d, %d }, %d, %d, %d, %d, %d, %d }, /* %d */\n' % (r + (i,)))
    o.append('};\n\nstatic const S_PROGRAM eas_programs[] =\n{\n    { 7864320, %d } /* batterie */\n};\n\n' % (
        drum_first if drum_first is not None else 0))
    o.append('static const S_BANK eas_banks[] =\n{\n    { 30976,\n        {\n')
    idx = [bank_first.get(p, 0xFFFF) for p in range(128)]
    for i in range(0, 128, 8):
        o.append('            ' + ', '.join(str(v) for v in idx[i:i + 8]) + ',\n')
    o.append('        }\n    }\n};\n\n')
    offs, lens, pos = [], [], 0
    for d in datas:
        offs.append(pos * (bits // 8))
        lens.append(len(d) * (bits // 8))
        pos += len(d)
    o.append('static const EAS_SAMPLE eas_samples[%d] =\n{\n' % (pos + 20))
    allq = np.concatenate(datas)
    for i in range(0, len(allq), 24):
        o.append(','.join(str(v) for v in allq[i:i + 24]) + ',\n')
    o.append('};\n\nstatic const EAS_U32 eas_sampleLengths[] =\n{\n')
    for i in range(0, len(lens), 8):
        o.append('    ' + ', '.join(str(v) for v in lens[i:i + 8]) + ',\n')
    o.append('};\n\nstatic const EAS_U32 eas_sampleOffsets[] =\n{\n')
    for i in range(0, len(offs), 8):
        o.append('    ' + ', '.join(str(v) for v in offs[i:i + 8]) + ',\n')
    o.append('};\n\n')
    o.append('const S_EAS easlib_wt_200k_g = {\n    0x01534145,\n    0x%08x | 0x5622,\n' % (
        0x00100000 if bits == 8 else 0x00200000))
    o.append('    eas_banks, eas_programs, eas_regions, eas_articulations, eas_sampleLengths, eas_sampleOffsets,\n'
             '    eas_samples, 0,\n    1, 1, %d, %d, %d, 0\n};\n' % (len(regions), len(arts), len(waves)))
    with open(path, 'w') as f:
        f.write(''.join(o))
    return nbytes, len(waves), len(regions), len(arts), clamped


# --------------------------------------------------------------------------------------------------------------
# banque d'appoint : qualite par programme, region, niveau
# --------------------------------------------------------------------------------------------------------------
Q_FLOOR = 0.12          # plancher pour ajouter des zones : attaque ~0,13 s, boucle ~0,12 s
ZONES = (1, 2, 3, 4, 6)


def choose_quality(sf, prog, budget, over, log):
    """la qualite d'un programme MIDI dans budget octets : le plus de zones possible tant que q >= Q_FLOOR, puis le
    plus grand q (dichotomie). -> (Quality, octets)"""
    def size(q, s):
        return bank_bytes(build(sf, {prog: Quality(q, s, over)}, programs=[prog])[1])

    def best_q(s):
        if size(1.0, s) <= budget:
            return 1.0
        if size(0.0, s) > budget:
            return -1.0
        lo, hi = 0.0, 1.0
        for _ in range(9):
            mid = (lo + hi) / 2
            if size(mid, s) <= budget:
                lo = mid
            else:
                hi = mid
        return lo
    if 'q' in over:
        qs = {int(over.get('zones', 4)): float(over['q'])}
    else:
        qs, used = {}, -1
        for s in ([int(over['zones'])] if 'zones' in over else ZONES):
            n_used = len(build(sf, {prog: Quality(0.0, s, over)}, programs=[prog])[1])
            if n_used == used:          # plus de zones distinctes dans la SoundFont
                break
            used = n_used
            qs[s] = best_q(s)
            if qs[s] < Q_FLOOR:
                break
    ok = [s for s in qs if qs[s] >= Q_FLOOR]
    if ok:
        s = max(ok)
    elif qs.get(2, -1) >= 0.03:
        s = 2
    elif qs.get(1, -1) >= 0:
        s = 1
    else:
        s = min(qs)
        log.append('GM %d : hors budget meme au minimum' % (prog + 1))
    qual = Quality(max(0.0, qs[s]), s, over)
    return qual, size(qual.q, s)


def load_choix(path):
    if not path:
        return {}
    d = json.load(open(path))
    d = d.get('programmes', d)
    return {int(k): v for k, v in d.items() if str(k).isdigit()}


def app_path(res):
    """la section application a cote de la region : REGION.bin -> REGION-app.bin (tools/bankmix/pack.c)"""
    return (res[:-4] if res.endswith('.bin') else res) + '-app.bin'


def pack_region(sf, progs, waves, res, gm_list, gains, quant, sfname, budget, work, place=0, place_app=0):
    """-> (sortie d'emit, excedent : octets qui ne tiennent ni dans la region ni dans la section application)"""
    c_path = res + '.c'
    out = emit(c_path, progs, waves, 8, 1.0, sfname, 'banque d\'appoint GM %s' % ','.join(map(str, gm_list)),
               budget, prog_gain=gains, quant=quant)
    env = dict(os.environ, BANKMIX_BUILD=os.path.join(work, 'bankmix'))
    caps = ['--place', str(place), '--place-app', str(place_app)] if place else []
    r = subprocess.run(['sh', os.path.join(ROOT, 'tools', 'bankmix', 'make_region.sh')] + caps +
                       [os.path.abspath(c_path), os.path.abspath(res)] + [str(g) for g in gm_list],
                       capture_output=True, text=True, env=env)
    if r.returncode == 3 and 'excedent' in r.stdout:
        return out, int(r.stdout.split('excedent')[1].split()[0])
    if r.returncode:
        raise SystemExit('make_region.sh : %s%s' % (r.stdout, r.stderr))
    return out, 0


def render_levels(gm_list, res, work):
    """les ecarts RMS (dB) de chaque programme, rendu avec la region contre Sonivox : {GM: ecart}"""
    sys.path.insert(0, os.path.join(ROOT, 'tools'))
    sys.dont_write_bytecode = True               # pas de __pycache__ dans tools/
    import check_instruments as ci
    import make_demo_mid as mdm
    rw = os.path.join(work, 'render_wav')
    if not os.path.exists(rw):
        r = subprocess.run(['sh', os.path.join(ROOT, 'tools', 'render_wav', 'build.sh'),
                            'app/dsp/eas/wt_200k_G.c', rw], capture_output=True, text=True)   # chemin exact de build.sh
        if r.returncode:
            raise SystemExit('render_wav : %s' % r.stderr)
    mid, ordre = os.path.join(work, 'niveau.mid'), os.path.join(work, 'niveau.txt')
    data, order = mdm.build_programmes([g - 1 for g in gm_list])
    open(mid, 'wb').write(data)
    ref, ours = os.path.join(work, 'sonivox.wav'), os.path.join(work, 'appoint.wav')
    if not os.path.exists(ref):
        subprocess.run([rw, mid, ref], check=True, capture_output=True)
    env = dict(os.environ, BANKMIX=os.path.abspath(res))
    subprocess.run([rw, mid, ours], check=True, capture_output=True, env=env)
    x, sr = ci.read_wav(ours)
    y, _ = ci.read_wav(ref)
    n = max(len(x), len(y))
    x, y = np.pad(x, (0, n - len(x))), np.pad(y, (0, n - len(y)))
    entries = [{'t': t, 'nom': name, 'gm': g} for (t, name), g in zip(order, gm_list)]
    return {e['gm']: e['ecart_rms_db'] for e in ci.analyse(x, sr, entries, y)}


REGION_CAP = 69 * 4096 - 32     # APP_RES_SECTORS x 4 Ko, moins l'en-tete RES1 de fm1-base (phase4-faisabilite.md)
APP_CAP = 180000                # la section de la zone application (version 2) : la place libre mesuree (~190 Ko)
                                # moins une marge d'au moins 10 Ko pour le code (phase4-faisabilite.md)
REGION_BUDGET = 440000          # octets d'echantillons par defaut : REGION_CAP + APP_CAP moins les tables (~22 Ko)


def main_region(a):
    """la region ; si elle ne tient pas dans --place et --place-app, la conversion est refaite avec le budget reduit
    de ce qui manque (trois essais)"""
    for _ in range(3):
        over = convert_region(a)
        if over <= 0 or not a.place:
            return
        a.budget -= over + 512
        print('%d octets de trop pour la place (region %d, section application %d) : budget ramene a %d' % (
            over, a.place, a.place_app, a.budget))
    raise SystemExit('banque d\'appoint toujours trop grande (%d octets de trop)' % over)


def convert_region(a):
    gm_list = [int(v) for v in a.programmes.split(',') if v.strip()]
    if not gm_list or any(not 1 <= g <= 128 for g in gm_list) or len(set(gm_list)) != len(gm_list):
        raise SystemExit('--programmes : numeros GM 1..128 distincts')
    if a.bits != 8:
        raise SystemExit('la banque d\'appoint suit le firmware : 8 bits')
    choix = load_choix(a.choix)
    sf = SF2(a.sf2)
    sf.zones_cache, sf.wave_cache, sf.period_cache = {}, {}, {}
    forced = sum(choix.get(g, {}).get('budget', 0) for g in gm_list)
    free = [g for g in gm_list if 'budget' not in choix.get(g, {})]
    share = (a.budget - forced) // max(1, len(free))
    log, quals, used, part = [], {}, {}, {g: choix.get(g, {}).get('budget', share) for g in gm_list}
    for rnd in range(2):
        # second tour : ce que les programmes deja au maximum (q = 1) laissent va aux autres, a parts egales
        if rnd:
            spare = sum(part[g] - used[g] for g in free if quals[g - 1].q >= 1.0)
            rest = [g for g in free if quals[g - 1].q < 1.0]
            if not rest or spare < 512 * len(rest):
                break
            for g in rest:
                part[g] += spare // len(rest)
        for g in (gm_list if not rnd else rest):
            over = dict(choix.get(g, {}))
            if g in NOISES:
                over.setdefault('bruit', True)
            quals[g - 1], used[g] = choose_quality(sf, g - 1, part[g], over, log)
    progs, waves = build(sf, quals, programs=[g - 1 for g in gm_list], log=log)
    missing = [g for g in gm_list if g - 1 not in [p for _, p, _ in progs]]
    if missing:
        raise SystemExit('programmes absents de la SoundFont : %s' % missing)
    gains = {g - 1: 10 ** (choix.get(g, {}).get('gain_db', 0.0) / 20) for g in gm_list}
    quant = a.quantif
    sfname = os.path.basename(a.sf2)
    gaps, clamped = {}, {}
    with tempfile.TemporaryDirectory() as work:
        for it in range(3):
            (nb, nw, nr, na, clamped), excess = pack_region(sf, progs, waves, a.out_res, gm_list, gains, quant,
                                                            sfname, a.budget, work, a.place, a.place_app)
            if excess:
                print('%s : %d octets d\'echantillons de trop (budget %d)' % (a.out_res, excess, a.budget))
                return excess
            if a.sans_niveau:
                break
            gaps = render_levels(gm_list, a.out_res, work)
            todo = [g for g in gm_list if gaps.get(g) is not None and abs(gaps[g]) > 0.3
                    and not (clamped.get(g - 1) and gaps[g] < 0)]
            if not todo or it == 2:
                break
            for g in todo:
                gains[g - 1] *= 10 ** (-gaps[g] / 20)
    rep = {'sf2': sfname, 'region': a.out_res, 'octets_region': os.path.getsize(a.out_res), 'place': a.place,
           'section_app': app_path(a.out_res), 'octets_app': os.path.getsize(app_path(a.out_res)),
           'place_app': a.place_app, 'budget': a.budget,
           'octets_echantillons': bank_bytes(waves), 'quantification': quant, 'journal': log, 'programmes': {}}
    for kind, prog, regs in progs:
        ws = sorted(set(r['widx'] for r in regs), key=lambda i: min(r['lo'] for r in regs if r['widx'] == i))
        zones = []
        for wi in ws:
            w = waves[wi]
            rr = [r for r in regs if r['widx'] == wi]
            z = {'touches': [min(r['lo'] for r in rr), max(r['hi'] for r in rr)], 'racine': rr[0]['root'],
                 'frequence': round(w.rate, 1), 'octets': wave_bytes(len(w.data)), 'traitement': w.how,
                 'boucle': w.loop is not None}
            z.update(w.info)
            if w.decay:
                z['decroissance_db_s'] = round(w.decay[0], 1)
            zones.append(z)
        q = quals[prog]
        p = {'zones': zones, 'qualite': round(q.q, 3), 'part_budget': part[prog + 1],
             'octets': bank_bytes([waves[i] for i in ws]),
             'gain_db': round(20 * math.log10(gains[prog]), 2), 'gain_plafonne': bool(clamped.get(prog))}
        if gaps:
            p['ecart_rms_db'] = gaps.get(prog + 1)
        p['niveau'] = level_verdict(p.get('ecart_rms_db'), p['gain_plafonne'])
        p['filtres_retires'] = sum(1 for wi in ws if waves[wi].info.get('filtre_retire'))
        rep['programmes'][str(prog + 1)] = p
    rep['ko_niveau'] = [g for g in gm_list if rep['programmes'][str(g)]['niveau'] == 'KO']
    rep['gain_plafonne'] = [g for g in gm_list if rep['programmes'][str(g)]['gain_plafonne']]
    if a.report:
        with open(a.report, 'w') as f:
            json.dump(rep, f, indent=1, ensure_ascii=False)
            f.write('\n')
    print('%s : %d programmes, %d octets d\'echantillons (budget %d), region %d octets, section application %d' % (
        a.out_res, len(progs), rep['octets_echantillons'], a.budget, rep['octets_region'], rep['octets_app']))
    if rep['gain_plafonne'] or rep['ko_niveau']:
        print('gain au maximum : GM %s ; niveau KO (ecart > 2 dB) : GM %s' % (
            ','.join(map(str, rep['gain_plafonne'])) or '-', ','.join(map(str, rep['ko_niveau'])) or '-'))
    return 0


# --------------------------------------------------------------------------------------------------------------
# banque complete (spike : ecoute comparative)
# --------------------------------------------------------------------------------------------------------------
def main_bank(a):
    sf = SF2(a.sf2)
    sf.zones_cache, sf.wave_cache, sf.period_cache = {}, {}, {}
    cap = a.budget // (a.bits // 8)

    def size(q, s):
        return sum(len(w.data) for w in build(sf, Quality(q, s))[1])

    def best_q(splits):
        lo, hi = 0.0, 1.0
        if size(1.0, splits) <= cap:
            return 1.0
        if size(0.0, splits) > cap:
            return -1.0
        for _ in range(8):
            mid = (lo + hi) / 2
            if size(mid, splits) <= cap:
                lo = mid
            else:
                hi = mid
        return lo
    found = {}
    for s in (2, 3, 4, 6, 8):
        found[s] = best_q(s)
        sf.wave_cache.clear()
        if found[s] < Q_FLOOR:
            break
    ok = [s for s in found if found[s] >= Q_FLOOR]
    if ok:
        splits = max(ok)
    elif found[2] >= 0.03:
        splits = 2
    else:
        splits, found[1] = 1, best_q(1)
    qual = Quality(max(0.0, found[splits]), splits)
    log = []
    progs, waves = build(sf, qual, log=log)
    nb, nw, nr, na, clamped = emit(a.out, progs, waves, a.bits, a.gain, os.path.basename(a.sf2), str(qual),
                                   a.budget, quant=a.quantif)
    msg = '%s : %s ; %d octets d\'echantillons (%d bits), %d echantillons, %d regions, %d articulations' % (
        a.out, qual, nb, a.bits, nw, nr, na)
    print(msg)
    if a.report:
        dw = set(r['widx'] for kind, prog, regs in progs if kind == 'd' for r in regs)
        db_ = sum(len(waves[w].data) for w in dw) * (a.bits // 8)
        lines = [msg, 'dont batterie : %d octets (%d echantillons), melodiques : %d octets' % (db_, len(dw), nb - db_),
                 ''] + log
        for kind, prog, regs in progs:
            ws = sorted(set(r['widx'] for r in regs))
            lines.append('%s%3d : %d regions, %d echantillons : %s' % (
                'batterie ' if kind == 'd' else 'programme ', prog, len(regs), len(ws),
                ' ; '.join('%d Hz %d ech. %s%s' % (waves[w].rate, len(waves[w].data), waves[w].how,
                                                  ' (%.0f dB/s)' % waves[w].decay[0] if waves[w].decay else '')
                           for w in ws[:6])))
        with open(a.report, 'w') as f:
            f.write('\n'.join(lines) + '\n')


def main():
    ap = argparse.ArgumentParser(description=__doc__.split('\n')[0])
    ap.add_argument('sf2')
    ap.add_argument('out', nargs='?', help='banque EAS complete (source C), sans --programmes')
    ap.add_argument('--programmes', help='banque d\'appoint : numeros GM 1..128 (ex. 3,7,81)')
    ap.add_argument('--out-res', help='la region de la banque d\'appoint (app/dsp/bankmix.h)')
    ap.add_argument('--choix', help='reglages par programme (JSON)')
    ap.add_argument('--sans-niveau', action='store_true', help='pas d\'egalisation du niveau sur Sonivox')
    ap.add_argument('--budget', type=int, default=None,
                    help='octets d\'echantillons (defaut : 390000 pour une banque, %d pour la banque '
                         'd\'appoint)' % REGION_BUDGET)
    ap.add_argument('--place', type=int, default=REGION_CAP,
                    help='region : octets disponibles (defaut %d ; 0 : pas de controle, tout dans la region)'
                         % REGION_CAP)
    ap.add_argument('--place-app', type=int, default=APP_CAP,
                    help='section de la zone application : octets disponibles (defaut %d)' % APP_CAP)
    ap.add_argument('--bits', type=int, choices=(8, 16), default=8)
    ap.add_argument('--gain', type=float, default=1.0, help='banque : gain global des regions')
    ap.add_argument('--quantif', choices=('ns', 'tpdf', 'aucune'), default='aucune', help='quantification 8 bits')
    ap.add_argument('--report', help='rapport (JSON pour la region, texte pour la banque)')
    a = ap.parse_args()
    if a.programmes:
        if not a.out_res:
            ap.error('--programmes demande --out-res')
        a.budget = a.budget or REGION_BUDGET
        main_region(a)
    else:
        if not a.out:
            ap.error('SORTIE.c ou --programmes')
        a.budget = a.budget or 390000
        main_bank(a)


if __name__ == '__main__':
    main()
