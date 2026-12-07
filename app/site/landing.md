# GM-1

GM-1 turns the M-VAVE FM-1 into a General MIDI sound module. MIDI received over USB, Bluetooth LE or the TRS jack
plays the 128 GM instruments and the drum kit on 16 channels, with 24 voices (Sonivox EAS, with 23 instruments
replaced by GeneralUser GS and FluidR3_GM samples). A dot-matrix LCD shows the 16 tracks, their activity and the
output.

![GM-1 on the FM-1's screen: the 16 GM tracks, several channels playing, green tint](img/ecran.png "GM-1 on the FM-1's screen")

This is version {{VERSION}}. You install it at your own risk; keep the backup of your stock firmware.

- [Try it in the browser](emu/). It runs the same code as the FM-1, with sound. Click "MIDI ports" in the bar to
  play it from a MIDI keyboard or a sequencer (Chrome or Edge, Web MIDI); the FM-1's keys play the selected channel.
- [Install](install/) it from Chrome or Edge, with the FM-1 connected by USB.
- The [Manual](manual/) explains the screen, the controls, choosing a track's sound, the knobs and MIDI.
- [Download {{PKG}}](firmware/{{PKG}}), or get it from the [releases](https://github.com/Bat51/gm-1/releases/latest)
  with the sound region and the licences.
- The [Source](https://github.com/Bat51/gm-1) is under GPL-3.0. It's built on fm1-base and felucca-bsp, which come
  from Felucca by Leo Kuroshita, Hügelton Instruments.

M-VAVE and FM-1 are trademarks of their owners. GM-1 is not affiliated with M-VAVE.
