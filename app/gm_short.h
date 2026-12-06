/* SPDX-License-Identifier: GPL-3.0-only */
/* Les 128 noms de programmes General MIDI 1 en court (7 caracteres au plus : A-Z, 0-9, espace, . - +), pour la police
 * 3 x 5 des 16 pistes. La table est definie dans lcdv.c (GM_SHORT_DEFINE). Le canal 10 affiche "DRUMS" (pas ici). */
#pragma once

extern const char *const GM_SHORT[128];

#ifdef GM_SHORT_DEFINE
const char *const GM_SHORT[128] = {
    /* pianos, percussions chromatiques */
    "PIANO 1", "PIANO 2", "PIANO 3", "HONKY", "E.PNO 1", "E.PNO 2", "HARPSI", "CLAV",
    "CELESTA", "GLOCK", "MUS BOX", "VIBES", "MARIMBA", "XYLO", "TUB BEL", "DULCIMR",
    /* orgues, guitares */
    "ORGAN 1", "ORGAN 2", "ORGAN 3", "CHURCH", "REEDORG", "ACCORD", "HARMNCA", "BANDNEO",
    "NYLON", "STEEL", "JAZZ GT", "CLEANGT", "MUTE GT", "OVERDRV", "DIST GT", "GT HARM",
    /* basses, cordes */
    "AC BASS", "FNGBASS", "PICKBAS", "FRETLES", "SLAP 1", "SLAP 2", "SYNBAS1", "SYNBAS2",
    "VIOLIN", "VIOLA", "CELLO", "CONTRAB", "TREMOLO", "PIZZ", "HARP", "TIMPANI",
    /* ensembles, cuivres */
    "STRINGS", "SLOWSTR", "SYNSTR1", "SYNSTR2", "CHOIR", "VOICE", "SYNVOX", "ORC HIT",
    "TRUMPET", "TROMBON", "TUBA", "MUTETPT", "FR HORN", "BRASS", "SYNBRS1", "SYNBRS2",
    /* anches, flutes */
    "SOP SAX", "ALT SAX", "TEN SAX", "BARISAX", "OBOE", "ENGHORN", "BASSOON", "CLARINT",
    "PICCOLO", "FLUTE", "RECORDR", "PANFLUT", "BOTTLE", "SHAKU", "WHISTLE", "OCARINA",
    /* leads, pads */
    "SQUARE", "SAW", "CALLIOP", "CHIFF", "CHARANG", "VOX LD", "FIFTHS", "BASS+LD",
    "NEW AGE", "WARMPAD", "POLYSYN", "CHOIRPD", "BOWED", "METAL", "HALO", "SWEEP",
    /* effets, ethniques */
    "RAIN", "SNDTRAK", "CRYSTAL", "ATMOSPH", "BRIGHT", "GOBLINS", "ECHOES", "SCI-FI",
    "SITAR", "BANJO", "SHAMISN", "KOTO", "KALIMBA", "BAGPIPE", "FIDDLE", "SHANAI",
    /* percussions, bruitages */
    "TINKLE", "AGOGO", "STL DRM", "WOODBLK", "TAIKO", "MEL TOM", "SYN DRM", "REV CYM",
    "FRET NZ", "BREATH", "SEASHOR", "BIRD", "PHONE", "HELICPT", "APPLAUS", "GUNSHOT"};
#endif
