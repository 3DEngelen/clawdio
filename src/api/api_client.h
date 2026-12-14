#pragma once

#include "status_payload.h"

// API Client — HTTP client for fetching Claude status data

namespace ApiClient {
    void init();
    
    // Discover server via UDP broadcast
    bool discover_server();
    
    // Reset discovered endpoint
    void reset_discovery();
    
    // Fetch status from API endpoint
    // Returns true if successful and posts the Status payload to the state machine
    bool fetch_status();

    // Posts a parsed Status payload (and its debug override) to the state machine. The one path
    // every transport (HTTP poll, USB serial) delivers through.
    void post_status(const status_payload_t &sp);
}
