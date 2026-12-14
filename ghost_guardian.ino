/**
 * GHOST GUARDIAN - Wi-Fi motion detector for the LILYGO T-Display-S3
 *
 * Based on the Arduino port of ESPectre for the Adafruit Feather ESP32-S3
 * (learn.adafruit.com/espectre-human-detector-for-feather), which is adapted
 * from ESPectre by Francesco Pace (github.com/francescopace/espectre).
 * License: GPL-3.0 (same as the original).
 *
 * What changed from the Adafruit version:
 *   - Screen: Adafruit_ST7789 (SPI)  ->  Arduino_GFX (8-bit parallel), 320x170
 *   - Removed the NeoPixel LED (this board doesn't have one)
 *   - New screen layout + a "motion meter" bar
 *   - Wi-Fi power saving turned off (more packets = better detection)
 *   - A lock so the Wi-Fi task and the main loop never touch the
 *     detector's memory at the same time (prevents rare crashes)
 *   - Ignores packets that are too short to contain the data we need
 *   - Clear error message if calibration fails
 *
 * The detection files (csi_manager, mvs_detector, nbvi_calibrator,
 * gain_controller, utils) are UNCHANGED from the Adafruit version.
 *
 * Needs: "esp32 by Espressif Systems" board package
 *        "GFX Library for Arduino" by Moon On Our Nation
 */

#include <WiFi.h>
#include <Arduino_GFX_Library.h>
#include "csi_manager.h"
#include "mvs_detector.h"
#include "nbvi_calibrator.h"
#include "gain_controller.h"
#include "config.h"   // ⚠️ keep this LAST (it defines names the other files also use)

// "Coming soon" notes: these functions are written further down the file
void updateDisplay(bool ready, MotionState state, float metric, float threshold);
void startTrafficGenerator();

// =====================================================================
//  SCREEN SETUP (same as your Stage 2 & 3 sketches)
// =====================================================================
Arduino_DataBus *bus = new Arduino_ESP32LCD8(
    LCD_DC, LCD_CS, LCD_WR, LCD_RD,
    LCD_D0, LCD_D1, LCD_D2, LCD_D3, LCD_D4, LCD_D5, LCD_D6, LCD_D7);
Arduino_GFX *tft = new Arduino_ST7789(
    bus, LCD_RST, 1 /* rotation: sideways */, true /* IPS */,
    170, 320, 35, 0, 35, 0);

#define SCREEN_W 320
#define SCREEN_H 170

// Colours (RGB565 codes)
#define COLOR_BLACK   0x0000
#define COLOR_WHITE   0xFFFF
#define COLOR_RED     0xF800
#define COLOR_GREEN   0x07E0
#define COLOR_BLUE    0x001F
#define COLOR_YELLOW  0xFFE0
#define COLOR_CYAN    0x07FF
#define COLOR_MAGENTA 0xF81F
#define COLOR_PURPLE  0x780F
#define COLOR_GREY    0x7BEF
#define COLOR_DARK    0x2104

// =====================================================================
//  THE DETECTION "TEAM" (one object per job)
// =====================================================================
CSIManager csiManager;            // The ears: collects Wi-Fi measurements
MVSDetector detector(WINDOW_SIZE);// The judge: decides motion / no motion
NBVICalibrator calibrator;        // The learner: studies the empty room
GainController gainController;    // Keeps the radio's volume steady (if supported)

// =====================================================================
//  STATE VARIABLES (the program's "memory")
// =====================================================================
std::vector<uint8_t> selected_band;          // The 12 steadiest Wi-Fi lanes
volatile bool calibration_complete = false;  // Has the room been learned yet?
SemaphoreHandle_t detectorLock = NULL;       // A "talking stick" - see below
TaskHandle_t trafficGenTask = NULL;

uint32_t last_display_update = 0;
uint32_t last_rate_check = 0;
uint32_t last_packet_count = 0;
uint32_t packets_per_second = 0;
int last_drawn_state = -1;                   // -1 = nothing drawn yet

