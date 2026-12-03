# hvs.library 3.17

Hardware planes of the Raspberry Pi 3 VideoCore IV Hardware Video Scaler (HVS) for AmigaOS 3 applications running on Emu68/PiStorm. It works **only on Raspberry Pi 3 (VideoCore IV)**. Raspberry Pi 4/CM4 (VideoCore VI), Pi Zero 2 and other boards are not supported.

The library composites, moves, scales, fades and orders application rectangles above the P96 screen. VideoCore.card remains the only writer of the HVS display list: hvs.library submits validated records through the HVS3 interface.

## Requirements

- Raspberry Pi 3 with VideoCore IV.
- AmigaOS 3 and Emu68/PiStorm.
- VideoCore.card with the proposed HVS3 changes (PR 2, based on upstream `99455de`). Without them sessions return `HVS_ERR_NO_DISPLAY`.

Neither hvs.library nor the proposed VideoCore.card changes contain ARM code. The standalone Emu68 test build below does contain project-specific ARM code; it is test infrastructure, not part of either repository.

## Release

| Item | Value |
|---|---|
| Version | 3.17 (28 November 2026) |
| Binary | 25,508 bytes |
| SHA-256 | `5ae47ac384e15abf9133e6f024932dbb44c16440cdc044360be4bfa14c10d327` |
| Card used | B15, 36,600 bytes, SHA-256 `2f9cf15256a0fc7b54be9e33ee0877af5640172379a954cd1978db31fb7b8f0f` |
| Host tests | PASS, 0 failures |

## Hardware tests through 20 November 2026: A1200 + PiStorm32-lite

| Field | Result |
|---|---|
| Machine | Amiga 1200, PiStorm32-lite, Raspberry Pi 3 Model B Rev 1.2 |
| Kernel | Emu68 1.1.0-beta.1, modified/non-official build `Emu68-cma-44099093.gz` |
| Display | AmigaOS 3.2, HDMI 1920x1080 at about 60 Hz |
| Card/library | VideoCore.card B15; hvs.library through 3.13 for measurements made by 20 November |
| Results | HVS3 planes, scaling, I420, two clients, mode changes and P96 full-screen programs exercised; 1,800/1,800 lists committed in the two-client run |
| Limitation | Supply/throttling state and HVS core clock were not recorded. These measurements do not establish safe performance thresholds. |

## Hardware tests after 20 November 2026: standalone Raspberry Pi 3 (AmigaPi3)

| Field | Result |
|---|---|
| Machine | Bare Raspberry Pi 3 Model B Rev 1.2; no PiStorm or A1200 in this path |
| Kernel | Standalone build based on Michal Schulz's Emu68 (upstream `0ba3a89`, 1.1.0-beta.1) with our own changes to run without an Amiga: a new native timer device and minimally emulated Amiga custom chips; it also contains project-specific ARM code. Image `Emu68-F3w10a-SA.img`, 4,993,056 bytes, SHA-256 `a7fe4f83106715dc718a5fcf1d268adb295080a350860ab39e064fa61a35ddc9`. |
| Card/library | VideoCore.card B15; hvs.library 3.17 |
| Verified installation | Card SHA-256 `2f9cf152…`; library SHA-256 `5ae47ac3…` |
| Power | Charged power bank, cold start. `throttled` read before and after every run: `0x00000000` every time (no undervoltage, no capping, not even in the sticky "has occurred" bits). |
| Measured results (2 December 2026) | 3 runs. CORE clock measured 400 MHz, ARM 1.2 GHz, SoC 49–50 °C. `HVS3Test INFO`: PASS, 1920x1080 at 60.03 Hz, caps `000792df`. `HVS3Test DEMO` (600 frames, two scenes + PIP): 599/600/599 position updates, longest update 0 frames, 0 errors, PASS. `DISPSTAT` channel 1 underflow (EUFLOW) 0 before and after every run. |
| Limitation | This does not retest the A1200/PiStorm path. We do not expect the different timer device and the minimal chip emulation to change VideoCore/HVS performance, since the card and the library talk to the VideoCore directly, but it is a different setup and the numbers are kept separate. Earlier measurements (both tables) did not record supply state or core clock. |

Development setup: Raspberry Pi 3 with a bidirectional serial console (logged on a separate host during all tests) and a JTAG probe used for low-level debugging of the standalone Emu68 build.

## Features and limits

Sessions, buffers, groups, transactions, signed/off-screen coordinates, clipping, scrolling, scaling, ARGB/RGBA/XRGB and I420, generation-safe retirement, two channels and Z bands are implemented. `HVS_SetNotify`, YUYV, NV12, RGB888, RGB565/555, CLUT8, colour controls and imported memory are not implemented.

The default row-load limit is 8064 and the scaler-time guard is 85% of the theoretical maximum-clock budget. These are experimental guards, not universal hardware ratings. The maximum-clock calculation does not protect against undervoltage. Existing threshold runs were made without recording `throttled`; publish new thresholds only with raw power and CORE-clock measurements.

## Building

```sh
cd lib
make
make test
```

On Windows without `make`:

```powershell
powershell -File lib\build-m68k.ps1 -Gcc <amiga-gcc-folder>
```

The sources reproduce the 3.17 binary byte for byte with bebbo gcc 6.5.0b 250215183648. Host tests build the real library core with the portable card core. `compose()` is compiled at `-O0` on m68k because that compiler miscompiled it when optimized.

## Sources and references

Some hardware-facing parts were written after studying the Linux vc4 driver as hardware documentation. No Linux code was copied.

| This project | Linux vc4 reference | Use |
|---|---|---|
| `lib/src/h3core.c`, `lib/src/h3core.h` | `drivers/gpu/drm/vc4/vc4_plane.c` (`vc4_plane_calc_load`) | Scaler-work model and per-row cycle accounting |
| `core/hvs3_core.c`, `core/hvs3_iface.h`, `lib/src/h3core.c` | `drivers/gpu/drm/vc4/vc4_plane.c` | I420 record layout, scaling modes, unity rules and line-buffer sizing |
| `core/hvs3_iface.h` | `drivers/gpu/drm/vc4/vc4_regs.h` | HVS fields and BT.601/BT.709 CSC word layout |
| proposed `VideoCore.card/src/hvs3_card.c` | `drivers/gpu/drm/vc4/vc4_txp.c`, `vc4_regs.h` | TXP capture path and channel/status register interpretation |

The Linux driver was used as hardware documentation; no code was copied. Sessions, groups, transactions, generations, Z bands, list rings, queues and shadows were designed for this project.

Claude (Anthropic) and Codex (OpenAI) were used during design, implementation, testing and documentation. Results labelled as hardware measurements were produced on the listed hardware; AI tools did not perform those physical measurements.

## Videos

Videos of the project: [YouTube channel @frenika-1977](https://www.youtube.com/@frenika-1977)

## License

Mozilla Public License 2.0. See `LICENSE`. Project source files carry the MPL-2.0 notice.