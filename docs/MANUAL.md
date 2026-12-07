# GM-1 manual

GM-1 turns the M-VAVE FM-1 into a General MIDI sound module. Send it MIDI over USB, Bluetooth LE or the TRS jack,
from a computer, a phone, a sequencer or a MIDI file player, and it plays the 128 GM instruments and the drum kit on
16 channels, with 24 voices. You can also play it from its own keys, pick each track's sound, and adjust each track
over the file with the four knobs.

![The main page: GM-1 in the header, 01 ACOUSTIC GRAND in large type, the 16 tracks in two columns with their activity bars, the oscilloscope at the bottom](img/ecran.png "GM-1 while a file plays")

---

## Contents

1. Install
2. The screen
3. Controls
4. Playing from the FM-1
5. Choosing a track's sound
6. Adjusting a track
7. The Settings page
8. Saving
9. MIDI
10. The sounds
11. The screen reader
12. Troubleshooting

---

## 1. Install

To try it first, open the [emulator](../emu/). It runs the same code in your browser, with sound. Click
**MIDI ports** in its bar to play it from a MIDI keyboard or a sequencer (Chrome or Edge, Web MIDI).

On an FM-1, pick one of these:

- **The firmware hub** (The Firmware Hub, or a local hub): one click writes the firmware and the sounds, then
  restarts the FM-1.
- **The web installer**: [Install](../install/), from Chrome or Edge, with the FM-1 connected by USB.
- **M-Flasher**: `m-flasher download-mode`, then `m-flasher firmware gm1-X.Y.fwsc --yes --restart --backup-dir
  BACKUP_DIR`. M-Flasher writes the firmware only. Once GM-1 has started, write the sounds over USB-MIDI with
  `python3 base/tools/fm1_resources.py gm1-X.Y-res.bin` (from the source, with mido and python-rtmidi), then restart
  the FM-1. The Settings page shows `BANK +23` once the sounds are in place.

