# ESP32 Heart App

A digital stethoscope built from an ESP32-C3 and a MAX9814 microphone. The board makes its own WiFi network and serves a web app to your phone. The app shows the sound live, marks each "lub" and "dub", and tells you whether what it hears is a heartbeat or just noise.

No internet and no app install needed.

<img src="docs/app.png" width="300" alt="The app showing 72 beats per minute, with each lub marked red and each dub marked blue">

*Screenshot made with a simulated 72 BPM heartbeat.*

> **Not a medical device.** This is a learning project. Do not use it to diagnose anything or to make health decisions.

## What it does

- **Beat:** heart rate, a live trace with lub in red and dub in blue, and three checks that explain the result: louder than the background, steady rhythm, lub then dub. Tap a beat to measure it, drag to look back, or tap along with your own pulse to compare.
- **Record:** record 5 s, 10 s or the longest that fits in memory (about 11 s). Play it back at normal or half speed, through headphones or the phone speaker, and download it as a WAV file.
- **Sound:** listen to heart, lungs or everything. Includes a 50 Hz hum filter, noise reduction, automatic or manual gain, and a microphone level meter.

## What you need

- An ESP32-C3 board with 4 MB flash
- A MAX9814 microphone module
- A stethoscope chestpiece, with the microphone sealed into its tube
- A phone or computer with WiFi

## Wiring

| MAX9814 | ESP32-C3 |
|---|---|
| OUT | GPIO 4 |
| VDD | 3.3V |
| GND | GND |
| GAIN | Not connected (loudest). Connect to GND if the app says the sound is too loud. |

## Upload

1. In the Arduino IDE, install the **esp32** boards package by Espressif. This was built with version 3.3.11.
2. Open `C3_heart_app/C3_heart_app.ino`.
3. Choose the board **ESP32C3 Dev Module** and set **USB CDC On Boot** to **Enabled**.
4. Choose the port and press Upload.

No extra libraries are needed.

## Use

1. On your phone, join the WiFi `ESP32-Mic` with password `12345678`. If the phone warns that there is no internet, stay connected.
2. Open http://192.168.4.1
3. Press the chestpiece to bare skin, just left of the breastbone. Stay still and quiet.

You can change the WiFi name and password near the top of `C3_heart_app.ino`. The password needs at least 8 characters.

## If something is wrong

| The app says | Try this |
|---|---|
| Microphone not detected | Push the OUT, VDD and GND wires in firmly. |
| No heartbeat yet | Move the chestpiece a little, press gently, and keep the room quiet. |
| Too loud | Press more lightly, or connect GAIN to GND. |

If you have two boards, power only one at a time. They use the same WiFi name.

## Folders

| Folder | What it is |
|---|---|
| `C3_heart_app/` | The app described here |
| `C3_heartbeat/` | An earlier, simpler version for the INMP441 digital microphone (SCK to GPIO 4, WS to GPIO 5, SD to GPIO 6, L/R to GND) |
| `tests/` | Tests that run on a PC, without a board |

## Tests

You need `clang++`, Node.js, and Chrome or Edge. The scripts were written on Windows and run in Git Bash.

```sh
sh tests/heart_app/run.sh    # the heart app
sh tests/run.sh              # the earlier version
```

To open the app from a real board over the USB cable, without joining its WiFi (needs Python with `pyserial`):

```sh
python tests/heart_app/usb_bridge.py COM9
```

Then open http://localhost:8081. Replace `COM9` with your port.

## Limits

- Tested with simulated heartbeats and with room noise. It has not yet been checked against a real heartbeat.
- A steady double sound that is not a heart can still look like one, so compare it with your pulse.
