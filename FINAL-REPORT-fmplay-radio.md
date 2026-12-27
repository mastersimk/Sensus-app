# fmplay Radio — an online radio app for Volvo Sensus (IHU 3.2)

**Final report · 2026-12-27**
Project: `C:\qemu-volvo\fmradio\` · Installer: `app/build/usb/fmplayRa_v0.1.0.vbf`

---

## 1. What was built

A Qt/QML application for Volvo SPA Sensus head units (**IHU 3.2**, Windows Embedded CE 7, ARM,
Qt 5.1) that plays the stations of **fmplay.ru**: a catalog of 177 stations with logos, a tile that
shows what is playing, and AAC playback through the unit's own sound device.

| Part | File | State |
|---|---|---|
| Entry point, threads | `app/src/main.cpp` | ✅ built |
| HMI handshake, QML bridge | `app/src/shell.cpp` | ✅ built, hand-written Qt meta-object |
| Station catalog (HTTP + JSON) | `app/src/fmplay.c` | ✅ built, ws2.dll only |
| AAC player (stream → PCM → waveOut) | `app/src/aac_out.c` | ✅ built, 4-buffer pool |
| Page (tile + list of logos) | `app/qml/main.qml` | ✅ built, QtQuick 2.0 only |
| Log | `app/src/log.cpp` | ✅ built |
| AAC decoder | `ihu/aac/` (libhelix) | ✅ ported, generic C |

**Output:** `FmRadio.exe` 118 784 bytes · package 142 kB · **VBF 111 440 bytes** (part `31667039AC`,
PackageID `0x000000E1`).

---

## 2. Where the data comes from

The APK `FMPLAY-v2.4.18` was unpacked (`classes.dex`, `libffmpegJNI.so`, 24 MB) and the data path
read out of it:

```
https://fmplay.ru/stations_mobile.json  →  301 →  http://109.239.133.242/stations_mobile.php
{
  "silver": {
    "name": "Серебряный Дождь", "logo": "img/silver.jpg", "category": "fed", "position": "0",
    "url":     "http://23.105.253.148/silver32.aacp?radiostatistica=IRP_FMPlay",
    "url_hi":  "http://109.239.133.138:8000/silver-48.aac",
    "url_low": "http://109.239.133.138:8000/silver-24.aac",
    "xtra_low":"http://109.239.133.138:8000/silver-16.aac",
    "root":    "https://api.fmplay.ru/silver/"
  }, … 177 stations
}
```
- **categories:** `fed` 66, `reg` 75, `int` 33, `other` 1, `rezerv` 2
- **logos:** `https://pic.fmplay.ru/<logo>`
- **streams:** AAC (`.aac`, `.aacp`) over **plain HTTP**, progressive — not HLS
- **the app's own API** (`api.fmplay.ru/api/v1/…`: `auth/create-user`, `auth/verify-code`,
  `stations/custom`, `users/profile`) needs an account and is **not used** by this app

---

## 3. How it works

```
main.cpp
  ├─ args_get()            command line "0xE1 0x<id> …" — QtArbiter needs it
  ├─ QGuiApplication + QQuickView(768×1024, see-through)
  ├─ shell_start()         IVIExtension.dll → QIVIBuiltInSystemUI (position, tile, frames)
  ├─ view->setSource(qml\main.qml)
  ├─ thread fetch_catalog  GET → fm_stations_json() → shell_set_catalog()
  └─ thread follow         the player's state → the page's status line

shell.cpp
  ├─ hand-written Qt meta-object: signal onChose(QString,QString), slots onWill/onDid/onFrame/onStop
  ├─ link_signal("stationChosen(QString,QString)" → "onChose(QString,QString)")
  ├─ LayoutInfo → safeX/safeY/safeWidth/safeHeight/layoutState in the page
  └─ catalog → one "key\tname\tlogo\turl" line per station

fmplay.c                 ws2.dll: socket/connect/send/recv/gethostbyname; own JSON reader; own str_* helpers
aac_out.c                ring 96 kB → AACDecode() (libhelix) → PCM 16-bit → waveOut (4 buffers)
main.qml                 Tile with logo + name + status + Stop; ListView of 92 px rows with 72 px logos
```

