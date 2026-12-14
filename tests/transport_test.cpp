// The stored transport setting (ticket #89): what a byte read from NVS means. WiFi is the
// default for anything that is not exactly the USB value (missing, garbage, a future value).
#include "transport.h"

#include <stdio.h>

static int g_checks = 0, g_failed = 0;
#define CHECK(cond, ...) do { g_checks++; if (!(cond)) { g_failed++; printf("FAIL %s:%d ", __FILE__, __LINE__); printf(__VA_ARGS__); printf("\n"); } } while (0)

int main() {
    CHECK(TRANSPORT_DEFAULT == TRANSPORT_WIFI, "WiFi is the default");
    CHECK(transport_from_stored(TRANSPORT_STORED_UNSET) == TRANSPORT_WIFI, "nothing stored is WiFi");
    CHECK(transport_from_stored(0) == TRANSPORT_WIFI, "0 is WiFi");
    CHECK(transport_from_stored(1) == TRANSPORT_USB, "1 is USB");
    CHECK(transport_from_stored(2) == TRANSPORT_WIFI, "an unknown value is WiFi");
    CHECK(transport_from_stored(255) == TRANSPORT_WIFI, "garbage is WiFi");
    // The stored values are the on-flash format: pinned so an existing device keeps its choice.
    CHECK(transport_to_stored(TRANSPORT_WIFI) == 0 && transport_to_stored(TRANSPORT_USB) == 1, "stored format");
    CHECK(transport_from_stored(transport_to_stored(TRANSPORT_USB)) == TRANSPORT_USB, "round trip");
    CHECK(transport_from_name("usb") == TRANSPORT_USB && transport_from_name("wifi") == TRANSPORT_WIFI, "names");
    CHECK(transport_from_name("") == TRANSPORT_WIFI && transport_from_name(nullptr) == TRANSPORT_WIFI, "empty and null name");
    printf("%d checks, %d failed\n", g_checks, g_failed);
    return g_failed ? 1 : 0;
}
