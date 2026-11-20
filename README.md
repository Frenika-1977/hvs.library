# hvs.library 3

Hardware planes of the Raspberry Pi VideoCore IV **HVS** (Hardware Video Scaler) for
AmigaOS 3 applications on Emu68 / PiStorm, on top of
[VideoCore.card](https://github.com/michalsc/VideoCore.card) with the HVS3 interface.

An application gets rectangles of its own memory composited by the HVS above the
Workbench and below the mouse pointer: moved, scaled, faded and ordered every frame
without copying or redrawing pixels, and without touching the P96 screen.

```
HDMI output = P96 screen (Workbench)
            + OVERLAY channel  (clocks, players, widgets)
            + PIP channel      (video)
            + mouse pointer    (always on top)
```

The card stays the **only writer** of the HVS display list. hvs.library never writes
the HVS SRAM or its registers: it encodes plane records and hands them to the card,
which validates them and emits them in the list it builds anyway for P96.

## Status

| | |
|---|---|
| Version | 3.13 (20.11.2026), 24104 bytes, SHA-256 `8d04e2dd9b6b81d48f432d1f03a8d0cd9a71776fbf24e1e96e1559e0acec10be` |
| Needs | VideoCore.card with the HVS3 interface (vector -42, interface version 3): see "Card" below |
| Hardware | VideoCore IV only (Raspberry Pi 3 / Zero 2). VC6 (Pi 4) is not supported: the card returns no interface there and the library answers `HVS_ERR_NO_DISPLAY` |
| Tested on hardware | Amiga 1200, PiStorm32-lite, Raspberry Pi 3 Model B (Rev 1.2), an experimental Emu68 kernel (it should work on the official Emu68 and on every Raspberry Pi 3 as well; not tested there yet), AmigaOS 3.2, HDMI 1920x1080 @ 60 Hz |
| Tested on the host | `make test`: the library core against the real card core (`core/hvs3_core.c`) with a simulated HVS clock, 0 failures |

Applications already using it: a clock, a turntable player (disc rotated by the GPU,
written straight into hvs.library buffers), a video player (I420 planes, zero copy
from the VideoCore decoder), 3D tests rendered by the V3D into hvs.library buffers.

## Card

hvs.library talks to `LIBS:Picasso96/VideoCore.card` through `HVS3_GetInterface`
(vector -42). Upstream VideoCore.card does not have it yet: the card side is proposed
to upstream as a separate pull request (portable core `core/hvs3_core.c`, the same
file used here by the host tests). Until it is merged, the library opens but every
session fails with `HVS_ERR_NO_DISPLAY`.

Capabilities the library takes from the card (`HVS3_CAP_*` in `core/hvs3_iface.h`):
scaled planes, I420 planes, I420 strong downscale (TPZ). The interface also has frame
capture and HDMI status calls used by tools, not by the library.

## What it does

- Objects created dynamically: sessions, buffers, groups, planes; no fixed tables.
- **Groups**: a set of planes moved, ordered (Z), scaled around a centre, shown or
  faded with one command. Plane positions are relative to the group.
- **Transactions**: `HVS_Begin` ... `HVS_Commit` make any number of changes visible
  in the same frame. A commit that exceeds a hardware limit is refused as a whole
  (`HVS_ERR_BUDGET`) and the screen stays as it was.
- **Free coordinates**: signed 32 bit, also off screen; the library clips (scaled
  planes too, with the scaler phase corrected) and fully hidden planes cost nothing.
- **Scrolling** a window inside a large buffer without redrawing (`HVS_PlaneScroll`).
- **Scaling**: per plane and per group, nearest or polyphase (Mitchell-Netravali).
- **Formats implemented**: ARGB8888, RGBA8888, XRGB8888, and I420 (BT.601 / BT.709,
  limited range) when the card has `HVS3_CAP_YUV`. Other formats in the header answer
  `HVS_ERR_UNSUPPORTED`: ask with `HVSA_FormatSupported`.
- **Memory safety**: buffers belong to the library and are freed only when the HVS no
  longer reads them (generation counters from the card), even if the application
  exits without closing.
- **Time**: `HVS_GetFrame` reads the HVS frame counter; `HVS_WaitFrame` and
  `HVS_WaitGeneration` sleep, no busy polling.
- **Z bands** (3.8): BACKDROP, WINDOWS, BAR, MENUS across both channels, reserved to
  one system session (a window manager).
- **GPU producers**: `HVSA_BusAddress` gives the VideoCore bus address of a buffer, so
  the VPU, QPU, V3D or the video decoder can write into it directly.

## Limits (measured on the hardware above)

| Limit | Value |
|---|---|
| Planes | 64 records per channel |
| Scale per axis, on screen / source | ARGB: 2/3 to 16x. I420: 2/3 to 8x, down to 1/16 with TPZ |
| Line buffer memory | 32768 words for the app planes of both channels (8 words per source pixel of width of each scaled plane) |
| Scanout load per screen row | Workbench width + sum of source width x max(1, source rows / screen rows) of the planes on that row must stay <= 7680 (`HVSA_RowLoadLimit`); about 9300 turned the HDMI output black for a moment |

## Not implemented yet

`HVS_SetNotify` (answers `HVS_ERR_UNSUPPORTED`), YUYV, NV12, RGB888, RGB565/555,
CLUT8, colour controls (brightness, contrast, saturation), importing application
memory (`HVSA_Memory`). Their `HVS_CAPF_*` bits are clear.

## Layout

```
card/       VideoCore.card changes as a patch series on upstream 99455de (see card/README.md)
core/       card side, shared with VideoCore.card: interface (hvs3_iface.h) and the
            portable card core (hvs3_core.c/h), used here only by the host tests
lib/src/    library.c (AmigaOS glue), h3core.c/h (portable core), memory.c, end.c
lib/include hvs/hvs3.h (public header), hvs/hvs3.sfd, clib/ inline/ proto/ (sfdc)
lib/tests/  host tests (test_h3core.c), record dump for 68k vs host (dump_zoom.c)
Autodocs/   hvs.doc
examples/   hvs3test (hardware test: INFO, DEMO, ZOOM, ERRORS, HOLD) and clock (a clock
            on the OVERLAY channel); build: m68k-amigaos-gcc -Os -m68020 -noixemul
            -Ilib/include -o Clock examples/clock/hvsclock.c
```

## Building

68k, bebbo's amiga-gcc 6.5 (`m68k-amigaos-gcc`):

```
cd lib
make                 # Linux / macOS / MSYS: out/hvs.library
make test            # host tests with HOSTCC (gcc or clang)
```

On Windows without make: `powershell -File lib\build-m68k.ps1 -Gcc <amiga-gcc folder>`.

The 3.13 binary above is reproduced byte for byte by these sources with amiga-gcc 6.5.
**Compiler note:** gcc 6.5 for m68k miscompiled `compose()` in `h3core.c` when
optimising (every scaled record dropped), so that function is built with
`optimize("O0")` on the 68k. After a change, compare the output of `tests/dump_zoom.c`
built for the 68k and run on the Amiga with the host one (`make test` writes
`out-host/dump_zoom.txt`).

## License

Mozilla Public License 2.0, see `LICENSE` (the licence of Emu68). The files in `core/`
are also proposed for VideoCore.card under the same licence.

## AI disclosure

Claude (Anthropic) and earlier Codex (OpenAI) were used to design and write this code,
its tests and this documentation. Every hardware result above was measured on the
author's machine.