### Patches the port of libhelix needed
| Problem | Fix |
|---|---|
| `assembly.h` picked the MSVC branch (zig defines `_WIN32`) | `!defined(__clang__)` on the first branch |
| ARM branches use MS-style `__asm { smull }` — impossible in Thumb-2 | replaced by a **generic C** branch (`MULSHIFT32` through `long long`, own `CLZ`, `CLIP`, `MADD64`) |
| `ASSERT(x)` → `__asm int 3` | `((void)0)` |
| `helix_malloc/free`, `malloc/free`, `printf` | `ihu_alloc`/`ihu_free`, no-op |
| `hlxclib/stdlib.h`, `ConfigHelix.h`, `utils/helix_pgm.h` | written/copied |

---

## 4. Checks that were run

### 4.1 The page, rendered on a PC (`tests/render_page.py`, PySide6, offscreen)
Picture `build/page.png`, 768×1024: the tile with «Серебряный Дождь», the green `Playing`, the
**Stop** button, ten 92-px rows with the selected one in green and «now playing». Cyrillic renders
with the Roboto taken from the fmplay APK (`app/qml/fonts/`).

### 4.2 The very executable in an ARM emulator (`tests/test_unit_lysview.py`, Unicorn)
```
ok     FmRadio.exe starts                    ← PE, CRT0, entry point, imports
ok     nothing is said to the unit unasked   ← HMI handshake is correct
ok     the page has the list                 ← main.qml loaded, properties arrived
ok     and still knows what the menu itself said
ok     no write behind a block of memory
```
The remaining `FAILED` lines belong to the CarPlay checks of the test (748×856 size, iPhone frames,
`DiPO.exe`) — the radio has none of that by design.

**A real bug was found this way:** the path was `\qmlmain.qml` (a backslash lost in the C string).
Fixed to `\qml\main.qml`; it would otherwise have shown up only in the car.

### 4.3 The package, verified by an independent tool (`venraij/aoihu`, `tools/vbf_make.py verify`)
```
blob0 … blob11:  crc16 OK        (each blob)
file_checksum OK                 (CRC-32 IEEE over the region)
```
Contents after decoding:

| blob | size | what |
|---|---|---|
| 0 | 1 403 | file descriptor (destinations and sizes) |
| 1 | 118 784 | **FmRadio.exe** |
| 2 | 9 944 | ManifestFile.ini (UTF-16) |
| 3–6 | 1 960 / 1 960 / 2 118 / 5 255 | app_pane.png, icon.png, mini.png, tile_icon.png |
| 7 | 1 086 | licenses/openihu.txt |
| 8 | 4 878 | **qml/main.qml** |
| 9 | 40 | placeholder |
| 10–11 | 1 960 each | APPICON / OTAICON |

### 4.4 PackageID
Taken from `aaayd/SPAppstore-Repo/spappstore.json`: taken are `0x81, 0xB9, 0xD0, 0xD3, 0xD5,
0xD9, 0xDA`; **`0xE1` is free** — that is ours.

---

## 5. Installing on the car

1. Format a stick as **FAT32**; put the `.vbf` in its **root** (no folder); remove any other `.vbf`.
2. Plug it in — the car offers a **Gracenote update**: that is this app; install it.
3. Leave the stick in, lock the car and wait **4–5 minutes**.
4. Unlock, switch on; **fmplay Radio** appears among the apps.
5. First run: the catalog is fetched (177 stations), the list shows logos, a tap starts a stream.

*If the car says “a newer version is installed”, rebuild with higher letters:* `python build.py
--app app usb AD`.

**Logs on the unit:** `<app folder>\data\out\radio.log` — the network, the decoder and the sound
device write there; it is the first thing to read if something is wrong.

