#include <Arduino.h>

#include "config/config.h"
#include "utils/debug.h"

// Subsystem includes
#include "display/display_engine.h"
#include "i18n/i18n.h"
#include "display/display_task.h"
#include "animation/anim_task.h"
#include "state/logic_task.h"
#include "wifi/wifi_task.h"
#include "api/api_task.h"
#include "api/serial_task.h"
#include "state/app_state.h"
#include "state/state_machine.h"
#include "config/transport.h"
#if defined(HAS_USB_SERIAL) && HAS_USB_SERIAL
#include "wifi/transport_pref.h"
#include "display/panel.h"
#endif

// =============================================================
// Claude Code Desktop Companion — Main Entry Point
// =============================================================
//
// Boot Sequence:
//   1. Serial debug init
//   2. Display engine init (GC9A01, gauge, text)
//   3. Show boot screen
//   4. Launch FreeRTOS tasks (pinned to cores)
//   5. Arduino loop() is unused (all work in tasks)
//
// Task Architecture:
//   Core 0: WiFi Task, API Task (WiFi transport only), Serial Task (Core2)
//   Core 1: Logic Task, Animation Task, Display Task
// =============================================================

void setup() {
    // 1. Debug serial
    DBG_INIT(115200);
    LOG_MAIN("=== Claude Code Companion ===");
    LOG_MAIN("Firmware v1.0.0");
    LOG_MAIN("Board: %s", BOARD_NAME);
    LOG_MAIN("Free heap: %d bytes", ESP.getFreeHeap());
    
    // 2. Initialize display engine (includes GC9A01 init)
    LOG_MAIN("Initializing display...");
    DisplayEngine::init();
    
    // 3. Show boot screen
    LOG_MAIN("Playing boot animation...");
    DisplayEngine::play_boot_animation();
    
    // Transport (Core2 only): WiFi by default, USB when chosen in the setup portal. Chosen once
    // here; the tasks below depend on it. The C3 has no USB transport and is always WiFi.
    transport_t transport = TRANSPORT_WIFI;
#if defined(HAS_USB_SERIAL) && HAS_USB_SERIAL
#if defined(HAS_TOUCH) && HAS_TOUCH
    // Recovery from USB mode (no WiFi task, so no setup portal): hold a finger on the screen
    // while the boot logo shows to go back to WiFi. Read after the boot animation, so the
    // finger has been down for a couple of seconds and the touch controller is up.
    {
        int16_t tx = 0, ty = 0;
        if (TransportPref::load() == TRANSPORT_USB && Panel::touch_read(tx, ty) == Panel::TOUCH_DOWN) {
            LOG_MAIN("Touch held at boot: back to the WiFi transport");
            TransportPref::save(TRANSPORT_WIFI);
        }
    }
#endif
    transport = TransportPref::load();
    LOG_MAIN("Transport: %s", transport == TRANSPORT_USB ? "usb" : "wifi");
    StateMachine::post(event_transport(transport));
#endif

    // Initial UI state: the published snapshot starts with an empty gauge and the WiFi icon
    // off; the first message is an event like every other. Narration priority: the first
    // state change's own line replaces it. (USB mode never connects: nothing to narrate.)
    if (transport == TRANSPORT_WIFI) {
        StateMachine::post(event_notify_id(NOTIF_NARRATION, S_CONNECTING_SHORT));
    }
    
    LOG_MAIN("Free heap after display: %d bytes", ESP.getFreeHeap());
    
    // 4. Launch tasks
    LOG_MAIN("Starting FreeRTOS tasks...");
    
    // Core 1 tasks (rendering pipeline)
    DisplayTask::start();
    AnimTask::start();
    LogicTask::start();
    
    // Core 0 tasks (network). In USB mode neither the WiFi task nor discovery/HTTP polling
    // starts, so the WiFi connecting and failed states are never entered.
    if (transport == TRANSPORT_WIFI) {
        WiFiTask::start();
        ApiTask::start();
    }
#if defined(HAS_USB_SERIAL) && HAS_USB_SERIAL
    SerialTask::start();   // Daemon status over USB, alongside WiFi
#endif
    
    LOG_MAIN("All tasks started");
    LOG_MAIN("Free heap after tasks: %d bytes", ESP.getFreeHeap());
    LOG_MAIN("=== Boot complete ===");
}

void loop() {
    // All work happens in FreeRTOS tasks
    // loop() just sleeps to avoid watchdog resets
    vTaskDelay(pdMS_TO_TICKS(1000));
}
