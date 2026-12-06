# Third-party notices

GM-1 is distributed under the GNU General Public License v3.0 only (`LICENSE`). A GM-1 firmware package
(`gm1-X.Y.fwsc`) and its resource region (`gm1-X.Y-res.bin`) also contain the following works, under their own
licences. Their texts are in `LICENSES/`.

| Component | Author | Licence | Text |
| --- | --- | --- | --- |
| fm1-base (platform layer, own Bluetooth stack, build tools), git submodule `base/` | Charles Vestal and contributors (see `base/CREDITS.md`) | MPL-2.0 | `LICENSES/MPL-2.0.txt`, `base/LICENSING.md` |
| felucca-bsp (board support, inside fm1-base) | Leo Kuroshita and contributors | MPL-2.0 | `LICENSES/MPL-2.0.txt` |
| Sonivox EAS synthesizer and its wavetable bank `wt_200k_G` (128 GM instruments and the drum kit), `app/dsp/eas/` | Sonic Network Inc. (via the Android Open Source Project) | Apache-2.0 | `LICENSES/Apache-2.0.txt`, `LICENSES/Sonivox-EAS-NOTICE.txt` |
| Android SBC encoder, JieLi radio tables and calibration rewritten in C (inside fm1-base, see `base/LICENSING.md`) | Broadcom / AOSP, Zhuhai Jieli Technology, M-VAVE | Apache-2.0 | `LICENSES/Apache-2.0.txt` |
| micro-ecc (inside fm1-base) | Kenneth MacKay | BSD-2-Clause | `LICENSES/BSD-2-Clause-micro-ecc.txt` |
| Barlow Semi Condensed font (inside fm1-base) | The Barlow Project Authors | SIL OFL 1.1 | `LICENSES/Barlow-OFL-1.1.txt` |
| Terminus font (inside fm1-base) | Dimitar Toshkov Zhekov | SIL OFL 1.1 | `LICENSES/Terminus-OFL-1.1.txt` |
| Replacement instruments (15), converted from GeneralUser GS v2.0.3 | S. Christian Collins | GeneralUser GS License v2.0 | `LICENSES/GeneralUser-GS-LICENSE.txt` |
| Replacement instruments (8), converted from FluidR3_GM | Frank Wen, Toby Smithe | MIT | `LICENSES/FluidR3_GM-LICENSE.txt` |

GM-1's own code and the parts taken from fm1-polly are GPL-3.0-only; the parts taken from fm1-ctl are MPL-2.0. Each
source file says which in its SPDX header.

No library of the JieLi AC79 SDK is linked: GM-1 uses fm1-base's own Bluetooth stack (`ble_stack = "own"`). The build
reads three package files from the SDK (`uboot.boot`, `cfg_tool.bin`, `eq_cfg_hw.bin`, Apache-2.0); they are not in
this repository.

## The replacement bank

GM-1 plays Sonivox's 128 instruments and drum kit, except 23 instruments replaced by samples converted from two
SoundFont banks with `tools/sf2_to_eas.py` (choices in `tools/choix-instruments.json`, build in
`tools/banque_appoint.sh`). The samples are in the firmware and in the resource region.

- From GeneralUser GS v2.0.3: 3 Electric Grand, 7 Harpsichord, 14 Xylophone, 42 Viola, 43 Cello, 44 Contrabass,
  47 Orchestral Harp, 55 Synth Voice, 61 French Horn, 69 Oboe, 71 Bassoon, 75 Recorder, 78 Shakuhachi,
  81 Square Lead, 97 Rain.
- From FluidR3_GM: 17 Drawbar Organ, 20 Church Organ, 64 Synth Brass 2, 94 Metallic Pad, 100 Atmosphere,
  119 Synth Drum, 122 Breath Noise, 124 Bird Tweet.
- Kept on Sonivox after listening: 15 Tubular Bells, 59 Tuba, 65 Soprano Sax.

The source files are the published banks (SHA-256 of the copies used in `tools/bankmix/make_region.sh` and
`LICENSES/FluidR3_GM-LICENSE.txt`). GeneralUser GS can be downloaded from its author's site,
<https://www.schristiancollins.com>.

GeneralUser GS's author states that its samples are free to use but that he cannot be fully sure of the origin of
every one of them. If a sample turned out to be restricted, the instruments concerned can be switched to FluidR3_GM or
back to Sonivox in `tools/choix-instruments.json` and the bank rebuilt.

## Trademarks

M-VAVE and FM-1 are trademarks of their owners. GM-1 is an independent project, not made or endorsed by M-VAVE. It
contains no part of M-VAVE's stock firmware.