---

## 6. What is still untested, and the risks

| Item | Risk | What to do if it fails |
|---|---|---|
| `waveOutOpen` with `WAVE_MAPPER (-1)` on `wavedevRG1/RG2/CA1/HF` | medium — the unit's audio path is Volvo-specific | read `radio.log`; try the other device names; fall back to the mixer API |
| AAC-LC vs HE-AAC/SBR in the streams | low — Helix is built with SBR | check the frame info in the log |
| Stream start latency (4×8 kB pool ≈ 0.37 s) | low | raise `POOL` to 8–16, pre-fill the ring before opening the device |
| Station changes between the catalog and the car | low | the URL is taken from the catalog at the moment of the tap |

**Not implemented:** favourites, search, categories filter, now-playing metadata (ICy), sleep timer.
The page has the place for them.

---

## 7. Sources and licences

- **fmplay.ru catalog** — public JSON of the site; the app only reads it, nothing is re-hosted.
- **libhelix AAC** (RealNetworks, RPSL) — `ihu/aac/`; fixed point, no floating point, no C library.
- **toolchain and manifest** — from `nis057489/Sensus-CarPlay-Core` (`ihu/`, MIT + PolyForm
  Noncommercial for the build tools, by aaayd from SPAppstore).
- **HMI handshake** — SPAppstore → SensusAuto → sls13n's sensus-sdk, as in CarPlay Core.
- **VBF verification tooling** — `venraij/aoihu`, `tools/vbf_make.py`, `tools/vbf_inspect.py`
  (LZSS EI=10/EJ=4, CRC16 CCITT-FALSE, CRC-32 IEEE).
- **Roboto** (Apache 2.0) — taken from the fmplay APK for the PC preview only.

---
---

# fmplay Radio — онлайн-радио для Volvo Sensus (IHU 3.2)

**Финальный отчёт · 2026-12-27**
Проект: `C:\qemu-volvo\fmradio\` · Установочный файл: `app/build/usb/fmplayRa_v0.1.0.vbf`

---

## 1. Что сделано

Приложение на Qt/QML для IHU **3.2** (Volvo SPA Sensus, Windows Embedded CE 7, ARM, Qt 5.1),
которое играет станции **fmplay.ru**: каталог из 177 станций с логотипами, плитка «сейчас играет»
и воспроизведение AAC через штатное звуковое устройство машины.

| Часть | Файл | Состояние |
|---|---|---|
| Точка входа, потоки | `app/src/main.cpp` | ✅ собрано |
| HMI-хендшейк, мост к QML | `app/src/shell.cpp` | ✅ собрано, метаобъект Qt написан вручную |
| Каталог станций (HTTP + JSON) | `app/src/fmplay.c` | ✅ собрано, только `ws2.dll` |
| AAC-плеер (поток → PCM → waveOut) | `app/src/aac_out.c` | ✅ собрано, пул из 4 буферов |
| Страница (плитка + список с логотипами) | `app/qml/main.qml` | ✅ собрано, только QtQuick 2.0 |
| Лог | `app/src/log.cpp` | ✅ собрано |
| AAC-декодер | `ihu/aac/` (libhelix) | ✅ портирован, generic C |

**Результат:** `FmRadio.exe` 118 784 байт · пакет 142 КБ · **VBF 111 440 байт**
(part `31667039AC`, PackageID `0x000000E1`).

---

## 2. Откуда берутся данные

APK `FMPLAY-v2.4.18` распакован (`classes.dex`, `libffmpegJNI.so`, 24 МБ), путь данных вычитан
из него:

```
https://fmplay.ru/stations_mobile.json  →  301 →  http://109.239.133.242/stations_mobile.php
{
  "silver": {
    "name": "Серебряный Дождь", "logo": "img/silver.jpg", "category": "fed", "position": "0",
    "url":     "http://23.105.253.148/silver32.aacp?radiostatistica=IRP_FMPlay",
    "url_hi":  "http://109.239.133.138:8000/silver-48.aac",
    "url_low": "http://109.239.133.138:8000/silver-24.aac",
    "xtra_low":"http://109.239.133.138:8000/silver-16.aac",
    "root":    "https://api.fmplay.ru/silver/"
  }, … 177 станций
}
```
- **категории:** `fed` 66, `reg` 75, `int` 33, `other` 1, `rezerv` 2
- **логотипы:** `https://pic.fmplay.ru/<logo>`
- **потоки:** AAC (`.aac`, `.aacp`) по **обычному HTTP**, progressive — не HLS
- **собственный API** fmplay (`api.fmplay.ru/api/v1/…`) требует учётной записи и **не используется**