// =====================================================================
//  SMALL DRAWING HELPERS
// =====================================================================
void drawCentered(const char* text, int y, int size, uint16_t color) {
    // Each character in the built-in font is 6 pixels wide x 8 tall (at size 1)
    int textWidth = strlen(text) * 6 * size;
    tft->setTextSize(size);
    tft->setTextColor(color);
    tft->setCursor((SCREEN_W - textWidth) / 2, y);
    tft->print(text);
}

void drawProgressBar(int x, int y, int w, int h, float fraction, uint16_t color) {
    if (fraction < 0) fraction = 0;
    if (fraction > 1) fraction = 1;
    tft->drawRect(x, y, w, h, COLOR_WHITE);                       // outline
    tft->fillRect(x + 2, y + 2, (int)((w - 4) * fraction), h - 4, color); // filled part
    tft->fillRect(x + 2 + (int)((w - 4) * fraction), y + 2,
                  (w - 4) - (int)((w - 4) * fraction), h - 4, COLOR_BLACK); // empty part
}

void showErrorAndStop(const char* line1, const char* line2) {
    tft->fillScreen(COLOR_BLACK);
    drawCentered(line1, 50, 3, COLOR_RED);
    drawCentered(line2, 100, 2, COLOR_WHITE);
    Serial.printf("ERROR: %s - %s\n", line1, line2);
    while (true) delay(1000);   // Stop here forever (press RST to try again)
}

