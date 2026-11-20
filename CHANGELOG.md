# Changelog

All versions tested on an Amiga 1200 + PiStorm32-lite + Raspberry Pi 3 unless noted.

- **3.13** (20.11.2026) I420 colour conversion words as Linux vc4 (BT.709 had the
  coefficients in the wrong fields: pictures orange-brown; BT.601 Cr->R 409/256).
- **3.12** (19.11.2026) per-row scanout limit back to 7680 (artefacts and HDMI off
  were seen at ~8017 under the 3.11 limit).
- **3.11** (19.11.2026) `HVSA_RowLoad` / `HVSA_SceneError` on a session: the load and
  the error of the scene the next commit would publish.
- **3.10** (19.11.2026) `HVS_CAPF_PIP` set (the PIP channel worked since 3.0).
- **3.9** (19.11.2026) scanout load per screen row checked at commit (`HVS_CAPF_ROWLOAD`).
- **3.8** (18.11.2026) Z bands for a window manager (`HVSA_Band`, `HVSA_SystemSession`).
- **3.7** (18.11.2026) I420 planes down to 1/16 with the card's TPZ (`HVS_CAPF_DOWNSCALE`).
- **3.6** (17.11.2026) I420 buffers and planes, `HVSA_ColorSpace`.
- **3.5** (17.11.2026) expunge frees the buffers already retired (the library no longer
  stays in memory after the last close).
- **3.4** (17.11.2026) `HVSA_BusAddress` for GPU producers.
- **3.3** (17.11.2026) zoom fixes; `compose()` built at -O0 on the 68k (gcc 6.5).
- **3.1** (17.11.2026) plane and group scaling (needs scaled records in the card).
- **3.0** (17.11.2026) first version: sessions, buffers, groups, planes, transactions,
  generations, free coordinates, frame counter.
