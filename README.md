# Project Jarvis – TinyML Voice-Controlled Assistant on XIAO ESP32-S3

A fully on-device (no cloud, no internet) voice-controlled assistant built on the **Seeed Studio XIAO ESP32-S3 Sense**. It listens continuously through the onboard PDM microphone, recognizes a handful of wake/command words using a TinyML model trained with **Edge Impulse**, and reacts by turning the onboard LED on/off and showing animated "robot eyes" + status text on an external OLED display.

Wake/command words recognized: **"jarvis"**, **"hi" / "hello"**, **"light on"**, **"light off"** (plus "noise" and "unknown" as background/negative classes).

## Overview

The project comes together as three stages: record a labeled voice dataset on the board itself, train a keyword-spotting model on Edge Impulse, then flash a final sketch that runs the model continuously and drives the LED/OLED.

```mermaid
flowchart LR
    A["Record voice dataset\n(xiao_esp32_voice_recording.ino)\n→ .wav files on microSD"] --> B["Train model on Edge Impulse\n(MFE/MFCC + Neural Network)\n→ exported Arduino library (.zip)"]
    B --> C["Flash inference firmware\n(jarvis_led_with_oled.ino)\n→ continuous classification\n→ LED + OLED reactions"]
```

### Stage 1 — Data Collection

A sketch (`xiao_esp32_voice_recording.ino`) turns the XIAO ESP32-S3 into a simple voice recorder. Every time you type a label in the Serial Monitor and hit enter, it records 10 seconds of audio from the onboard PDM microphone and saves it as a `.wav` file to a microSD card, named `<label>.<index>.wav`. Doing this repeatedly for each class (jarvis, hi, lighton, lightoff, noise, unknown) builds the `voice_dataset/` folder.

### Stage 2 — Model Training (Edge Impulse)

The recorded `.wav` files are uploaded to an Edge Impulse project. There, audio is preprocessed with an MFE/MFCC-style spectrogram block and a small neural network is trained to classify short audio windows into one of the classes. Edge Impulse then exports the trained model as a C++ Arduino library — this is the `Model_MFE/ei-tinyml-arduino-1.0.3-impulse-#1.zip` library. This step is done on Edge Impulse's website, not in code.

### Stage 3 — Inference + Reaction