---

## 3. Как это работает

```
main.cpp
  ├─ args_get()            командная строка "0xE1 0x<id> …" — нужна QtArbiter
  ├─ QGuiApplication + QQuickView(768×1024, прозрачное окно)
  ├─ shell_start()         IVIExtension.dll → QIVIBuiltInSystemUI (позиция, плитка, кадры)
  ├─ view->setSource(qml\main.qml)
  ├─ поток fetch_catalog   GET → fm_stations_json() → shell_set_catalog()
  └─ поток follow          состояние плеера → строка статуса на странице

shell.cpp
  ├─ метаобъект Qt вручную: сигнал onChose(QString,QString), слоты onWill/onDid/onFrame/onStop
  ├─ link_signal("stationChosen(QString,QString)" → "onChose(QString,QString)")
  ├─ LayoutInfo → safeX/safeY/safeWidth/safeHeight/layoutState на странице
  └─ каталог → по строке "key\tname\tlogo\turl" на станцию

fmplay.c                 ws2.dll: socket/connect/send/recv/gethostbyname; свой JSON; свои str_*
aac_out.c                кольцо 96 КБ → AACDecode() (libhelix) → PCM 16 бит → waveOut (4 буфера)
main.qml                 Плитка с логотипом, названием, статусом и Stop; ListView, строки 92 px, логотипы 72 px
```

### Что понадобилось поправить в libhelix
| Проблема | Решение |
|---|---|
| `assembly.h` выбирал ветку MSVC (zig определяет `_WIN32`) | `!defined(__clang__)` в первом условии |
| ARM-ветки используют MS-ассемблер `__asm { smull }` — в Thumb-2 невозможно | заменено **generic C** (`MULSHIFT32` через `long long`, свои `CLZ`, `CLIP`, `MADD64`) |
| `ASSERT(x)` → `__asm int 3` | `((void)0)` |
| `helix_malloc/free`, `malloc/free`, `printf` | `ihu_alloc`/`ihu_free`, пустышка |
| `hlxclib/stdlib.h`, `ConfigHelix.h`, `utils/helix_pgm.h` | написаны/скопированы |

---

## 4. Что проверено

### 4.1 Страница, отрисованная на ПК (`tests/render_page.py`, PySide6, offscreen)
Снимок `build/page.png`, 768×1024: плитка с «Серебряный Дождь», зелёное `Playing`, кнопка
**Stop**, десять строк по 92 px, выбранная — зелёная с подписью «now playing». Кириллица
рисуется шрифтом Roboto из APK fmplay (`app/qml/fonts/`).

### 4.2 Сам исполняемый файл в ARM-эмуляторе (`tests/test_unit_lysview.py`, Unicorn)
```
ok     FmRadio.exe starts                    ← PE, CRT0, точка входа, импорты
ok     nothing is said to the unit unasked   ← HMI-хендшейк корректен
ok     the page has the list                 ← main.qml загрузился, свойства дошли
ok     and still knows what the menu itself said
ok     no write behind a block of memory
```
Оставшиеся `FAILED` — это проверки CarPlay в самом тесте (размер 748×856, кадры iPhone,
`DiPO.exe`); у радио этого нет по определению.

