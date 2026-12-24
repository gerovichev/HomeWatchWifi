#pragma once

#include <stddef.h>
#include <stdint.h>
#include <time.h>

// Timing constants
namespace Timing {
    constexpr int CLOCK_INTERVAL_SEC = 6;
    constexpr int DATA_UPDATE_INTERVAL_SEC = 1200;  // 20 minutes
    // How long a fetched weather/currency value may be shown after its last
    // successful fetch (see DataFreshness). Three update cycles: rides out a
    // couple of transient failures, but an API that stays down stops showing
    // old data within the hour.
    constexpr unsigned long DATA_MAX_AGE_MS = 3UL * DATA_UPDATE_INTERVAL_SEC * 1000UL;
    constexpr int HTTP_TIMEOUT_MS = 1500;
    constexpr int HTTP_TIMEOUT_CURRENCY_MS = 3000;
    // Applied via ESPhttpUpdate::setClientTimeout() to every socket read
    // during the OTA HTTP exchange, including each chunk of the firmware
    // binary streamed to flash over tens of seconds. 2000 ms was too tight
    // for that: a field failure ("ERROR[6]: Stream Read Timeout") hit ~65 s
    // into an otherwise-progressing download, consistent with one read
    // stalling past 2 s during a brief WiFi hiccup and aborting an update
    // that would otherwise have finished. ESP8266httpUpdate's own built-in
    // default is 8000 ms — use that instead of the tighter JSON-API timeouts
    // above, which size small single-response fetches, not a sustained
    // streamed download.
    constexpr int OTA_CLIENT_TIMEOUT_MS = 8000;
    constexpr int RETRY_DELAY_MS = 2000;
    // Pause between the connect attempts of one update cycle (see
    // Retry::MAX_ATTEMPTS_MQTT). Worst case with the broker down is roughly
    // MAX_ATTEMPTS_MQTT x (TCP connect timeout ~5 s) plus these pauses.
    constexpr int MQTT_RECONNECT_DELAY_MS = 1000;
    // PubSubClient's own default (MQTT_SOCKET_TIMEOUT) is 15 s, applied to
    // every socket read/write including client.connect(). If the broker's
    // host is unreachable (e.g. the router itself is having WiFi trouble),
    // that stalls the whole update cycle for 15 s. 3 s is enough for a normal
    // LAN round trip and keeps a bad broker from parking the cycle that long.
    constexpr uint16_t MQTT_SOCKET_TIMEOUT_SEC = 3;
    constexpr int NTP_SYNC_WAIT_MS = 500;
    // System clock values below this (2000-01-01 UTC) mean SNTP has not
    // synced yet: until then time() just counts up from 0 with uptime.
    constexpr time_t MIN_VALID_EPOCH = 946684800;
    constexpr int SERIAL_INIT_DELAY_MS = 500;
}

// Retry constants
namespace Retry {
    constexpr int MAX_ATTEMPTS_WEATHER = 3;
    constexpr int MAX_ATTEMPTS_LOCATION = 3;
    constexpr int MAX_ATTEMPTS_TIMEZONE = 3;
    constexpr int MAX_ATTEMPTS_MQTT = 3;
    constexpr int MAX_ATTEMPTS_CURRENCY = 3;
}

// Display constants
namespace Display {
    constexpr int SCROLL_SPEED_MS = 50;
    constexpr int PAUSE_TIME_MS = 1000;
    // Bug fix #2: use this constant to size displaySequence[] in clock.h so
    // adding new items cannot silently overflow the array.
    constexpr int MAX_DISPLAY_SEQUENCE = 28; // Base 22 + DHT 4 + spare 2
    constexpr int INTENSITY_DAY = 2;
    constexpr int INTENSITY_NIGHT = 0;
    // Day brightness is kept this long after sunset before dropping to
    // INTENSITY_NIGHT, so the display does not dim while the room is still
    // lit for the evening.
    constexpr long NIGHT_DELAY_AFTER_SUNSET_SEC = 2L * 3600L;
    // Local-time day window used for brightness until the first weather fetch
    // has supplied real sunrise/sunset times.
    constexpr int FALLBACK_DAY_START_HOUR = 7;
    constexpr int FALLBACK_DAY_END_HOUR = 20;
}

// Buffer sizes
namespace Buffer {
    constexpr size_t LED_BUFFER_SIZE = 128;
    constexpr size_t PATH_BUFFER_SIZE = 512;
    constexpr size_t TIME_STRING_SIZE = 20;
    constexpr size_t TEMP_STRING_SIZE = 8;

    // BearSSL TLS record buffers.
    //
    // The default is 16 KB receive, which alone is over half the free heap.
    // _connectSSL() takes that buffer, then a ~3.4 KB br_x509_minimal_context,
    // then the parsed trust anchor — ~21 KB in one go, which is what threw
    // "Unhandled C++ exception: OOM" from operator new.
    //
    // 4 KB holds every response this firmware fetches (ipify ~15 B, currency
    // ~200 B, weather ~1 KB) with room for a normal 2-3 certificate chain in
    // the handshake. If a server ever sends a TLS record larger than this the
    // connection simply fails and is retried — it does not crash — so if
    // handshakes start failing against one host, raise this to 8192 first.
    constexpr int TLS_RX_SIZE = 4096;
    constexpr int TLS_TX_SIZE = 512;

    // www.googleapis.com sends its whole certificate chain in a single
    // 4166-byte TLS record (measured 2026-10-13), which leaves only ~250 B of
    // slack in TLS_RX_SIZE + BearSSL's 325 B overhead. A modest leaf rotation
    // would break it, so this one client gets 6 KB. It runs at most once per
    // boot (plus hourly retries while failing), still 10 KB below the 16 KB
    // default that the old WifiLocation library used.
    constexpr int TLS_RX_SIZE_GEOLOCATION = 6144;
    // Geolocation request JSON: ~70 B per access point, so
    // Network::GEO_MAX_ACCESS_POINTS = 10 needs ~750 B.
    constexpr size_t GEO_BODY_SIZE = 1024;
}

// Sensor constants
namespace Sensor {
    constexpr int DHT_PIN = 12;
}

// Network constants
namespace Network {
    constexpr int WIFI_INIT_RETRY_ATTEMPTS = 10;  // Number of connection attempts at startup
    constexpr unsigned long WIFI_INIT_RETRY_DELAY_MS = 5000;  // Delay between attempts (5 seconds)
    constexpr unsigned long WIFI_INIT_SINGLE_ATTEMPT_TIMEOUT_MS = 15000;  // Timeout for a single attempt (15 seconds)
    // Auto-reconnect retries on its own. loop() only forces a reconnect after
    // the link has been down this long, because WiFi.reconnect() disconnects
    // first and so aborts whatever attempt the SDK has in progress.
    constexpr unsigned long WIFI_FORCE_RECONNECT_MS = 300000;  // 5 minutes
    // Strongest access points sent to the Google Geolocation API.
    constexpr int GEO_MAX_ACCESS_POINTS = 10;
}


