# Sensus apps (mastersimk)

Two apps for Volvo Sensus **IHU 3.2** in this repository:

* **fmplay Radio** (`0x000000E3`) — online radio, 177 stations of fmplay.ru, with AAC playback.
* **Road Watch** (`0x000000E2`) — a probe: shows the car's position and the road sign the unit reports,
  and logs what the unit answers (see [Road Watch](#road-watch) below).

---

# fmplay Radio

Online radio for Volvo Sensus head units (**IHU 3.2**, Windows Embedded CE 7, ARM, Qt 5.1):
the 177 stations of [fmplay.ru](https://fmplay.ru) with their logos, on a tile and in a list, with
AAC playback through the unit's own sound device.

This repository is **both** the app's source **and** a [Homebrew](https://github.com/aaayd/SPAppstore)
repository, so the app can be installed on a car without a USB stick:

> **Heads-up:** fmplay Radio moved from `0x000000E1` to `0x000000E3` — the default store
> (aaayd/SPAppstore-Repo) now has *Screen Off 1.0.0* on `0xE1`, and two apps with one
> PackageID would install over each other. If you had 0.4.3 or older, uninstall it first
> (Homebrew → Installed → fmplay Radio → Uninstall), then install 0.4.8.

- **Homebrew** → *Repositories* → *Add repository* → `mastersimk/Sensus-app`,
  then install **fmplay Radio**.
- Or take `packages/0x000000E3-0.4.8.vbf` and put it in the root of a FAT32 stick: the car offers a
  *Gracenote update*, which installs it.

| | |
|---|---|
| Package ID | `0x000000E3` |
| Part number | `31667039` (VBF carrier; manifest part `49000227AA`) |
| IHU | **3.2 only** (built for the Cortex-A15) |
| Category | media (`AudioPriority 0` — gets the car's sound and the knob buttons) |
| Version | 0.4.8 |

## What it does

* **The catalog** is the public JSON the fmplay site itself uses
  (`https://fmplay.ru/stations_mobile.json` → `stations_mobile.php`): name, logo, and up to four
  stream URLs per station.
* **The tile** shows the logo, the name, `Playing`, and a **Stop** button.
* **The list** shows every station with its logo and highlights the one that is playing.
* **The logos**: Qt Quick's `Image` cannot fetch `http(s)` on this unit, so the program downloads
  the pictures itself over ws2 (plain `http://fmplay.ru/500x500/transparent_<logo>`) into
  `<data>\img\` in the background and hands QML local `file:///` URLs. A picture already on disk is
  used at once.
* **The sound**: HTTP → AAC (Helix decoder, fixed point) → `waveOut` of the unit, four buffers in a
  pool so the stream does not stutter.

## Network on the unit

The unit blocks outgoing traffic by default, and its internet may live not on the default route but
on an adapter with a gateway (the tethered phone). fmplay therefore opens the connection the same
way [Homebrew](https://github.com/aaayd/SPAppstore) does:

- **Permit (QVICIFStreamCore)**: the unit opens a destination only after the app's view registers the
  address with the unit's network framework (`QtVictoriaIF.dll`: `SetOnEventCallback`,
  `RequestStreamConnection(<url>, 1, 0, "")`, `RequestStreamControl(0)`; status 0 in the callback, or two
  seconds without any, is a grant). **The URL names the real scheme and port of the destination** —
  `http://<host>:80/` for the catalog, `http://<host>:8000/` for a stream — because the unit opens the
  address only for the port it is given: asking for `https://<host>:443/` while connecting to port 80
  leaves the connection blocked (`10013`). If the unit refuses the real port, the app asks for
  `https://<host>:443/` as Homebrew 1.7.0 does, so the behaviour is never worse than before.
  The Qt thread does this in `net_permit.cpp` before any host is contacted; on a PC without the DLL
  the step is skipped.
- **Firewall (WFP)**: hard-permit rules (`fwpuclnt.dll`, flag 8, action `0x1002`) for TCP 80, 443,
  8000 and UDP 53 — set once at start-up in `net_fw.c`. Without them `connect` returns `10013`.
- **Host name**: a literal IPv4 address is used as is; only real names go to `gethostbyname`.
- **Connect**: `socket(AF_INET, SOCK_STREAM, IPPROTO_TCP)` in non-blocking mode (`FIONBIO`), then
  `select` in 250 ms steps (write-set = connected, except-set = error → `getsockopt(SO_ERROR)`),
  then back to blocking — as in Homebrew's `pl_connect`.
- **No route (10050 / 10051 / 10065)**: a `/32` host route to the destination through the internet
  adapter's gateway (`CreateIpForwardEntry`, `net_route.c`), the socket bound to that adapter
  (`bind_internet`), and the connect retried.

Errors are shown on the tile as text (`The firewall blocked the connection`, `No route to the
catalog server`, `Catalog error N`, …) and every step is logged; see *Logs on the unit* below.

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

## Build

```sh
pip install ziglang pillow
python build.py --app app                 # app/build/pkg: the folder as it sits on the unit
python build.py --app app usb BL          # app/build/usb: the .vbf; the letters are the sw_version
```

The two letters of `sw_version` are bumped with every release: 0.4.8 is `BL`, so the next build is
`BM`.

The toolchain is in `ihu/` — from [Sensus-CarPlay-Core](https://github.com/nis057489/Sensus-CarPlay-Core)
(MIT; the build tools are aaayd's from [SPAppstore](https://github.com/aaayd/SPAppstore), PolyForm
Noncommercial), which got them from [OpenIHU](https://github.com/x119/OpenIHU).

## Layout

```
app/src/main.cpp     entry point, the two threads (catalog, player status)
app/src/shell.cpp    HMI handshake (IVIExtension.dll) and the bridge to the page; hand-written Qt meta-object
app/src/fmplay.c     HTTP over ws2.dll (non-blocking connect, select, SO_ERROR), the JSON reader of the catalog
app/src/net_route.c  /32 host route and bind to the internet adapter (GetAdaptersInfo, CreateIpForwardEntry)
app/src/net_fw.c     WFP hard-permit rules for the unit's firewall
app/src/net_permit.cpp  QVICIFStreamCore host registration for the unit's network framework (permit)
app/src/aac_out.c    the ring buffer, AACDecode(), waveOut with four buffers
app/qml/main.qml     the page: the tile and the list (QtQuick 2.0 only)
ihu/aac/             libhelix AAC, ported to build with zig's clang for Thumb-2
web/                 the same page in HTML5, for the browser: index.html, serve.py, a catalog copy
```

## Logs on the unit

```
<app folder>\data\out\radio.log                     this app's own log (kept under 64 KiB)
\HDD3\homebrew\logs\fmplayRadio\view.log            the shared folder: this run
\HDD3\homebrew\logs\fmplayRadio\view.1.log          the run before, and so on to .9
```

The shared folder is the one all homebrew apps write to (the rules and `applog.h` are in
[aaayd/SPAppstore](https://github.com/aaayd/SPAppstore): `docs/logging.md`): a new file at each
start, the nine before kept, a new file after 512 KB, plain ASCII with CR LF. It works without
Homebrew installed; if `\HDD3` is not there, only the own log is written.

The same log is copied to removable media when one is plugged in:

```
\SD\homebrew\logs\fmplayRadio\view.log       SD card
\UH1\homebrew\logs\fmplayRadio\view.log      USB mass storage
```

Same layout, same rules (a new file at each start, .1…9 kept). A drive that is not there is simply
skipped, and the app works the same if nothing can be written.

## Licence

The app is GPL-2.0; `ihu/openihu/` is MIT, `ihu/` (build tools) is aaayd's under PolyForm
Noncommercial 1.0.0, `ihu/aac/` is RealNetworks' Helix under the RPSL. Station data belongs to
fmplay.ru; the app only reads it.

Not affiliated with Volvo, Apple, Google or fmplay.ru. Installing unofficial software can damage a
head unit; you do it at your own risk.


---

# Road Watch

A small probe app on the centre screen: the car's position (GNSS) and the road sign the unit reports
(ADAS), plus the raw answer in the bottom field. It writes every line to the shared log folder and
copies it to removable media:

```
\HDD3\homebrew\logs\RoadWatch\view.log
\SD\homebrew\logs\RoadWatch\view.log
\UH1\homebrew\logs\RoadWatch\view.log
```

| | |
|---|---|
| Package ID | `0x000000E2` |
| Package | `packages/0x000000E2-0.1.2.vbf` |
| IHU | 3.2 only |
| Version | 0.1.2 |

How it works:

* **Position** — `QtVictoriaIF.dll`, `QVICIFLocation`: the same calls Nearby makes in a car
  (`GetInstance`, `Initialize`, `SetOnEventCallback`, `RequestGNSSData(1)`), callback at slot 1.
  The values are thousandths of an arcsecond, turned into degrees as Nearby's `glue.c` does.
* **Sign (ADAS)** — `QtVictoriaIF.dll`, `QVICIFCarStat`: `GetInstance`, `Initialize`,
  `AddEventCallback`, `RequestADASInformation`. The interface `AbstractQVICIFCarStatCallBack` is not
  documented: which slot carries the ADAS data is unknown. So every one of the 32 slots of the
  callback table is its own function that logs the slot number and the three arguments; a trip with
  this app on will show which slot is the ADAS one.

What is not known yet: whether the unit answers the ADAS request at all, and what the bytes in the
callback mean. The app only asks; it writes nothing to the car.