The files are on the [releases page](https://github.com/Bat51/gm-1/releases/latest). An update that keeps the same
sounds keeps them: you don't need to write them again.

Keep the backup of your stock firmware. To go back, restore it with M-Flasher, or install M-VAVE's stock package.

![The boot screen: GM-1 drawn in large dots, GENERAL MIDI underneath](img/manuel-demarrage.png "GM-1 starting")

## 2. The screen

The screen looks like a dot-matrix LCD. From top to bottom:

- **The header**: `GM-1`, the voices playing out of 24, the port MIDI last came from (`USB`, `BLE` or `TRS`), and the
  battery (3 segments; a plug when USB powers the FM-1; it blinks when the battery is empty).
- **The selected track** in large type: its number and its sound (`01 ACOUSTIC GRAND`). When you turn a knob, this
  line shows the change for 1.5 s instead (`FNGBASS  VOL 70%`).
- **The 16 tracks** in two columns: number, sound, and an activity bar with its peak. Channel 10 is `DRUMS`. A track
  you adjusted with the knobs carries a mark beside its number.
- **The oscilloscope**: the sound coming out.

Messages (`PROGRAM 36 FRETLESS BASS`, `OCTAVE +1`, `SAVED`...) take the header's place for a moment.

The screen has four tints: grey (the default), green, amber and blue, set on the Settings page. After 60 seconds
without activity a screen saver takes over; it only changes the display: the first note plays and wakes it.

## 3. Controls

| Control | On the main page |
| --- | --- |
| ALGORITHM | The keyboard track: the channel the FM-1's keys play, the knobs adjust and PRESET changes (1 to 16) |
| PRESET | The sound of the keyboard track: steps through the 128 GM programs |
| K1 / K2 / K3 / K4 | Volume, pan, reverb and brightness of the keyboard track, over the file |
| OCT- / OCT+ | The keyboard's octave, from -3 to +3 |
| MASTER | The output volume |
| REC | Panic: every note stops |
| EDIT, held 1 s | GM reset: every track back to the GM defaults (piano, corrections cleared) |
| GLO | The Settings page, and back |
| SAVE | Saves the settings now (lit while there is something to save) |

On the Settings page, SELECT picks a line and PRESET changes its value.

## 4. Playing from the FM-1

The keys play the keyboard track, chosen with ALGORITHM, at a fixed velocity of 100. OCT- and OCT+ move them by
octaves (-3 to +3). The keys light up for the notes the keyboard track is playing, from the keys or from a file, so
you can follow a part as it plays; notes outside the keyboard are folded into the middle octave, drums included.

The keys play GM-1's own sound: they send no MIDI out.

## 5. Choosing a track's sound

![PRESET on track 2: PROGRAM 36 FRETLESS BASS in the header, 02 FRETLESS BASS in large type](img/manuel-preset.png "A sound chosen with PRESET")

Pick the track with ALGORITHM, then turn PRESET: it steps through the 128 GM programs, in a loop, and the screen
shows the number and the name (`PROGRAM 36 FRETLESS BASS`).

A sound chosen this way works like a Program Change received on that channel, as General MIDI expects:

- a file or a sequencer that sends its own Program Change takes over;
- GM reset (EDIT held 1 s) and a GM System On bring back the piano on every track;
- nothing is kept when you switch the FM-1 off.

Channel 10 is the drum kit: PRESET does nothing there.

## 6. Adjusting a track

![K1 on track 2: FNGBASS  VOL 70% in place of the track's name](img/manuel-molette.png "A track's volume turned down")

The four knobs adjust the keyboard track over what the file sends, while it plays:

| Knob | Setting | Range |
| --- | --- | --- |
| K1 | Volume | 0 to 200 % of the file's volume, in steps of 5 % |
| K2 | Pan | from L64 to R63 (C: centre) |
| K3 | Reverb | added to the file's reverb, -127 to +127 |
| K4 | Brightness | added to the file's brightness, -64 to +63 |

When the file changes that setting, your correction stays on top of the new value. The corrections last until the
next GM System On or GM reset (EDIT held 1 s); a track with a correction carries a mark beside its number. They are
not saved.

## 7. The Settings page

![The Settings page: BLUETOOTH ON, TINT GREEN, KBD CH 1, BATTERY 3/3, VERSION, VOICES, CPU, LOAD, MEMORY](img/manuel-reglages.png "The Settings page (here a test build, hence DEV; the FM-1 shows its version)")

Press GLO to open it, and GLO again to go back. SELECT picks one of the first two lines, PRESET changes it:

- **BLUETOOTH**: on or off.
- **TINT**: grey, green, amber or blue.

The other lines are information: `KBD CH` (the keyboard track), `BATTERY` (0/3 to 3/3, `USB`, or `--` before the
first reading), `VERSION` (the version, and `BANK +23` or `BANK SONIVOX`: see The sounds), `VOICES` (playing now, out of
the current polyphony, and `MIN`, the lowest polyphony since the start: GM-1 plays fewer voices when the FM-1 runs
short of time), `CPU`, `LOAD` (`OV`: renders that ran late, `DROP`: messages lost; both 0 when all
is well) and `MEMORY` (the synthesizer's memory).

## 8. Saving

GM-1 saves its settings by itself: the keyboard track, Bluetooth on or off, and the tint. Writing to the FM-1's
memory stops the sound for an instant, so GM-1 waits for 2 seconds of silence (no note, no MIDI) before it saves. SAVE
saves at once; it is lit while a change waits to be saved.

The sounds chosen with PRESET, the knob corrections and the octave are not saved: the FM-1 starts with the GM
defaults.

## 9. MIDI

GM-1 receives MIDI on three ports at once:

- **USB**: the FM-1 shows up as "GM-1 FM1".
- **Bluetooth LE MIDI**: it shows up as "GM-1 XXXX".
- **The TRS jack** (MIDI in).

It is a General MIDI module: 16 channels, the drum kit on channel 10, the 128 GM programs chosen by Program Change,
and the usual controllers (modulation, volume, pan, expression, sustain, reverb, chorus, pitch bend; bank select is
ignored). Over USB and Bluetooth it also understands the GM System On and Master Volume SysEx messages; the TRS jack
passes no SysEx. GM System On resets every track and clears the knob corrections, as EDIT held does.

GM-1 sends no MIDI.

## 10. The sounds

The sounds are those of the Sonivox EAS General MIDI synthesizer, except 23 instruments, which crackled or were
missing, replaced by samples from GeneralUser GS (S. Christian Collins) and FluidR3_GM (Frank Wen). The drum kit and
the 105 other instruments are Sonivox's.

The replacement samples live in the firmware and in the FM-1's sound region. The Settings page tells which bank
plays: `BANK +23` with the replacement instruments, `BANK SONIVOX` when the sound region is missing or comes from
another build. GM-1 then plays the original Sonivox sounds; write the sounds and restart the FM-1 (see Install).

The licences of every sound are in the [source](https://github.com/Bat51/gm-1): `THIRD-PARTY-NOTICES.md` and
`LICENSES/`.

## 11. The screen reader

GM-1 sends its messages to a screen reader: the keyboard track, the sound chosen with PRESET, the octave, the tint,
Bluetooth on or off, panic, GM reset and `SAVED`. Use fm1-reader on a computer, or the **Screen Reader** panel of
the [emulator](../emu/).

## 12. Troubleshooting

- **`BANK SONIVOX` on the Settings page**: the sound region is missing. Write it and restart the FM-1 (see Install).
- **No sound**: turn MASTER up; check that the file's volume and the track's (K1) are not at zero; GM reset (EDIT held
  1 s) puts every track back to its defaults.
- **A note keeps playing**: REC stops every note.
- **Clicks or missing notes in a dense file**: look at `LOAD` on the Settings page. `OV` or `DROP` above 0 means more
  than the FM-1 can play at once; 24 voices is the limit.
- **Nothing happens over Bluetooth**: check `BLUETOOTH ON` on the Settings page, and look for "GM-1 XXXX" in your
  device's MIDI settings, not in its Bluetooth settings.

GM-1 is an independent project, under GPL-3.0, built on fm1-base and felucca-bsp. M-VAVE and FM-1 are trademarks of
their owners; GM-1 is not affiliated with M-VAVE.