The final sketch (`jarvis_led_with_oled.ino`) continuously streams microphone audio into the exported model and runs **continuous classification** (sliding window, so it doesn't wait for silence between words). When a class is detected above a confidence threshold, it triggers an action:

| Detected class | Reaction |
|---|---|
| `jarvis` | Eyes look up alertly, OLED shows "Its Me" |
| `hi` / `hello` | Eyes go happy + laugh animation, OLED shows "hello !" |
| `lighton` | Onboard LED turns on, OLED shows "LED ON!!" |
| `lightoff` | Onboard LED turns off + eyes blink, OLED shows "LED OFF!!" |

After ~3.5 seconds, the UI automatically returns to an idle/normal state where the eyes wander around on their own.

## Hardware Required

| Component | Notes |
|---|---|
| Seeed Studio **XIAO ESP32-S3 Sense** | Has built-in PDM microphone, PSRAM, and a microSD slot — required for this project |
| MicroSD card | Used only during the data-collection stage |
| SSD1306 OLED display (128×64, I2C) | For the animated eyes / status text |
| Onboard amber LED | Already built into the XIAO board (GPIO 21), no extra wiring needed |
| Jumper wires | To connect the OLED via I2C |

### Wiring (OLED to XIAO ESP32-S3)

| OLED Pin | XIAO Pin |
|---|---|
| SDA | D4 |
| SCL | D5 |
| VCC | 3V3 |
| GND | GND |

The microphone and SD card are built into the XIAO Sense expansion/base board, so no extra wiring is needed for those.

## Software / Libraries Required

Install these via Arduino IDE (Boards Manager + Library Manager):

- **ESP32 board package** (Espressif Systems) — select board "XIAO_ESP32S3"
- **PSRAM enabled** in Tools menu (this project requires PSRAM to be active — both sketches check for it and halt if missing)
- Libraries:
  - `Adafruit_SSD1306` and `Adafruit_GFX` (OLED display)
  - `FluxGarage_RoboEyes` (animated eye UI on the OLED)
  - The exported Edge Impulse Arduino library: `Model_MFE/ei-tinyml-arduino-1.0.3-impulse-#1.zip` — install via Arduino IDE → Sketch → Include Library → Add .ZIP Library (this unzips a `tinyml_inferencing` folder for you and registers the library)

## Step-by-Step: Reproducing This Project

### Step 1 — Record your own voice dataset

1. Open `dataset_recording_code/xiao_esp32_voice_recording.ino` in Arduino IDE.
2. Insert a formatted microSD card into the XIAO Sense.
3. Flash the sketch and open the Serial Monitor at `115200` baud.
4. For each class you want to record, type the class name (e.g. `jarvis`) and press Enter. The board will record 10 seconds of audio and save it to the SD card as `jarvis.0.wav`, then `jarvis.1.wav` on the next run, etc.
5. Repeat for every class, aiming for a good number of samples per class with varied tone, distance, and background noise. Recommended classes:
   - `jarvis`
   - `hi` (and optionally `hello`)
   - `lighton`
   - `lightoff`
   - `noise` (background sounds, silence, random talking — important negative class)
   - `unknown` (other random words not in your command set)
6. Pull the SD card and copy all the `.wav` files to your computer (this becomes your `voice_dataset/` folder).

> Tip: Since each recording is a continuous 10-second block, in Edge Impulse you'll want to use its built-in **"split sample"** tool to chop each long recording into the 1–2 second utterances actually spoken within it.

### Step 2 — Train the model on Edge Impulse

1. Create a free account and a new project at [Edge Impulse](https://edgeimpulse.com).
2. Upload your `.wav` files, label them by class, and split into train/test sets.
3. Add a processing block: **MFE (Mel Frequency Energy)** or **MFCC**, suited for keyword spotting.
4. Add a learning block: a small **Neural Network (Keras)** classifier.
5. Train the model and check accuracy on the test set; adjust dataset/parameters until you're satisfied.
6. Go to **Deployment**, choose **Arduino library**, select quantization (int8 recommended for speed/size), and build. Download the resulting `.zip` (this repo keeps it as `Model_MFE/ei-tinyml-arduino-1.0.3-impulse-#1.zip`).
7. Install it in Arduino IDE: Sketch → Include Library → Add .ZIP Library, and select the downloaded file. Arduino IDE unzips it into your libraries folder as `tinyml_inferencing/` and gives you the `tinyml_inferencing.h` header used in the final sketch.

### Step 3 — Flash the final inference sketch

1. Open `Final_working_code/jarvis_led_with_oled.ino`.
2. Make sure the Edge Impulse library you exported is installed (it must match the `#include <tinyml_inferencing.h>` at the top — if Edge Impulse names your library differently, update this include or rename accordingly).
3. Wire up the OLED as described above.
4. Flash to the XIAO ESP32-S3 Sense with PSRAM enabled.
5. Open Serial Monitor to confirm `"TinyML Core Engine & Visual UI initialized."` prints with no PSRAM/OLED errors.
6. Speak your trained wake words near the board and watch the LED and OLED react.

## How the Audio Pipeline Works (Technical Summary, Kept Brief)

The onboard mic is a **PDM (Pulse Density Modulation)** microphone, read through the ESP32's I2S peripheral in PDM RX mode at 16 kHz, 16-bit, mono. Raw samples are digitally amplified (×4, clipped to int16 range) since the mic's raw output is naturally quiet.

- **Recording sketch:** captures a fixed-size buffer for `RECORD_TIME` seconds into PSRAM, wraps it in a manually-built 44-byte WAV header, and writes it to the SD card.
- **Inference sketch:** instead of recording fixed clips, it keeps a circular ("ring") buffer in PSRAM that's continuously filled by a dedicated FreeRTOS task running on **Core 0** (so audio capture never blocks the main classification loop on Core 1). The main loop repeatedly hands the latest slice of this ring buffer to Edge Impulse's `run_classifier_continuous()`, which is designed for streaming/continuous keyword spotting rather than single fixed-length clips.

```mermaid
flowchart LR
    M["PDM Microphone"] --> I["I2S peripheral\n(16 kHz, 16-bit, mono)"]
    I --> R["Ring buffer in PSRAM\n(filled by FreeRTOS task on Core 0)"]
    R --> CL["run_classifier_continuous()\n(Core 1 main loop)"]
    CL --> OUT["LED / OLED reaction\n(threshold ≥ 0.88, 3.5s hold)"]
```

Detected classes above a **0.88 confidence threshold** trigger the corresponding UI/LED state, with a 3.5-second hold before the system reverts to its idle "looking around" animation.

## Project Structure

```
Project_Tiny_ML_Xiao_ESP-32/
├── dataset_recording_code/
│   └── xiao_esp32_voice_recording.ino   # Step 1: record labeled WAV clips to SD card
├── Final_working_code/
│   └── jarvis_led_with_oled.ino         # Step 3: real-time inference + LED + OLED UI
├── Model_MFE/
│   └── ei-tinyml-arduino-1.0.3-impulse-#1.zip  # Edge Impulse–exported Arduino library (model + SDK),
│                                                # ships as a .zip only, importable directly in Arduino IDE
└── voice_dataset/                       # Recorded training data, organized by class subfolder
    ├── jarvis/
    ├── hi/
    ├── lighton/
    ├── lightoff/
    ├── noise/
    └── unknown/
```

## Customizing / Extending

- **Add new commands:** record a new class of samples, retrain on Edge Impulse, re-export the library, then add a new `else if (label == "yourword" ...)` branch in `loop()` of the final sketch.
- **Change confidence threshold:** adjust the `0.88` value in the final sketch — lower it for more sensitivity (more false positives), raise it for stricter detection.
- **Change LED behavior:** the LED is active-low on GPIO 21 (`LOW` = on, `HIGH` = off) — modify the `digitalWrite(LED_PIN, ...)` calls.
- **Change idle hold time:** adjust `TEXT_HOLD_DURATION` (milliseconds) in the final sketch.

## Troubleshooting

- **"PSRAM is not active!"** — Enable PSRAM in Arduino IDE: Tools → PSRAM → OPI PSRAM (or as applicable for your board variant).
- **"MicroSD Card Mount Failed!"** — Check the card is formatted (FAT32) and properly seated; only needed during the recording stage.
- **"OLED allocation failed!"** — Check I2C wiring (D4/D5) and confirm the display's I2C address matches `0x3C` (some boards use `0x3D`).
- **Model never triggers / mismatched include** — Make sure the Edge Impulse library you installed matches `#include <tinyml_inferencing.h>`; Edge Impulse names the header after your project name, so rename the include if needed.
