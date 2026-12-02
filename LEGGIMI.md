# hvs.library 3.17 — LEGGIMI

Piani hardware dell’Hardware Video Scaler (HVS) VideoCore IV per applicazioni AmigaOS 3 su Emu68/PiStorm. Funziona **solo sul Raspberry Pi 3 (VideoCore IV)**. Raspberry Pi 4/CM4 (VideoCore VI), Pi Zero 2 e altre schede non sono supportati.

La libreria compone, muove, scala, sfuma e ordina rettangoli delle applicazioni sopra lo schermo P96. VideoCore.card rimane l’unico componente che scrive la display list HVS; hvs.library consegna record validati tramite l’interfaccia HVS3 proposta nella PR 2, basata su upstream `99455de`.

## Requisiti e versione

- Raspberry Pi 3 con VideoCore IV, AmigaOS 3 ed Emu68/PiStorm.
- VideoCore.card con le modifiche HVS3. Senza queste modifiche le sessioni restituiscono `HVS_ERR_NO_DISPLAY`.
- hvs.library 3.17: 25.508 byte, SHA-256 `5ae47ac384e15abf9133e6f024932dbb44c16440cdc044360be4bfa14c10d327`.
- Card B15 provata: 36.600 byte, SHA-256 `2f9cf15256a0fc7b54be9e33ee0877af5640172379a954cd1978db31fb7b8f0f`.
- Test host: PASS, 0 errori.

Né hvs.library né le modifiche proposte a VideoCore.card contengono codice ARM. Il build Emu68 standalone usato nelle prove AmigaPi3 contiene invece codice ARM del progetto: è infrastruttura di prova e non appartiene ai due repository.

## Prove fino al 20 novembre 2026: A1200 + PiStorm32-lite

| Campo | Risultato |
|---|---|
| Macchina | Amiga 1200, PiStorm32-lite, Raspberry Pi 3 Model B Rev 1.2 |
| Kernel | Emu68 1.1.0-beta.1 modificato e non ufficiale, `Emu68-cma-44099093.gz` |
| Video | AmigaOS 3.2, HDMI 1920x1080 a circa 60 Hz |
| Software | VideoCore.card B15; hvs.library fino alla 3.13 per le misure eseguite entro il 20 novembre |
| Risultati | Piani HVS3, scaling, I420, due client, cambi di modo e programmi P96 a schermo intero; 1.800/1.800 liste nella prova a due client |
| Limite della prova | Stato di alimentazione/throttling e clock CORE non registrati; queste prove non fissano soglie prestazionali sicure |

## Prove successive: Raspberry Pi 3 standalone (AmigaPi3)

| Campo | Risultato |
|---|---|
| Macchina | Raspberry Pi 3 Model B Rev 1.2 senza A1200 e senza PiStorm |
| Kernel | Build Emu68 standalone modificato/non ufficiale, con codice ARM del progetto; versione e SHA esatti: **MISURE DA INSERIRE** |
| Software | VideoCore.card B15 e hvs.library 3.17 |
| Installazione verificata | Card `2f9cf152…`; libreria `5ae47ac3…` |
| Misure | `throttled`, clock CORE, dati grezzi e valori prima/durante/dopo: **MISURE DA INSERIRE** |
| Limite della prova | Non riprova il percorso A1200/PiStorm; le misure precedenti non registravano alimentazione e clock CORE |

## Compilazione

Con bebbo amiga-gcc 6.5:

```sh
cd lib
make
make test
```

Su Windows senza `make`:

```powershell
powershell -File lib\build-m68k.ps1 -Gcc <cartella-amiga-gcc>
```

I sorgenti riproducono byte per byte la 3.17 con bebbo gcc 6.5.0b 250215183648. `compose()` viene compilata a `-O0` su m68k perché quel compilatore la compilava in modo errato con ottimizzazione.

## Fonti e riferimenti

Alcune parti rivolte all’hardware sono state scritte dopo aver studiato il driver Linux vc4 come documentazione hardware. Non è stato copiato codice Linux.

| Parte del progetto | Riferimento Linux vc4 | Uso come documentazione |
|---|---|---|
| `lib/src/h3core.c`, `lib/src/h3core.h` | `drivers/gpu/drm/vc4/vc4_plane.c` (`vc4_plane_calc_load`) | Modello del lavoro dello scaler e conteggio dei cicli per riga |
| `core/hvs3_core.c`, `core/hvs3_iface.h`, `lib/src/h3core.c` | `drivers/gpu/drm/vc4/vc4_plane.c` | Record I420, modi di scala, regole unity e line buffer |
| `core/hvs3_iface.h` | `drivers/gpu/drm/vc4/vc4_regs.h` | Campi HVS e disposizione CSC BT.601/BT.709 |
| `VideoCore.card/src/hvs3_card.c` proposto | `drivers/gpu/drm/vc4/vc4_txp.c`, `vc4_regs.h` | Cattura TXP e interpretazione dei registri di canale/stato |

Il driver Linux è stato usato come documentazione dell’hardware; nessun codice è stato copiato. Sessioni, gruppi, transazioni, generazioni, fasce Z, anelli di liste, code e ombre sono architettura del progetto.

Claude (Anthropic) e Codex (OpenAI) sono stati usati per progettazione, implementazione, test e documentazione. Le misure hardware indicate sono state eseguite sull’hardware elencato, non dagli strumenti di IA.

## Licenza

Mozilla Public License 2.0; testo completo in `LICENSE`. I file sorgente del progetto hanno l’intestazione MPL-2.0.