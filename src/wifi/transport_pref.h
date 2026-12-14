#pragma once

#include "../config/transport.h"

// The transport setting in NVS (ticket #89): namespace "prefs", key "transport", next to the
// language preference, so clearing the WiFi credentials never touches it. Core2 only
// (HAS_USB_SERIAL): on the C3 this module compiles to nothing and nothing calls it.

namespace TransportPref {
    // The saved transport; WiFi when nothing (or something unreadable) was saved.
    transport_t load();
    // Saves it. Takes effect at the next boot (the tasks are chosen once, in setup()).
    void save(transport_t t);
}
