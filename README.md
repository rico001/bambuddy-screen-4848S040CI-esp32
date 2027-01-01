# Bambuddy Display for ESP32-4848S040CI

Touch display for Bambuddy on the **Sunton ESP32-4848S040CI / ESP32-4848S040CIY1**.

This project brings Bambuddy directly to a 4.0" ESP32 touch display: printer status, AMS, queue, archive, camera snapshot, and smart plug controls on a compact panel next to your printer.

<p>
  <img alt="PlatformIO" src="https://img.shields.io/badge/PlatformIO-ESP32-orange">
  <img alt="ESP32-S3" src="https://img.shields.io/badge/ESP32-S3-blue">
  <img alt="LVGL" src="https://img.shields.io/badge/LVGL-9.2.2-2dba4e">
  <img alt="Display" src="https://img.shields.io/badge/Display-480x480-black">
  <img alt="Bambuddy" src="https://img.shields.io/badge/Bambuddy-REST%20API-ff7a18">
</p>

ESP32-S3 touchscreen companion for **Bambuddy** and **Bambu Lab** printers, built with **LVGL** and **PlatformIO**.

> **⚡ Install from your browser — no PlatformIO needed:**
> **[rico001.github.io/bambuddy-screen-4848S040CI-esp32](https://rico001.github.io/bambuddy-screen-4848S040CI-esp32/install.html)**
> (Chrome or Edge on a computer, USB-C data cable)

**Powered by Bambuddy**

<p>
  <img src="docs/bambuddy-und-bambuddy-screen.jpg" alt="Bambuddy display next to Bambu Studio showing printer status" width="100%">
</p>

## What is this?

`bambuddy-display` is a native LVGL interface for an ESP32-S3 display board. The device connects to your Bambuddy instance and shows key printer information directly on the touchscreen.

It is built to work with [Bambuddy](https://github.com/maziggy/bambuddy), a self-hosted command center for Bambu Lab printers, and uses Bambuddy's REST API for device data and actions. Bambuddy also provides API reference documentation in its docs and repository.

Current features:

- Live printer status for Bambu printers
- AMS view
- Queue view with start actions
- Archive view with reprint and delete
- Printer camera snapshot
- Smart plug controls
- Wi-Fi setup directly on the device
- Bambuddy configuration for HTTP or MQTT

## Target Hardware

This project is built for the following board:

- **Sunton ESP32-4848S040CI**
- PlatformIO board ID: `esp32-4848S040CIY1`
- ESP32-S3
- 480x480 touch display
- 4.0 inch
- USB-C for power and flashing

<p>
  <img src="docs/aliexpress_4848S040CI.png" alt="Sunton ESP32-4848S040CI product image" width="560">
</p>

If you mean that square ESP32 touchscreen board with USB-C: yes, this is the one.

## Gallery

### The interface

All shots are taken straight from the device

<table>
  <tr>
    <td align="center" width="50%">
      <img src="docs/screen-status.png" alt="Status view with printer state, temperatures and controls" width="100%">
      <br><sub>Status</sub>
    </td>
    <td align="center" width="50%">
      <img src="docs/screen-ams.png" alt="AMS view with four spools, humidity and temperature" width="100%">
      <br><sub>AMS</sub>
    </td>
  </tr>
  <tr>
    <td align="center" width="50%">
      <img src="docs/screen-archiv.png" alt="Archive list with reprint and delete actions" width="100%">
      <br><sub>Archive</sub>
    </td>
    <td align="center" width="50%">
      <img src="docs/screen-system.png" alt="System tile with Wi-Fi and settings" width="100%">
      <br><sub>System</sub>
    </td>
  </tr>
  <tr>
    <td align="center" width="50%">
      <img src="docs/screen-einstellungen.png" alt="Settings list with dark mode, screen timeout and screensaver" width="100%">
      <br><sub>Settings</sub>
    </td>
    <td align="center" width="50%">
      <img src="docs/screen-smart-plugs.png" alt="Smart plug controls" width="100%">
      <br><sub>Smart plugs</sub>
    </td>
  </tr>
  <tr>
    <td align="center" width="50%">
      <img src="docs/screen-jog.png" alt="Jog controls for X, Y, Z and extruder" width="100%">
      <br><sub>Jog</sub>
    </td>
    <td align="center" width="50%">
      <img src="docs/screen-bildschirmschoner.png" alt="Screensaver with falling characters and a clock panel" width="100%">
      <br><sub>Screensaver</sub>
    </td>
  </tr>
  </tr>
    <td align="center" width="50%">
      <img src="docs/screen-system-settings.png" alt="Camera snapshot from the printer">
      <br><sub>Settings GUI</sub>
    </td>
    <td align="center" width="50%">
      <img src="docs/screen-dialog.png" alt="Confirmation dialog asking whether to switch the printer off after the print">
      <br><sub>Auto-off</sub>
    </td>
  </tr>
</table>

## Get Started

### 1. Get the hardware

You need:

- a **Sunton ESP32-4848S040CI** display board
- a **USB-C data cable** — a charge-only cable has no data wires and the
  board will never show up as a serial port
- a running **Bambuddy** instance

The quickest way is the **[web installer](https://rico001.github.io/bambuddy-screen-4848S040CI-esp32/install.html)**:
it flashes the latest release straight from Chrome or Edge, then you set up
Wi-Fi and Bambuddy on the device. The steps below are for building the
firmware yourself.

### 2. Install PlatformIO Core

The firmware is built by **PlatformIO Core**, the command line tool. It is
what provides the `pio` command used below, and it is independent of the
VSCode extension — you do not need an editor or any extension to build and
flash this project.

```bash
pip install -U platformio     # or: brew install platformio
pio --version
```

If you prefer to work in VSCode, install the **PlatformIO IDE** extension
instead; it brings its own copy of Core and offers the same steps as buttons.
Note that its `pio` may not be on your `PATH`.

### 3. Clone the repo

```bash
git clone https://github.com/rico001/bambuddy-screen-4848S040CI-esp32.git
cd bambuddy-screen-4848S040CI-esp32
```

### 4. Prepare your config

`include/secrets.example.h` is the template for your initial configuration.

```bash
cp include/secrets.example.h include/secrets.h
```

Then fill in `include/secrets.h` with:

- `BAMBUDDY_DEFAULT_URL`
- `BAMBUDDY_DEFAULT_API_KEY`
- `BAMBUDDY_DEFAULT_PRINTER_ID`
- optional camera token (recommended)
- optional MQTT credentials (recommended)

The API key can be created directly in Bambuddy under **Settings -> API Keys**.

<p>
  <img src="docs/bambuddy-apikeys.png" alt="Bambuddy API Keys settings screen" width="100%">
</p>

Important: these values are only the **initial defaults for the first boot**. After that, the display stores its own settings in NVS.

### 5. Build the firmware

```bash
pio run
```

The **first** build downloads the ESP32 toolchain, the Arduino framework and
all libraries — several hundred megabytes. Expect a few quiet minutes and an
internet connection; later builds take seconds.

### 6. Flash the board

Connect the board via **USB-C**, then run:

```bash
pio run --target upload
```

Open the serial monitor:

```bash
pio device monitor
```

**If no serial port is found.** The upload stops right away when the board is
not visible as a port. Common causes, in the order worth checking:

- a charge-only USB-C cable — swap it for one with data wires
- on Linux, your user is not in the `dialout` group:
  `sudo usermod -aG dialout $USER`, then log out and back in
- on Windows or macOS, the USB serial driver for the board is missing; run
  `pio device list` to see whether a port appears at all
- the board is not in bootloader mode: hold **BOOT**, plug in the cable (or
  tap **RESET**), then release **BOOT** and start the upload again

## First Boot

After flashing:

1. Power up the display over USB-C
2. Configure Wi-Fi on the device
3. Verify the Bambuddy URL and API access
4. Set the printer ID
5. Optionally switch to MQTT

At that point, the display should start showing live printer status.

## UI Layout

The interface is built as a horizontal tile view:

- **AMS**
- **Status**
- **Queue**
- **Archive**
- **System**

Inside the system area you will find:

- Wi-Fi
- Settings
- Smart Plugs
- Jog controls

## Connection to Bambuddy

The display supports two data sources:

- **HTTP polling**
- **MQTT**

MQTT is a good choice if you want status changes to appear on the display as quickly as possible. HTTP is the simpler option to get started.

This project primarily talks to Bambuddy through its REST API, with optional MQTT support for faster status updates.

## Development

### Stack

- PlatformIO
- Arduino framework
- ESP32-S3
- LVGL 9.2.2
- `esp32-smartdisplay`

### Design system

`src/ui_theme.h` holds the tokens — surface levels, text colours, meaning
colours (ok / warn / error / accent), plus a spacing and radius scale — in two
palettes; `ui_theme_set_dark()` picks one at startup. `src/ui_kit.h` builds
everything from them: cards, tiles, buttons, icon buttons, status pills,
overline captions, values, rules and progress bars. Screens should reach for
those instead of styling objects by hand, so a change of look happens in one
place.

Switching the palette needs a restart — the screens carry their colours in the
objects, and re-theming at runtime would only repaint what LVGL itself owns.
The settings switch says so and restarts on confirmation.

### Fonts

The built-in LVGL Montserrat faces only cover ASCII, so umlauts and accents —
in the UI and in file names coming from Bambuddy — rendered as empty boxes.
`src/fonts/` holds replacements covering Latin-1 (0xA0–0xFF) on top of the
same glyph set the built-ins use; `src/ui_font.h` documents the
`lv_font_conv` command that generates them. Anything beyond Latin-1 (Chinese
model names, em dashes, typographic quotes) still renders as a box.

### Build

```bash
pio run
```

### Upload

```bash
pio run --target upload
```

### Monitor

```bash
pio device monitor
```

### Releases

`version.txt` in the repo root holds the firmware version — a single line,
e.g. `1.0.1`. It is used twice: `pre_build.py` compiles it into the firmware
(shown on the update page), and `release.sh` names the released binary after
it.

```bash
./release.sh            # copy the current build
./release.sh --build    # run "pio run" first
./release.sh --force    # replace an existing file of the same version
./release.sh --build --upload 192.168.1.23   # build, flash over Wi-Fi, publish
./release.sh --no-release                    # flash without a GitHub release
```

After `--upload`, once the board reports the build id of the uploaded file,
the script pushes the tag `FW_v<version>_for_bambuddy_v<tested>`. This only
happens on a clean `main` that matches `origin/main`, and once per firmware
version — repeated uploads of the same number add nothing.

The tag starts the GitHub Action `.github/workflows/release.yml`. It builds
the firmware again with `include/secrets.example.h` — no credentials — and
publishes the release with two files:

| File | Use |
|---|---|
| `bambuddy-display-v<version>-update.bin` | Update a running display via its web update page |
| `bambuddy-display-v<version>-full.bin` | First flash over USB, at address `0x0` |

After the release, `.github/workflows/pages.yml` republishes the web
installer on GitHub Pages (`site/`) with the new `-full.bin`, so anyone can
flash the board from Chrome or Edge without PlatformIO. One-time setup:
*Settings → Pages → Source: GitHub Actions*.

Wi-Fi, Bambuddy URL, API key and MQTT are then set up on the device. The
local build in `firmware-build/` contains your `include/secrets.h` defaults
and never leaves your machine. Keep `secrets.example.h` free of real or
example values: whatever is in there becomes the start value of every
public firmware.

The result lands in `firmware-build/`:

```
firmware-build/bambuddy-display-v1.0.1.bin
```

The script prints size (including how much of the 1.92 MB OTA partition it
uses), build time, SHA-256 and the **build id** — the first 8 bytes of the ELF
hash the IDF embeds into the image. The update page shows the same 8
characters, which is how you confirm the board is really running the file you
just uploaded. It refuses to overwrite an existing release of the same version
and warns when sources are newer than the build.

### Web update (OTA)

Settings → **FIRMWARE** → *Web-Update*. While the switch is on, the device runs
a small web server on port 80; the row underneath shows the address to open
(e.g. `http://192.168.1.23`). The page lists the running firmware — version,
build time, build id, size, active OTA partition, free space — and takes a
`.bin` from `firmware-build/` (or `firmware.bin` straight out of
`.pio/build/esp32-4848S040CIY1/`). After the last byte the board reboots into
the new image.

The switch is off by default and its state survives a restart. While it is on,
anyone on the same network can flash the device: there is no password.

### Screen view (`/screen`)

Linked from the update page: shows the display live and lets you switch
between the tiles from the browser. Mostly a development aid — the screenshots
in this README are taken with it, via `./screenshots.py` (see `--help`).

## Tested With

Tested against a private **Bambuddy v1.4.1** instance on a **Bambu Lab P1S v01.10.00.00**.

## Project Status

This is no longer a generic display demo. It is a dedicated **Bambuddy companion display** for Bambu printers.

Firmware can now be updated from the browser (see *Web update*); the first
flash still needs USB.

## Thanks

Thanks to the [Bambuddy project](https://github.com/maziggy/bambuddy) and its REST API.
