#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-only
"""Fichier MIDI de stress pour le moteur GM de GM-1 : SMF format 0, 60 s, les 16 canaux actifs (canal 10 : batterie
dense), sur chaque canal melodique un accord de 3 notes renouvele toutes les 250 ms -> une demande soutenue bien
au-dessus de 24 voix (45 notes melodiques tenues, plus la batterie). La moitie des canaux relache par Note On a
velocite 0 (running status des fichiers), l'autre par Note Off.

    tools/make_stress_mid.py OUT.mid            ecrit le fichier
    tools/make_stress_mid.py --check OUT.mid    l'ecrit, le relit et verifie format, duree, canaux et polyphonie
"""
import struct
import sys

DIVISION = 480                   # ticks par noire
TEMPO_US = 500000                # 120 bpm : une noire = 500 ms
STEP = DIVISION // 2             # 250 ms
SECONDS = 60
STEPS = SECONDS * 1000 // 250
# un programme par canal melodique (piano, guitare saturee, cordes, cuivres, orgue, lead, pad...)
PROGRAMS = [0, 30, 48, 61, 16, 81, 88, 19, 4, None, 24, 56, 73, 40, 11, 52]
CHORDS = [(0, 4, 7), (0, 3, 7), (0, 5, 9), (0, 4, 9)]
DRUMS = [36, 38, 42, 46, 49, 51, 45, 39]


def vlq(n):
    out = [n & 0x7F]
    n >>= 7
    while n:
        out.append(0x80 | (n & 0x7F))
        n >>= 7
    return bytes(reversed(out))


def events():
    """(tick, ordre, octets) : les messages du morceau"""
    ev = [(0, 0, bytes([0xFF, 0x51, 3]) + TEMPO_US.to_bytes(3, "big"))]
    for ch, prog in enumerate(PROGRAMS):
        if prog is not None:
            ev.append((0, 1, bytes([0xC0 | ch, prog])))
        ev.append((0, 1, bytes([0xB0 | ch, 7, 100])))
    for s in range(STEPS):
        t = s * STEP
        for ch in range(16):
            if ch == 9:
                continue
            root = 36 + (ch * 5 + s * 2) % 36
            notes = [root + i for i in CHORDS[(s + ch) % len(CHORDS)]]
            for n in notes:
                ev.append((t, 3, bytes([0x90 | ch, n, 90 + (s + n) % 37])))
                off = bytes([0x90 | ch, n, 0]) if ch % 2 else bytes([0x80 | ch, n, 64])
                ev.append((t + STEP - 1, 2, off))
        for k in range(4):                         # batterie : 4 coups par pas (doubles croches), 2 instruments
            tk = t + k * STEP // 4
            for d in (DRUMS[(s + k) % len(DRUMS)], DRUMS[(s * 3 + k + 2) % len(DRUMS)]):
                ev.append((tk, 3, bytes([0x99, d, 100 + k * 9])))
                ev.append((tk + STEP // 8, 2, bytes([0x89, d, 0])))
    ev.sort(key=lambda e: (e[0], e[1]))
    return ev


def smf(ev):
    trk = bytearray()
    last = 0
    for t, _, b in ev:
        trk += vlq(t - last) + b
        last = t
    trk += vlq(0) + bytes([0xFF, 0x2F, 0])
    return (b"MThd" + struct.pack(">IHHH", 6, 0, 1, DIVISION) + b"MTrk" + struct.pack(">I", len(trk)) + bytes(trk))


def check(data):
    """relit le fichier : format 0, une piste, ~60 s, 16 canaux, polyphonie demandee > 24"""
    assert data[:4] == b"MThd", "pas un SMF"
    fmt, ntrk, div = struct.unpack(">HHH", data[8:14])
    assert (fmt, ntrk, div) == (0, 1, DIVISION), (fmt, ntrk, div)
    assert data[14:18] == b"MTrk"
    n = struct.unpack(">I", data[18:22])[0]
    p, end, tick, run = 22, 22 + n, 0, 0
    held, chans, peak, tempo = set(), set(), 0, None
    while p < end:
        d = 0
        while True:
            c = data[p]
            p += 1
            d = d << 7 | (c & 0x7F)
            if not c & 0x80:
                break
        tick += d
        st = data[p]
        if st == 0xFF:
            typ, ln = data[p + 1], data[p + 2]
            if typ == 0x51:
                tempo = int.from_bytes(data[p + 3:p + 6], "big")
            p += 3 + ln
            continue
        if st & 0x80:
            run = st
            p += 1
        st = run
        nd = 1 if st & 0xF0 in (0xC0, 0xD0) else 2
        a = data[p:p + nd]
        p += nd
        ch = st & 0x0F
        chans.add(ch)
        if st & 0xF0 == 0x90 and a[1]:
            held.add((ch, a[0]))
            peak = max(peak, len(held))
        elif st & 0xF0 in (0x80, 0x90):
            held.discard((ch, a[0]))
    secs = tick * tempo / DIVISION / 1e6
    assert abs(secs - SECONDS) < 1, secs
    assert chans == set(range(16)), sorted(chans)
    assert peak > 24, peak
    assert not held, "notes jamais relachees : %d" % len(held)
    print("ok: SMF 0, %.1f s, 16 canaux, %d notes tenues au plus" % (secs, peak))


def main(argv):
    do_check = "--check" in argv
    args = [a for a in argv if a != "--check"]
    if len(args) != 1:
        print(__doc__)
        return 2
    data = smf(events())
    with open(args[0], "wb") as f:
        f.write(data)
    if do_check:
        with open(args[0], "rb") as f:
            check(f.read())
    return 0


if __name__ == "__main__":
    sys.exit(main(sys.argv[1:]))