// =====================================================================
//  SETUP - runs once when the board turns on
// =====================================================================
void setup() {
    Serial.begin(115200);
    delay(1000);
    Serial.println("\n=== GHOST GUARDIAN starting ===");

    // ---- 1. Screen on ----
    pinMode(LCD_POWER, OUTPUT);
    digitalWrite(LCD_POWER, HIGH);
    pinMode(LCD_BACKLIGHT, OUTPUT);
    digitalWrite(LCD_BACKLIGHT, HIGH);
    tft->begin();
    tft->setTextWrap(false);

    tft->fillScreen(COLOR_BLACK);
    drawCentered("GHOST", 35, 5, COLOR_PURPLE);
    drawCentered("GUARDIAN", 85, 3, COLOR_WHITE);
    drawCentered("Wi-Fi motion detector", 130, 1, COLOR_GREY);
    delay(2000);

    // ---- 2. Create the "talking stick" ----
    // The Wi-Fi system (in the background) adds packets to the detector,
    // while loop() reads from it. Whoever holds the stick may touch the
    // detector; the other one waits. This prevents a mix-up (and crash).
    detectorLock = xSemaphoreCreateMutex();

    // ---- 3. Connect to Wi-Fi ----
    tft->fillScreen(COLOR_BLACK);
    drawCentered("Connecting Wi-Fi", 50, 2, COLOR_YELLOW);
    drawCentered(WIFI_SSID, 85, 2, COLOR_WHITE);

    WiFi.mode(WIFI_STA);
    WiFi.begin(WIFI_SSID, WIFI_PASSWORD);

    int tries = 0;
    while (WiFi.status() != WL_CONNECTED && tries < 40) {
        delay(500);
        Serial.print(".");
        tries++;
    }
    if (WiFi.status() != WL_CONNECTED) {
        showErrorAndStop("WiFi FAILED", "Check config.h");
    }

    // Wi-Fi power saving makes the radio "nap" between packets.
    // We want it awake all the time so we get as many measurements as possible.
    WiFi.setSleep(false);

    Serial.printf("\nConnected! IP: %s  RSSI: %d dBm\n",
                  WiFi.localIP().toString().c_str(), WiFi.RSSI());

    tft->fillScreen(COLOR_BLACK);
    drawCentered("Connected!", 40, 3, COLOR_GREEN);
    char line[40];
    snprintf(line, sizeof(line), "Signal: %d dBm", WiFi.RSSI());
    drawCentered(line, 90, 2, COLOR_WHITE);
    delay(1000);

    // ---- 4. Switch on CSI (the detailed Wi-Fi measurements) ----
    if (!csiManager.begin()) {
        showErrorAndStop("CSI FAILED", "Press RST to retry");
    }

    // This function is called automatically for EVERY Wi-Fi packet received.
    // It runs in the Wi-Fi system's background task, so it must be quick.
    csiManager.setCallback([](const wifi_csi_info_t* data) {
        // Each packet needs at least 128 bytes (64 lanes x 2 numbers).
        // Some packet types are shorter - skip those.
        if (data->len < NUM_SUBCARRIERS * 2) return;

        if (!calibration_complete) {
            calibrator.collectSample(data->buf);     // Learning the empty room
        } else {
            // Try to grab the talking stick; if loop() has it, skip this one
            // packet rather than making the Wi-Fi system wait.
            if (xSemaphoreTake(detectorLock, 0) == pdTRUE) {
                detector.processPacket(data->buf, selected_band);
                xSemaphoreGive(detectorLock);
            }
        }
    });

    // ---- 5. Start sending "hello?" messages to the router ----
    startTrafficGenerator();
    delay(2000);

    uint32_t before = csiManager.getTotalCount();
    delay(1000);
    uint32_t rate = csiManager.getTotalCount() - before;
    Serial.printf("CSI packets per second: %u\n", rate);
    if (rate < 10) {
        Serial.println("WARNING: very few CSI packets - calibration may fail");
    }

    // ---- 6. Gain lock: let the radio settle for 3 seconds ----
    tft->fillScreen(COLOR_BLACK);
    drawCentered("Getting ready", 50, 3, COLOR_CYAN);
    drawCentered("Letting the radio settle...", 100, 1, COLOR_WHITE);
    delay(3000);
    gainController.lockGain();   // Works if supported, safely skipped if not

    // ---- 7. Calibration: learn what the EMPTY room looks like ----
    tft->fillScreen(COLOR_BLACK);
    drawCentered("Memorising Room..", 15, 3, COLOR_MAGENTA);
    drawCentered("Leave the room or keep STILL!", 60, 1, COLOR_YELLOW);
    Serial.println("Calibrating - keep the room STILL!");

    uint32_t cal_start = millis();
    while (!calibrator.isComplete() && (millis() - cal_start < 15000)) {
        size_t samples = calibrator.getSampleCount();
        drawProgressBar(30, 90, 260, 30, samples / 700.0f, COLOR_MAGENTA);

        tft->setTextSize(2);
        tft->setTextColor(COLOR_WHITE, COLOR_BLACK);  // 2nd colour = background,
        tft->setCursor(110, 135);                     // so old numbers get erased
        tft->printf("%3u/700 ", (unsigned)samples);
        delay(200);
    }

    if (!calibrator.isComplete()) {
        showErrorAndStop("Calibration failed", "Too few Wi-Fi packets");
    }

    // Pick the 12 steadiest lanes and set the "how much wobble = motion" line
    selected_band = calibrator.selectBand();
    if (selected_band.empty()) {
        showErrorAndStop("Calibration failed", "Press RST to retry");
    }
    float threshold = calibrator.calculateAdaptiveThreshold(selected_band);
    detector.setThreshold(threshold);
    calibration_complete = true;   // From now on, packets go to the detector

    Serial.printf("Calibration done. Threshold = %.3f\n", threshold);

    tft->fillScreen(COLOR_BLACK);
    drawCentered("READY!", 60, 5, COLOR_GREEN);
    delay(1500);
    tft->fillScreen(COLOR_BLACK);
}

// =====================================================================
//  LOOP - runs forever
// =====================================================================
void loop() {
    // Ask the judge for a decision (while holding the talking stick)
    xSemaphoreTake(detectorLock, portMAX_DELAY);
    detector.updateState();
    bool ready          = detector.isReady();
    MotionState state   = detector.getState();
    float metric        = detector.getMotionMetric();
    float threshold     = detector.getThreshold();
    xSemaphoreGive(detectorLock);

    // Count how many CSI packets arrive each second
    uint32_t now = millis();
    if (now - last_rate_check >= 1000) {
        uint32_t total = csiManager.getTotalCount();
        packets_per_second = total - last_packet_count;
        last_packet_count = total;
        last_rate_check = now;
    }

    // Update the screen 5 times per second
    if (now - last_display_update > 200) {
        updateDisplay(ready, state, metric, threshold);
        last_display_update = now;
    }

    delay(1);   // Give the Wi-Fi system a moment to do its work
}

