# Changelog

- **3.17** (28.11.2026) Fixed recovery after a refused outer commit; environment limits are reread for each session; the maximum CORE clock is used for the cycle budget.
- **3.16** (28.11.2026) Default row-load limit 8064 and scaler-time guard 85%; environment overrides added.
- **3.15** (28.11.2026) Added row-cycle attributes, CORE-clock based scaler-work checking and optional 4 KiB-aligned buffers.
- **3.14** (21.11.2026) Added the optional-accelerator path and `ENV:HVS_OFF`.
- **3.13** (20.11.2026) Corrected I420 colour-conversion words and BT.709 field placement.
- **3.12** (19.11.2026) Restored the conservative per-row scanout limit.
- **3.11** (19.11.2026) Added staged scene load/error attributes.
- **3.10** (19.11.2026) Exposed the working PIP capability.
- **3.9** (19.11.2026) Added per-row scanout-load checks.
- **3.8** (18.11.2026) Added cross-channel Z bands.
- **3.7** (18.11.2026) Added I420 downscaling with TPZ.
- **3.6** (17.11.2026) Added I420 buffers and colour-space selection.
- **3.5** (17.11.2026) Fixed expunge of retired buffers.
- **3.4** (17.11.2026) Added `HVSA_BusAddress`.
- **3.3** (17.11.2026) Fixed zoom and worked around the m68k compiler optimization bug.
- **3.1** (17.11.2026) Added plane and group scaling.
- **3.0** (17.11.2026) First release.