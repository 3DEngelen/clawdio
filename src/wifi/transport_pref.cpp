#include "../config/config.h"

#if defined(HAS_USB_SERIAL) && HAS_USB_SERIAL

#include "transport_pref.h"
#include "../utils/debug.h"

#include <Preferences.h>

namespace TransportPref {

    transport_t load() {
        Preferences prefs;
        prefs.begin("prefs", true);   // read-only
        const uint8_t raw = prefs.getUChar("transport", TRANSPORT_STORED_UNSET);
        prefs.end();
        return transport_from_stored(raw);
    }

    void save(transport_t t) {
        Preferences prefs;
        prefs.begin("prefs", false);
        prefs.putUChar("transport", transport_to_stored(t));
        prefs.end();
        LOG_MAIN("Transport preference saved to NVS: %s", t == TRANSPORT_USB ? "usb" : "wifi");
    }

}  // namespace TransportPref

#endif  // HAS_USB_SERIAL