**Так найден настоящий баг:** путь был `\qmlmain.qml` (потерялся обратный слэш в C-строке).
Исправлено на `\qml\main.qml`; иначе он всплыл бы только в машине.

### 4.3 Пакет, проверенный независимым инструментом (`venraij/aoihu`, `tools/vbf_make.py verify`)
```
blob0 … blob11:  crc16 OK        (каждый блок)
file_checksum OK                 (CRC-32 IEEE по всей области)
```
Содержимое после распаковки:

| blob | размер | что |
|---|---|---|
| 0 | 1 403 | дескриптор файлов (куда и сколько) |
| 1 | 118 784 | **FmRadio.exe** |
| 2 | 9 944 | ManifestFile.ini (UTF-16) |
| 3–6 | 1 960 / 1 960 / 2 118 / 5 255 | app_pane.png, icon.png, mini.png, tile_icon.png |
| 7 | 1 086 | licenses/openihu.txt |
| 8 | 4 878 | **qml/main.qml** |
| 9 | 40 | placeholder |
| 10–11 | по 1 960 | APPICON / OTAICON |

### 4.4 PackageID
По `aaayd/SPAppstore-Repo/spappstore.json` заняты `0x81, 0xB9, 0xD0, 0xD3, 0xD5, 0xD9, 0xDA`;
**`0xE1` свободен** — он наш.

---

## 5. Установка в машину

1. Флешка в **FAT32**; файл `.vbf` — в **корень** (не в папку); другие `.vbf` убрать.
2. Воткнуть — машина предложит **обновление Gracenote**: это наше приложение, установить.
3. Оставить флешку, запереть машину и подождать **4–5 минут**.
4. Отпереть, включить — **fmplay Radio** появится в списке приложений.
5. Первый запуск: каталог скачивается (177 станций), в списке логотипы, тап запускает поток.

*Если машина скажет «установлена более новая версия» — пересобрать с буквами выше:* `python
build.py --app app usb AD`.

**Логи в машине:** `<папка приложения>\data\out\radio.log` — туда пишут сеть, декодер и звук;
это первое, что нужно читать при проблеме.

---

## 6. Что не проверено и какие риски

| Пункт | Риск | Что делать при отказе |
|---|---|---|
| `waveOutOpen` с `WAVE_MAPPER (-1)` на `wavedevRG1/RG2/CA1/HF` | средний — звуковой путь у Volvo свой | смотреть `radio.log`; перебрать другие имена устройств; перейти на mixer API |
| AAC-LC или HE-AAC/SBR в потоках | низкий — Helix собран с SBR | посмотреть frame info в логе |
| Задержка старта (пул 4×8 КБ ≈ 0,37 с) | низкий | поднять `POOL` до 8–16, предзаполнить кольцо до открытия устройства |
| Смена станции между каталогом и машиной | низкий | URL берётся из каталога в момент тапа |

**Не реализовано:** избранное, поиск, фильтр по категориям, метаданные (ICy), таймер сна.
Место под них на странице есть.

---

## 7. Источники и лицензии

- **Каталог fmplay.ru** — публичный JSON сайта; приложение только читает, ничего не переразмещается.
- **libhelix AAC** (RealNetworks, RPSL) — `ihu/aac/`; fixed point, без плавающей точки и без libc.
- **toolchain и манифест** — из `nis057489/Sensus-CarPlay-Core` (`ihu/`, MIT + PolyForm
  Noncommercial для сборочных инструментов, автор aaayd из SPAppstore).
- **HMI-хендшейк** — SPAppstore → SensusAuto → sensus-sdk от sls13n, как в CarPlay Core.
- **Проверка VBF** — `venraij/aoihu`, `tools/vbf_make.py`, `tools/vbf_inspect.py`
  (LZSS EI=10/EJ=4, CRC16 CCITT-FALSE, CRC-32 IEEE).
- **Roboto** (Apache 2.0) — взят из APK fmplay, только для предпросмотра на ПК.
