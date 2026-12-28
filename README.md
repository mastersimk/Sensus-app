# fmplay Radio

Online radio for Volvo Sensus head units (**IHU 3.2**, Windows Embedded CE 7, ARM, Qt 5.1):
the 177 stations of [fmplay.ru](https://fmplay.ru) with their logos, on a tile and in a list, with
AAC playback through the unit's own sound device.

This repository is **both** the app's source **and** a [Homebrew](https://github.com/aaayd/SPAppstore)
repository, so the app can be installed on a car without a USB stick:

- **Homebrew** → *Repositories* → *Add repository* → `mastersimk/Sensus-app`,
  then install **fmplay Radio**.
- Or take `packages/0x000000E1-0.1.0.vbf` and put it in the root of a FAT32 stick: the car offers a
  *Gracenote update*, which installs it.

| | |
|---|---|
| Package ID | `0x000000E1` |
| Part number | `31667039` |
| IHU | **3.2 only** (built for the Cortex-A15) |
| Category | media (`AudioPriority 0` — gets the car's sound and the knob buttons) |
| Version | 0.1.0 |

## What it does

* **The catalog** is the public JSON the fmplay site itself uses
  (`https://fmplay.ru/stations_mobile.json` → `stations_mobile.php`): name, logo, and up to four
  stream URLs per station.
* **The tile** shows the logo, the name, `Playing`, and a **Stop** button.
* **The list** shows every station with its logo and highlights the one that is playing.
* **The sound**: HTTP → AAC (Helix decoder, fixed point) → `waveOut` of the unit, four buffers in a
  pool so the stream does not stutter.

## See it in a browser, without a car

`web/` is the same page and the same catalog, in HTML5 — it runs on this PC:

```sh
python web/serve.py            # then open http://127.0.0.1:8777/
```

It shows the tile and the list with the station logos, plays the streams through the browser's own
`<audio>` (the unit uses Helix + `waveOut` instead), and has three layouts — full view, the tile and
the loading state — that match `layoutState` 4 / 3 / 2 in `app/qml/main.qml`. `web/stations_mobile.json`
is a copy of the catalog, so the page works without CORS; the select on the right can fetch the live
catalog directly or through a proxy.

## Sensus Emulator — run any homebrew app on a PC

`SensusEmulator` is a Windows tool that runs **any** homebrew app the way it appears on the unit —
not just this one. It unpacks a package (`.zip` or `.vbf`), runs its QML with a real Qt Quick engine
in a 768×1024 window, and emulates the app's loopback service and internet access. fmplay Radio runs
in it too: the catalog is fetched live from fmplay.ru, so the station list behaves as on the unit
(sound is not played).

```bat
build_exe.bat                        :: -> dist\SensusEmulator.exe  (single file, no install)
SensusEmulator.exe --run <package>    :: open a package straight away
```

Pick a `.vbf`/`.zip` in the window (or drag it in), the package checks run, and
*Запустить приложение* opens the app. See the emulator's own `README.md` for the full feature list,
architecture and the apps it covers (the SPAppstore apps and fmplay Radio).

## Build

```sh
pip install ziglang pillow
python build.py --app app                 # app/build/pkg: the folder as it sits on the unit
python build.py --app app usb AA          # app/build/usb: the .vbf for a stick or for this repository
```

The toolchain is in `ihu/` — from [Sensus-CarPlay-Core](https://github.com/nis057489/Sensus-CarPlay-Core)
(MIT; the build tools are aaayd's from [SPAppstore](https://github.com/aaayd/SPAppstore), PolyForm
Noncommercial), which got them from [OpenIHU](https://github.com/x119/OpenIHU).

## Layout

```
app/src/main.cpp     entry point, the two threads (catalog, player status)
app/src/shell.cpp    HMI handshake (IVIExtension.dll) and the bridge to the page; hand-written Qt meta-object
app/src/fmplay.c     HTTP over ws2.dll, the JSON reader of the catalog
app/src/aac_out.c    the ring buffer, AACDecode(), waveOut with four buffers
app/qml/main.qml     the page: the tile and the list (QtQuick 2.0 only)
ihu/aac/             libhelix AAC, ported to build with zig's clang for Thumb-2
web/                 the same page in HTML5, for the browser: index.html, serve.py, a catalog copy
tests/               render the page on a PC; run the very .exe in a Unicorn ARM emulator
```

## Tests

```sh
pip install PySide6                    # renders app/qml/main.qml on this PC -> build/page.png
python tests/render_page.py

pip install "unicorn>=2"               # runs FmRadio.exe itself, with stand-ins for WinCE/Qt
python build.py --app app
python tests/test_unit_lysview.py show
```

## Logs on the unit

```
<app folder>\data\out\radio.log
```

## Licence

The app is GPL-2.0; `ihu/openihu/` is MIT, `ihu/` (build tools) is aaayd's under PolyForm
Noncommercial 1.0.0, `ihu/aac/` is RealNetworks' Helix under the RPSL. Station data belongs to
fmplay.ru; the app only reads it.

Not affiliated with Volvo, Apple, Google or fmplay.ru. Installing unofficial software can damage a
head unit; you do it at your own risk.
