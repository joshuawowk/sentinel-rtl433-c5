# Sentinel 433 MHz decoder add-on

Firmware for the ESP32-C5 companion radio of [Sentinel](https://github.com/joshuawowk/Sentinel-Tab5)
that decodes 433.92 MHz sensors and remotes with the [rtl_433](https://github.com/merbanan/rtl_433)
decoders, through this fork of [rtl_433_ESP](https://github.com/NorthernMan54/rtl_433_ESP). It is a
separate firmware image: Sentinel's own C5 radio service is a different image, and the Tab5's
companion radio firmware manager switches between them.

This add-on is free software under the GNU General Public License, version 3 or later
([LICENSE.txt](../LICENSE.txt)), like the code it is built from. It is not covered by Sentinel's
PolyForm or commercial licenses.

**Receive only.** Nothing in it transmits.

## Hardware

A Seeed XIAO ESP32-C5 with a CC1101 module for 433 MHz (Ebyte E07-433M20S), wired as on Sentinel's
C5 board:

| Signal | XIAO C5 GPIO |
| --- | --- |
| SPI2 SCK / MOSI / MISO | 6 / 7 / 2 |
| CC1101 CS | 3 |
| CC1101 GDO0 (received data) | 4 |
| CC1101 GDO2 | not wired |
| SD card CS (same bus; held high) | 10 |
| UART0 TX to the Tab5 (D6) | 11 |
| UART0 RX from the Tab5 (D7) | 12 |

On today's board the CC1101 and the nRF24 use the same CS and GPIO4 lines, so only one of them can
be fitted.

## What it sends

One JSON object per line, on UART0 at 115200 8N1 (the link to the Tab5) and on the USB serial port.
Lines that are not JSON (the ESP32-C5's boot messages) can appear on UART0 after a reset; skip any
line that does not start with `{`.

- **Decoded messages** are rtl_433 JSON, unchanged, with the `model` key:
  `{"model":"Acurite-Tower","id":2043,"channel":"B",...,"protocol":"...","rssi":-74,...}`
- **The add-on's own lines** carry a `sentinel` key:
  - `hello`, sent at boot and on request:
    `{"sentinel":"hello","name":"sentinel-rtl433-c5","version":"0.1.0","license":"GPL-3.0-or-later","source":"https://github.com/joshuawowk/sentinel-rtl433-c5/tree/v0.1.0","radio":"CC1101","frequency_mhz":433.92,"receive_only":true,"receiving":true}`
  - `status`, on request: uptime, whether the receiver runs, signal and message counters, RSSI.
  - `error`: `{"sentinel":"error","error":"CC1101 not found or not responding"}` at boot when the radio
    does not start, or `unknown command`.

## Commands

Send one JSON line on UART0 or USB: `{"cmd":"hello"}` or `{"cmd":"status"}`.

## Build

[Arduino CLI](https://arduino.github.io/arduino-cli/) with the Arduino ESP32 core 3.3.12 (3.x
supports the ESP32-C5) and RadioLib 7.7.1, the versions CI uses:

```sh
arduino-cli core install esp32:esp32@3.3.12
arduino-cli lib install "RadioLib@7.7.1"
arduino-cli compile --fqbn esp32:esp32:esp32c5:CDCOnBoot=cdc --library . \
    --export-binaries --output-dir build sentinel/sentinel_c5
```

Pins and radio options are in [sentinel_c5/build_opt.h](sentinel_c5/build_opt.h). The core applies
that file to the library as well as to the sketch.

CI ([.github/workflows/sentinel.yml](../.github/workflows/sentinel.yml)) builds every pull request.
On `main`, when [sentinel_c5/version.h](sentinel_c5/version.h) names a version that has no release
yet, it publishes release `v<version>` with the whole image and the application image.

## Flash

The C5's EN and BOOT pins are not wired to the Tab5, so flash over the C5's own USB-C port:

```sh
esptool.py --chip esp32c5 write_flash 0x0 sentinel-rtl433-c5-v0.1.0.bin
```

## Keeping up with rtl_433_ESP

Everything Sentinel adds is in `sentinel/`, `.github/workflows/sentinel.yml` and a note at the
top of `README.md`. The only upstream line changed is the library path in
`examples/OOK_Receiver/platformio.ini`, which named the checkout `rtl_433_ESP`; the rest is upstream. To take upstream changes:

```sh
git remote add upstream https://github.com/NorthernMan54/rtl_433_ESP
git fetch upstream && git merge upstream/main
```
