# VideoCore.card with the HVS3 interface

hvs.library needs [VideoCore.card](https://github.com/michalsc/VideoCore.card) (Michal Schulz) with
the HVS3 interface (vector -42). The changes are not upstream yet.

`VideoCore.card-HVS3-B15-on-99455de.mbox` is the series of 7 commits on top of upstream `main`
99455de (`git am` applies it): the display list switch fix, RAM shadows of the in-place words, the
portable card core (the same `core/` files of this repository), the application channels, the frame
capture through channel 2 + TXP, the HDMI status bits, and the colour constants.

Built with the upstream CMake files (amiga-gcc 6.5, Release) and the version string of our test
build ("git:99455de+HVS3-B15") it gives byte for byte the `VideoCore.card` of the test package
(36600 bytes, SHA-256 2f9cf15256a0fc7b54be9e33ee0877af5640172379a954cd1978db31fb7b8f0f).

```
git clone --recursive https://github.com/michalsc/VideoCore.card
cd VideoCore.card && git checkout 99455de && git submodule update
git am /path/to/VideoCore.card-HVS3-B15-on-99455de.mbox
```

The original card is Michal Schulz's work; our changes are offered to him under MPL-2.0.
VC4 only (Raspberry Pi 3 / Zero 2); on VC6 the card behaves as upstream.
