#ifndef CONFIG_H
#define CONFIG_H

// =====================================================================
//  GHOST GUARDIAN - SETTINGS FILE
//  This is the only file you need to edit.
// =====================================================================

// ---- 1. Your Wi-Fi (must be the 2.4 GHz network, not 5G) ----
#define WIFI_SSID     "YOUR_WIFI_NAME"       // 👈 change this
#define WIFI_PASSWORD "YOUR_WIFI_PASSWORD"   // 👈 change this

// ---- 2. Detection settings (leave these alone for now) ----
#define WINDOW_SIZE 50          // How many recent packets to compare (about 0.5 s)
#define DEFAULT_THRESHOLD 1.0f  // Replaced automatically by calibration

// ---- 3. Wi-Fi data settings ----
#define NUM_SUBCARRIERS 64      // Number of Wi-Fi "lanes" the chip measures
#define BAND_SIZE 12            // How many of the steadiest lanes we keep
#define TRAFFIC_RATE_PPS 100    // How many "hello?" messages per second we send to the router

// ---- 4. T-Display-S3 screen pins (built into the board - don't change) ----
#define LCD_DC   7
#define LCD_CS   6
#define LCD_WR   8
#define LCD_RD   9
#define LCD_RST  5
#define LCD_D0   39
#define LCD_D1   40
#define LCD_D2   41
#define LCD_D3   42
#define LCD_D4   45
#define LCD_D5   46
#define LCD_D6   47
#define LCD_D7   48
#define LCD_BACKLIGHT 38
#define LCD_POWER     15

#endif
