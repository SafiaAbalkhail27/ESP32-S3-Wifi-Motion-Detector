# 👻 Ghost Guardian

**A Wi-Fi motion detector: no camera, no motion sensor, just your Wi-Fi signal.**

Ghost Guardian runs on a LILYGO T-Display-S3 (ESP32-S3). It watches how Wi-Fi signals bounce around a room, learns what the empty room looks like, and shows **MOTION!** on its screen the moment someone moves.

![IMG_1139](https://github.com/user-attachments/assets/6a79727a-52d7-49ce-95d4-5d41af81a1b3)

---

## How it works

When your phone connects to Wi-Fi, the signal doesn't travel in a straight line. It bounces off walls, doors, furniture and people before it arrives. When someone moves, those reflections change.

The ESP32-S3 can report **CSI (Channel State Information)**, a detailed measurement of every Wi-Fi packet it receives, split into 64 frequency "lanes" (subcarriers). Ghost Guardian uses that data like this:

1. **Make traffic.** The board pings your router about 100 times per second. Every reply is a fresh CSI measurement.
2. **Memorise the room.** For about 7 seconds (700 packets) it records the empty, still room.
3. **Pick the best lanes.** It chooses the 12 steadiest subcarriers, spaced apart from each other (NBVI algorithm).
4. **Set its own threshold.** It measures how much the quiet room naturally wobbles and sets the motion line at 2.5× that level.
5. **Detect.** For every packet it measures how uneven the 12 lanes are. If that changes more than the threshold over the last 50 packets (≈0.5 s), the screen shows **MOTION!**; otherwise **Idle**.

```
Router ──Wi-Fi──► ESP32-S3 ──► CSI (64 lanes) ──► pick 12 lanes ──► moving variance ──► MOTION / Idle
```

## Hardware

| Part | Notes |
|---|---|
| LILYGO T-Display-S3 | ESP32-S3 with a built-in 320×170 screen |
| USB-C cable | Power and programming |
| 2.4 GHz Wi-Fi router | The ESP32 can't use 5 GHz |

## Setup

1. Install the **Arduino IDE**.
2. Install the board package **"esp32 by Espressif Systems"** (Boards Manager).
3. Install the library **"GFX Library for Arduino"** by Moon On Our Nation (Library Manager).
4. Open `ghost_guardian.ino`.
5. Copy your Wi-Fi details into `config.h`:
   ```cpp
   #define WIFI_SSID     "your-network-name"
   #define WIFI_PASSWORD "your-password"
   ```
6. Select **Tools → Board → ESP32S3 Dev Module** and set:
   - USB CDC On Boot: **Enabled**
   - Flash Size: **16MB**
   - PSRAM: **OPI PSRAM**
7. Upload, then open the Serial Monitor at **115200** baud if you want to see the readings.

## Using it

1. Power the board. It connects to Wi-Fi and shows your signal strength.
2. When it says **"Memorising Room..."**, leave the room or keep completely still for about 7 seconds.
3. When it says **READY!**, it's watching. Walk past and the screen turns to **MOTION!**

### Reading the screen

| On screen | Meaning |
|---|---|
| **MOTION! / Idle** | Current decision |
| Bar + yellow line | How close the signal is to the threshold (the yellow line) |
| `Var` | Current signal variance (the motion level) |
| `Thr` | Threshold set when memorising the room |
| `CSI` | Wi-Fi measurements received per second |
| `Sig` | Wi-Fi signal strength in dBm (closer to 0 is stronger) |

## Project files

| File | What it does |
|---|---|
| `ghost_guardian.ino` | Main program: Wi-Fi, screen, setup steps and the main loop |
| `config.h` | Your settings (Wi-Fi name/password, detection settings, screen pins) |
| `csi_manager.h/.cpp` | Turns on CSI and receives each Wi-Fi measurement |
| `nbvi_calibrator.h/.cpp` | Memorises the empty room, picks the 12 best lanes, sets the threshold |
| `mvs_detector.h/.cpp` | Decides MOTION or Idle using moving variance |
| `gain_controller.h/.cpp` | Locks the radio's gain so readings stay stable (if the chip supports it) |
| `utils.h` | Small maths helpers (mean, variance, percentile…) |

## Tuning

- **Too many false alarms?** Increase the `2.5f` multiplier in `nbvi_calibrator.cpp`.
- **Missing people?** Lower it a little.
- Place the board **between you and the router**, or in the area you want to watch. Detection is strongest along the signal path.
- Restart (RST button) whenever you move the board or the furniture, so it memorises the room again.

## Limitations

- It detects **that** something moved, not **where** or **who**.
- A person sitting perfectly still may not be detected.
- Fans, pets and moving curtains can also trigger it.
- Results depend on the room, router position and Wi-Fi interference.

## Roadmap: outlining people with Wi-Fi

The long-term goal is to go beyond yes/no motion and draw a rough outline of a person from Wi-Fi signals alone.

PASTE_VIDEO_LINK_HERE

> ⚠️ **This is a concept animation of the goal, not real output from the board.**

Ideas being explored:
- [ ] Several boards in one room to tell which area the movement is in
- [ ] Logging CSI data to a computer for analysis
- [ ] Machine learning to recognise simple activities (walking, sitting)

## Credits

Ghost Guardian is based on the Adafruit Arduino port of **[ESPectre](https://github.com/francescopace/espectre)** by Francesco Pace ([Adafruit guide](https://learn.adafruit.com/espectre-human-detector-for-feather)).

Changes for the T-Display-S3: Arduino_GFX parallel screen driver, a new screen layout with a motion meter, Wi-Fi power saving turned off, a mutex so the Wi-Fi task and main loop never touch the detector at the same time, filtering out packets that are too short, and clearer error messages.

## License

GPL-3.0, the same license as the original project. See [`LICENSE.txt`](LICENSE.txt).