// =====================================================================
//  SCREEN LAYOUT (320 x 170)
//
//   ┌──────────────────────────────────────┐
//   │            MOTION  /  Idle           │  <- big status
//   │ [██████████████░░░░░░░░|░░░░░░░░░░░] │  <- motion meter (| = threshold)
//   │ Variance: 0.123   Threshold: 0.456   │
//   │ CSI: 95 pkt/s     Signal: -56 dBm    │
//   └──────────────────────────────────────┘
// =====================================================================
void updateDisplay(bool ready, MotionState state, float metric, float threshold) {
    if (!ready) {
        drawCentered("Warming up...", 70, 2, COLOR_YELLOW);
        return;
    }

    // Only redraw the big status text when it CHANGES (avoids flicker)
    if ((int)state != last_drawn_state) {
        tft->fillScreen(COLOR_BLACK);
        if (state == MOTION) {
            drawCentered("MOTION!", 12, 5, COLOR_RED);
        } else {
            drawCentered("Idle", 12, 5, COLOR_GREEN);
        }
        last_drawn_state = (int)state;
    }

    // Motion meter: the threshold sits at 50% of the bar.
    // Below the middle = calm, past the middle = motion.
    float fraction = (threshold > 0) ? (metric / threshold) * 0.5f : 0;
    drawProgressBar(10, 70, 300, 26, fraction, state == MOTION ? COLOR_RED : COLOR_GREEN);
    tft->drawFastVLine(160, 66, 34, COLOR_YELLOW);   // threshold marker

    // Numbers (drawn with a black background so old numbers get erased)
    tft->setTextSize(2);
    tft->setTextColor(COLOR_CYAN, COLOR_BLACK);
    tft->setCursor(10, 110);
    tft->printf("Var %-7.3f", metric);
    tft->setTextColor(COLOR_YELLOW, COLOR_BLACK);
    tft->setCursor(170, 110);
    tft->printf("Thr %-7.3f", threshold);

    tft->setTextColor(COLOR_WHITE, COLOR_BLACK);
    tft->setCursor(10, 140);
    tft->printf("CSI %3u/s ", (unsigned)packets_per_second);
    tft->setCursor(170, 140);
    tft->printf("Sig %4d ", WiFi.RSSI());

    // Also print to the Serial Monitor / Plotter on the Mac
    Serial.printf("%s | Var: %.3f | Thr: %.3f | CSI: %u/s\n",
                  state == MOTION ? "MOTION" : "idle  ",
                  metric, threshold, (unsigned)packets_per_second);
}

// =====================================================================
//  TRAFFIC GENERATOR (unchanged from the Adafruit version)
//  Runs in the background, constantly asking the router for a tiny
//  reply. Every reply is a Wi-Fi packet = one more CSI measurement.
// =====================================================================
void startTrafficGenerator() {
    xTaskCreate([](void* param) {
        vTaskDelay(1000 / portTICK_PERIOD_MS);
        IPAddress gateway = WiFi.gatewayIP();   // Your router's address
        Serial.printf("Traffic generator -> router %s at %d/s\n",
                      gateway.toString().c_str(), TRAFFIC_RATE_PPS);

        uint32_t packet_interval_ms = 1000 / TRAFFIC_RATE_PPS;

        while (true) {
            WiFiClient client;
            // Ask the router's web page for just its "headers" (tiny reply)
            if (client.connect(gateway, 80, 100)) {
                client.print("HEAD / HTTP/1.1\r\nHost: ");
                client.print(gateway.toString());
                client.print("\r\nConnection: close\r\n\r\n");
                client.flush();
                vTaskDelay(5 / portTICK_PERIOD_MS);
                client.stop();
            } else {
                // Router has no web page? Send a tiny UDP packet instead.
                WiFiUDP udp;
                uint8_t dummy[] = {0x00, 0x01, 0x02, 0x03};
                udp.beginPacket(gateway, 53);
                udp.write(dummy, sizeof(dummy));
                udp.endPacket();
            }
            vTaskDelay(packet_interval_ms / portTICK_PERIOD_MS);
        }
    }, "TrafficGen", 8192, NULL, 1, &trafficGenTask);
}
