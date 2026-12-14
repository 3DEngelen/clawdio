#pragma once

// Serial Task (Core2 only, HAS_USB_SERIAL): reads the USB serial port, hands the bytes to the
// serial Status receiver (serial_status.h) and posts every valid Status payload to the state
// machine, exactly as the API task does for an HTTP-delivered one.

namespace SerialTask {
    void start();
}
