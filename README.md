<img src="docs/img/icone.png" width="128" alt="GM-1">

# GM-1

A General MIDI firmware for the M-VAVE FM-1, built on [fm1-base](https://github.com/charlesvestal/fm1-base). The FM-1
becomes a GM sound module: MIDI received over USB, Bluetooth LE or the TRS jack plays the 128 GM instruments and the
drum kit on 16 channels (Sonivox EAS engine, 24 voices).

![GM-1 screen: the 16 GM tracks on the dot-matrix LCD, green tint](docs/img/ecran.png)

Hybrid bank: 23 of Sonivox's 128 instruments, which crackled or were missing, are replaced by samples from GeneralUser
GS and FluidR3_GM; the others and the drum kit are Sonivox's (details in `THIRD-PARTY-NOTICES.md`). The Settings
page shows `BANK +23`; without the resource region (or with another build's), `BANK SONIVOX` and the original sounds.

## Try it in the browser

[GM-1 in the browser](https://bat51.github.io/gm-1/emu/) runs the same code as the FM-1, with sound: click
"MIDI ports" to play it from a MIDI keyboard or a sequencer (Chrome or Edge, Web MIDI). The site
(<https://bat51.github.io/gm-1/>) also has a web installer and the downloads.

## Download and install

Get `gm1-X.Y.fwsc` and `gm1-X.Y-res.bin` from the [latest release](https://github.com/Bat51/gm-1/releases/latest).

- **The firmware hub**: one click writes the firmware and the sounds, then restarts the FM-1.
- **M-Flasher**: `m-flasher download-mode`, then `m-flasher firmware gm1-X.Y.fwsc --yes --restart --backup-dir BACKUP_DIR`
  (keep the backup of your stock firmware). M-Flasher writes the firmware only: once GM-1 has started, write the
  sounds over USB-MIDI with `python3 base/tools/fm1_resources.py gm1-X.Y-res.bin` (Python with mido and
  python-rtmidi), then restart the FM-1 (`m-flasher download-mode`, then `m-flasher restart`). The new sounds are
  active after this restart (Settings page: `BANK +23`). An update that keeps the same region keeps it.

The FM-1 shows up over USB as "GM-1 FM1" and over Bluetooth as "GM-1 XXXX". MidiToolBox recognizes it and plays MIDI
files the General MIDI way.

To go back to the stock firmware, restore the backup M-Flasher made before the first install, or reinstall M-VAVE's
stock package.

## Controls

The [manual](https://bat51.github.io/gm-1/manual/) has it all in detail: the screen, the controls, choosing a
track's sound, the knobs, the Settings page, MIDI and the sounds.

ALGORITHM: keyboard channel (the selected track). PRESET: that track's GM program (1 to 128, shown on screen); it acts like a Program Change received
on that channel, so a file's own Program Change takes over, GM reset brings back the piano, and nothing is kept at
power off (channel 10 is the drum kit). K1 / K2 / K3 / K4: volume, pan, reverb and brightness of that
track, over the file, until the next GM System On or GM reset (main page). OCT- / OCT+: octave. REC: panic. EDIT held
1 s: GM reset. GLO: Settings page (SELECT picks the Bluetooth or Tint line, PRESET changes it; version, bank, voices,
CPU, memory, OV, DROP). MASTER: volume. SAVE: save now (otherwise automatic when silent). GM System On and Master
Volume by SysEx: USB and Bluetooth only.

## Screen

A "dot-matrix LCD" screen: the selected channel in large type, the 16 tracks in two columns with activity bar and
peak, a small oscilloscope of the output. Turning a knob shows "NAME  VOL 70%" for 1.5 s, and a corrected track gets a
mark beside its number. Four tints (grey by default, green, amber, blue), set in Settings and kept at power off.
Pixel-art logo at start-up; screen saver after 60 s without activity (display only: the first note plays and wakes
it). The keyboard's keys light up for the selected channel's notes. A small battery in the header shows the charge
(3 segments; a plug when USB powers the FM-1; it blinks when empty); Settings adds the BATTERY line.

## Build

`git clone --recursive https://github.com/Bat51/gm-1` (or `git submodule update --init --recursive`), then
`./build.sh` (package `app/build/gm1.fwsc`), `./build.sh --release X.Y` (`gm1-X.Y.fwsc` and the resource region
`gm1-X.Y-res.bin`), `./build.sh --host` (simulator), `tests/run_tests.sh`. It needs JieLi's toolchain
(`base/tools/get_toolchain.sh`) and the AC79 SDK (see `build.sh`). `tools/release_bundle.sh X.Y` builds a release and
gathers the files to publish with their licences; `tools/site_build.sh X.Y` builds the site and the browser emulator
(Emscripten).

## Licences

GM-1's code: GPL-3.0-only (`LICENSE`). fm1-base: MPL-2.0. Sonivox EAS: Apache-2.0. Replacement instruments:
GeneralUser GS licence and MIT. Fonts: SIL OFL 1.1. See `THIRD-PARTY-NOTICES.md` and `LICENSES/`.

M-VAVE and FM-1 are trademarks of their owners; GM-1 is an independent project.

## En français

GM-1 fait du M-VAVE FM-1 un module de sons General MIDI : le MIDI reçu en USB, Bluetooth LE ou prise TRS joue les 128
instruments GM et la batterie. Téléchargez `gm1-X.Y.fwsc` (et `gm1-X.Y-res.bin` pour une installation avec M-Flasher)
depuis la [dernière version](https://github.com/Bat51/gm-1/releases/latest), puis suivez les étapes d'installation
ci-dessus. Le journal des versions (`CHANGELOG.md`) est en français.
