#pragma once

#include <stdint.h>
#include <string.h>

// =============================================================
// Transport setting (ticket #89, spec #86): how the Device receives the Status payload.
// Pure, no Arduino. The value is stored in NVS (src/wifi/transport_pref.cpp, namespace "prefs",
// key "transport") next to the language preference; the Core2 reads it once at boot. WiFi is
// the default: an existing install, or anything unreadable, keeps behaving as before.
// =============================================================

typedef enum : uint8_t {
    TRANSPORT_WIFI = 0,   // UDP discovery + HTTP polling (the default)
    TRANSPORT_USB  = 1    // Status lines on the USB serial port; no WiFi task, no polling
} transport_t;

#define TRANSPORT_DEFAULT       TRANSPORT_WIFI
#define TRANSPORT_STORED_UNSET  0xFF   // what a read returns when nothing was ever saved

// What a stored byte means: exactly the USB value is USB, everything else is WiFi.
static inline transport_t transport_from_stored(uint8_t raw) {
    return raw == (uint8_t)TRANSPORT_USB ? TRANSPORT_USB : TRANSPORT_WIFI;
}
static inline uint8_t transport_to_stored(transport_t t) { return (uint8_t)t; }

// The setup portal's request value ("usb" / "wifi"); anything else is WiFi.
static inline transport_t transport_from_name(const char *name) {
    return (name && strcmp(name, "usb") == 0) ? TRANSPORT_USB : TRANSPORT_WIFI;
}
