#include "OTAUpdate.h"
#include "constants.h"
#include "logger.h"
#include "location_manager.h"
#include <WiFiClientSecureBearSSL.h>

// Global variable definition
String pathOta;

// OTA callbacks
void update_started() {
  LOG_INFO_F("OTA update process started");
  // RSSI/heap baseline at the start of the download, so a failure's readings
  // (in update_error()) can be compared against a known-good starting point.
  LOG_INFO_FMT("OTA start: RSSI %d dBm, heap %u free, %u largest block",
               WiFi.RSSI(), ESP.getFreeHeap(), ESP.getMaxFreeBlockSize());
  printText(F("Update"));
}

void update_finished() {
  LOG_INFO_F("OTA update process finished");
  printText(F("Restart"));
}

void update_progress(int cur, int total) {
  int percent = (total > 0) ? ((cur * 100) / total) : 0;
  char buf[8];
  snprintf(buf, sizeof(buf), "%d %%", percent);
  printText(String(buf));
  LOG_VERBOSE_FMT("OTA progress: %d/%d bytes (%d%%)", cur, total, percent);

  // Sparse RSSI time series across the download (once per 10% crossed) to
  // tell a weak/degrading signal apart from a one-off stall if a transfer
  // times out partway through. Logged at INFO so it is visible without
  // raising the log level further, unlike the per-chunk line above.
  static int lastLoggedDecile = -1;
  int decile = percent / 10;
  if (decile != lastLoggedDecile) {
    lastLoggedDecile = decile;
    LOG_INFO_FMT("OTA progress %d%%: RSSI %d dBm", percent, WiFi.RSSI());
  }
}

void update_error(int err) {
  LOG_ERROR_FMT("OTA update fatal error code: %d (%s)",
                err, ESPhttpUpdate.getLastErrorString().c_str());
  // Taken at the moment the error fires, this is the one reading that
  // actually matters for telling "weak/dropped WiFi" apart from "something
  // else stalled the transfer" when a Stream Read Timeout happens.
  LOG_ERROR_FMT("OTA failure: RSSI %d dBm, WiFi status %d, heap %u free",
                WiFi.RSSI(), WiFi.status(), ESP.getFreeHeap());
}

// Builds the OTA URL from the current device state. Called before every
// update check, not just at boot, so a changed public IP is reported.
static void buildOtaPath() {
  char pathBuf[Buffer::PATH_BUFFER_SIZE];
  snprintf(pathBuf, sizeof(pathBuf), "%s?MAC=%s&hst=%s&ip=%s&ver=%s",
           webOTA_updateURL, macAddrSt.c_str(), hostname_m.c_str(),
           ip.c_str(), version_prg.c_str());
  pathOta = pathBuf;
  // Printed in full (not just at DEBUG, where the existing "OTA URL" log in
  // update_ota() sits) so it can be copy-pasted into curl/a browser to test
  // the exact same request against the server independent of the device.
  LOG_INFO_FMT("OTA path built: %s", pathOta.c_str());
}

// OTA initialization
void web_ota_init() {
  ESPhttpUpdate.onStart(update_started);
  ESPhttpUpdate.onEnd(update_finished);
  ESPhttpUpdate.onProgress(update_progress);
  ESPhttpUpdate.onError(update_error);
  ESPhttpUpdate.setClientTimeout(Timing::OTA_CLIENT_TIMEOUT_MS);
  buildOtaPath();
}

// Perform OTA update
void update_ota() {
  // Baseline before any TLS/HTTP allocation — update_started() (onStart) only
  // fires after the handshake AND the full header exchange already
  // succeeded, so it can't show what OTA started with, only what survived.
  LOG_INFO_FMT("OTA entry: heap %u free, %u largest block",
               ESP.getFreeHeap(), ESP.getMaxFreeBlockSize());

  // No longer needed for certificate date validation now that this client
  // uses setInsecure() below, but kept — it's a no-op once NTP has already
  // synced, and other callers in this update cycle still rely on it.
  setClock();
  buildOtaPath();

  BearSSL::WiFiClientSecure client;
  // Deliberately NOT calling setBufferSizes() here, unlike every other TLS
  // client in this codebase. Root-caused via a field crash dump, an nginx
  // access log, and a live field test, in that order:
  //
  //   1. OOM crash: the default 16 KB receive buffer left too little heap for
  //      _installClientX509Validator()'s ~3 KB br_x509_minimal_context
  //      allocation. Fixed by shrinking the buffer to Buffer::TLS_RX_SIZE
  //      (4096) via setBufferSizes() -- the same fix every other TLS client
  //      here uses.
  //   2. That fix then surfaced "Stream Read Timeout": the device would
  //      receive headers fine and then zero body bytes, forever, with WiFi
  //      and heap both staying perfectly healthy throughout. nginx's access
  //      log proved it fully wrote the response (bytes_sent matched the file
  //      size exactly) -- so the stall was on the device, not the network or
  //      server. setBufferSizes() only sizes BearSSL's OWN receive buffer; it
  //      does not negotiate the TLS max_fragment_length extension, which the
  //      library's own code comments note "many servers today do not
  //      support" (nginx here included). So the server was free to send TLS
  //      records larger than our 4 KB buffer while streaming the ~600 KB
  //      firmware body -- headers are small enough to always fit, but a
  //      body record bigger than the buffer can never be completed, so
  //      decryption (and the whole transfer) stalls permanently even though
  //      the TCP/WiFi connection underneath stays fully alive.
  //   3. Fix: don't cap the buffer at all for this client, so BearSSL falls
  //      back to its built-in 16 KB default, large enough for whatever
  //      record size nginx chooses. That reopens the OOM risk from step 1 --
  //      avoided by calling setInsecure() instead of setTrustAnchors(): it
  //      skips certificate validation entirely (still a full TLS handshake
  //      and encrypted transfer, just no trust check), which means
  //      _installClientX509Validator() and its ~3 KB allocation never run.
  //      One fewer allocation is what makes room for the bigger buffer
  //      safely. A deliberate, informed tradeoff for this LAN-only endpoint
  //      with a server we control -- not a default to copy elsewhere.
  //
  // Confirmed working in the field with this exact combination.
  client.setInsecure();

  LOG_DEBUG_FMT("OTA URL: %s", pathOta.c_str());

  // Exposed to the same multi-second RSA handshake as every other TLS site
  // here, and it cannot be isolated from the firmware download that follows.
  // Never disable the watchdog around this: the download runs for tens of
  // seconds while writing flash, and an unguarded flash write is a far worse
  // failure than a reset. 160 MHz is what covers this path.
  t_httpUpdate_return ret = ESPhttpUpdate.update(client, pathOta, version_prg);

  LOG_DEBUG_FMT("OTA returned code: %d", (int)ret);

  // Handle update result
  switch (ret) {
  case HTTP_UPDATE_FAILED:
    LOG_ERROR_FMT("OTA update failed: Error %d - %s",
                  ESPhttpUpdate.getLastError(),
                  ESPhttpUpdate.getLastErrorString().c_str());
    break;

  case HTTP_UPDATE_NO_UPDATES:
    LOG_INFO_F("No OTA updates available");
    break;

  case HTTP_UPDATE_OK:
    LOG_INFO_F("OTA update completed successfully");
    break;
  }
}
