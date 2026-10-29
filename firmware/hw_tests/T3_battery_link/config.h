// config.h - pins, names and tuning for Cellmate.
#pragma once

#define CELLMATE_VERSION_MAJOR 2
#define CELLMATE_VERSION_MINOR 0
#define CELLMATE_VERSION_PATCH 0
#define CELLMATE_VERSION_STR "2.0.0"

// ---- Pins ----------------------------------------------------------------------
// GPIO3 / GPIO4 are D1 / D2 on the XIAO ESP32-C3 and are printed "3" / "4" on an
// ESP32-C3 Super Mini, so the same firmware runs on either board.
#define PIN_DATA   3   // XIAO D1  -> battery connector contact 2 (one-wire data), 4.7k pull-up to 3V3
#define PIN_ENABLE 4   // XIAO D2  -> battery connector contact 6 (enable), 4.7k pull-up to 3V3

// ---- Network -------------------------------------------------------------------
#define HOSTNAME        "cellmate"          // http://cellmate.local
#define AP_SSID_PREFIX  "Cellmate-"         // + last 4 hex digits of the MAC
#define AP_PASSWORD     "makita18v"         // setup hotspot password (8+ characters)
#define OTA_PASSWORD    "makita18v"         // needed for wireless updates
#define WIFI_CONNECT_MS 15000               // give up on the saved network after this

// ---- Battery timing ------------------------------------------------------------
#define ENABLE_SETTLE_MS 400   // enable high -> first command (upstream value)
#define READ_ATTEMPTS    3     // each read is repeated until two copies agree

// ---- Fleet log -----------------------------------------------------------------
#define FLEET_SLOTS 32         // batteries remembered (oldest is replaced when full)
