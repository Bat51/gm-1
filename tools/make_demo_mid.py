#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""Fichier MIDI de demonstration des instruments (spike banques, phase 4) : une courte phrase par instrument GM
(montee en croches, une note tenue, puis un accord tenu pour les polyphoniques), 1 s de silence entre deux, puis
un groove de batterie GM sur le canal 10. Chaque instrument sur son propre canal (pas d'etat qui deborde).

    tools/make_demo_mid.py OUT.mid [--ordre ORDRE.txt]     tout, et l'ordre (minutage + nom) en texte
    tools/make_demo_mid.py OUT.mid --seul 75               un seul programme (ex. la flute de pan)
    tools/make_demo_mid.py OUT.mid --programmes 3,7,81 [--ordre ORDRE.txt]
                                                           la meme phrase pour des programmes GM quelconques (1..128,
                                                           accord tenu pour tous, sans batterie) : la mesure de niveau
                                                           de tools/sf2_to_eas.py et tools/check_instruments.py
    tools/make_demo_mid.py OUT.mid --revue 81              la phrase de revue des remplacants (phase 4) : arpege
                                                           do-mi-sol sur 3 octaves, do aigu tenu, accord tenu
                                                           (REVUE_* : minutage, tools/bankmix/revue.py)
    tools/make_demo_mid.py OUT.mid --batterie              le groove de batterie seul (canal 10)
"""
import argparse

DIVISION = 480
TEMPO_US = 500000                    # 120 bpm : une noire = 0,5 s
SEG = 12                             # noires par segment : 6 s (5 s de phrase, 1 s de silence)

# (programme, nom francais, decalage d'octave en demi-tons, polyphonique)
INSTRUMENTS = [
    (0, 'Piano acoustique (Acoustic Grand)', 0, True),
    (4, 'Piano electrique 1 (Electric Piano 1)', 0, True),
    (24, 'Guitare nylon (Nylon Guitar)', -12, True),
    (29, 'Guitare saturee (Overdriven Guitar)', -12, True),
    (33, 'Basse aux doigts (Fingered Bass)', -24, False),
    (40, 'Violon (Violin)', 12, False),
    (48, 'Cordes (String Ensemble 1)', 0, True),
    (56, 'Trompette (Trumpet)', 0, False),
    (61, 'Section de cuivres (Brass Section)', 0, True),
    (65, 'Saxophone alto (Alto Sax)', 0, False),
    (73, 'Flute (Flute)', 12, False),
    (75, 'Flute de pan (Pan Flute)', 12, False),
    (80, 'Lead carre (Square Lead)', 0, False),
    (89, 'Pad chaud (Warm Pad)', 0, True),
]
# la phrase : (debut en croches, duree en croches, note relative a do 4 = 60)
PHRASE = [(0, 1, 0), (1, 1, 2), (2, 1, 4), (3, 1, 5), (4, 1, 7), (5, 1, 9), (6, 1, 11), (7, 1, 12),
          (8, 2, 7), (10, 2, 4), (12, 4, 5)]          # 8 croches, deux noires, une blanche tenue
CHORD = [(16, 4, n) for n in (-12, 0, 4, 7)]          # accord de do tenu 1 s (polyphoniques)
LONG = [(16, 4, 0)]                                    # note tenue 1 s (monophoniques)


def vlq(n):
    out = [n & 0x7F]
    n >>= 7
    while n:
        out.append(0x80 | (n & 0x7F))
        n >>= 7
    return bytes(reversed(out))


# decalage d'octave par programme MIDI pour --programmes (registre de l'instrument) ; 0 sinon
OCTAVE = {**{p: -24 for p in range(32, 40)}, 43: -24, 42: -12, 57: -12, 58: -24, 70: -12, 67: -12,
          **{p: 12 for p in (40, 68, 72, 73, 74, 75, 76, 77, 78, 79)}}


# la phrase de revue (tools/bankmix/revue.py) : do-mi-sol en croches sur 3 octaves (du registre - 1 octave a + 1),
# do de la 4e octave tenu une noire, puis l'accord do-mi-sol-do du registre tenu 1,25 s. Un clip : REVUE_LEN s
# (0,25 s d'avance, 4 s de phrase, 1 s de silence) ; accord a REVUE_CHORD (debut, duree) du debut du clip.
REVUE_PHRASE = [(i * 3 + j, 1, o + n) for i, o in enumerate((-12, 0, 12)) for j, n in enumerate((0, 4, 7))] + \
    [(9, 2, 24)] + [(11, 5, n) for n in (0, 4, 7, 12)]
REVUE_LEN = 5.25
REVUE_CHORD = (3.0, 1.25)


def build_revue(prog):
    """prog : programme MIDI 0..127 -> octets d'un clip de revue (canal 1, depart a 0)"""
    octv = OCTAVE.get(prog, 0)
    ev = [(0, 0, bytes([0xFF, 0x51, 3]) + TEMPO_US.to_bytes(3, 'big')),
          (0, 1, bytes([0xC0, prog])), (0, 1, bytes([0xB0, 7, 100]))]
    start = DIVISION // 2
    for s_, d, n in REVUE_PHRASE:
        key = max(0, min(127, 60 + octv + n))
        a = start + s_ * DIVISION // 2
        ev.append((a, 3, bytes([0x90, key, 100])))
        ev.append((a + d * DIVISION // 2 - 20, 2, bytes([0x80, key, 0])))
    ev.append((int(REVUE_LEN * 2 * DIVISION) - DIVISION, 9, bytes([0xFF, 0x2F, 0])))
    return smf(ev)


def build_batterie():
    """le groove de batterie seul (canal 10) -> octets"""
    return build(inst=[], drums=True)[0]


def build_programmes(progs):
    """progs : programmes MIDI 0..127 -> (octets, [(temps s, nom)]), le nom portant « GM N »"""
    return build(inst=[(p, 'GM %d' % (p + 1), OCTAVE.get(p, 0), True) for p in progs], drums=False)


def build(only=None, inst=None, drums=True):
    ev = [(0, 0, bytes([0xFF, 0x51, 3]) + TEMPO_US.to_bytes(3, 'big'))]
    order = []
    t0 = DIVISION                                     # une demi-seconde d'avance
    if inst is None:
        inst = [i for i in INSTRUMENTS if only is None or i[0] == only]
    else:
        only = -1
    for idx, (prog, name, octv, poly) in enumerate(inst):
        ch = idx % 9                                  # jamais le canal 10
        ev.append((t0, 1, bytes([0xC0 | ch, prog])))
        ev.append((t0, 1, bytes([0xB0 | ch, 7, 100])))
        start = t0 + DIVISION // 2
        notes = PHRASE + (CHORD if poly else LONG)
        for s, d, n in notes:
            key = 60 + octv + n
            a = start + s * DIVISION // 2
            b = a + d * DIVISION // 2 - 20
            ev.append((a, 3, bytes([0x90 | ch, key, 100])))
            ev.append((b, 2, bytes([0x80 | ch, key, 0])))
        order.append((t0 * TEMPO_US / DIVISION / 1e6, '%s, programme %d' % (name, prog)))
        t0 += SEG * DIVISION
    if drums and only in (None, -1):
        # batterie GM, canal 10 : 2 mesures de groove (grosse caisse, caisse claire, charleston fermee/ouverte),
        # une mesure avec toms et crash, ride + cloche
        ch = 9
        order.append((t0 * TEMPO_US / DIVISION / 1e6, 'Batterie GM (canal 10) : groove, toms, crash, ride'))
        e8 = DIVISION // 2
        hits = []
        for bar in range(2):
            for i in range(8):
                hits.append((bar * 8 + i, 42 if i != 7 else 46, 80))
                if i in (0, 3, 4):
                    hits.append((bar * 8 + i, 36, 110))
                if i in (2, 6):
                    hits.append((bar * 8 + i, 38, 105))
        for i, k in enumerate((50, 48, 47, 45, 43, 41, 38, 38)):
            hits.append((16 + i, k, 105))
        hits.append((24, 49, 110))
        hits.append((24, 36, 110))
        for i in range(8):
            hits.append((26 + i, 51, 85))
            if i % 2 == 0:
                hits.append((26 + i, 36, 100))
            else:
                hits.append((26 + i, 44, 70))
        hits.append((34, 53, 100))
        hits.append((36, 57, 105))
        hits.append((36, 35, 110))
        for s, k, v in hits:
            a = t0 + DIVISION // 2 + s * e8
            ev.append((a, 3, bytes([0x90 | ch, k, v])))
            ev.append((a + e8 - 20, 2, bytes([0x80 | ch, k, 0])))
        t0 += 22 * DIVISION
    ev.append((t0, 9, bytes([0xFF, 0x2F, 0])))
    return smf(ev), order


def smf(ev):
    """evenements (tick, rang de tri, octets) -> fichier MIDI de type 0"""
    ev.sort(key=lambda e: (e[0], e[1]))
    trk, last = b'', 0
    for t, _, data in ev:
        trk += vlq(t - last) + data
        last = t
    return b'MThd' + (6).to_bytes(4, 'big') + bytes([0, 0, 0, 1]) + DIVISION.to_bytes(2, 'big') + \
        b'MTrk' + len(trk).to_bytes(4, 'big') + trk


def main():
    ap = argparse.ArgumentParser()
    ap.add_argument('out')
    ap.add_argument('--seul', type=int, help='un seul programme')
    ap.add_argument('--programmes', help='numeros GM 1..128, separes par des virgules')
    ap.add_argument('--ordre', help='ecrit l\'ordre des instruments (minutage, nom)')
    ap.add_argument('--revue', type=int, help='la phrase de revue d\'un programme GM 1..128 (3 octaves)')
    ap.add_argument('--batterie', action='store_true', help='la batterie seule')
    a = ap.parse_args()
    if a.revue:
        open(a.out, 'wb').write(build_revue(a.revue - 1))
        return
    if a.batterie:
        open(a.out, 'wb').write(build_batterie())
        return
    if a.programmes:
        data, order = build_programmes([int(v) - 1 for v in a.programmes.split(',')])
    else:
        data, order = build(a.seul)
    open(a.out, 'wb').write(data)
    if a.ordre:
        with open(a.ordre, 'w') as f:
            f.write('Ordre des instruments du fichier de demonstration (tools/make_demo_mid.py)\n'
                    'Chaque phrase : montee en croches, note tenue, puis un accord tenu (ou une note) d\'1 s.\n\n')
            for t, name in order:
                f.write('%d:%04.1f  %s\n' % (int(t) // 60, t - 60 * (int(t) // 60), name))   # au 1/10 s


if __name__ == '__main__':
    main()
