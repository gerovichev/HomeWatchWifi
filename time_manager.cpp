#include "time_manager.h"
#include "constants.h"
#include "logger.h"
#include "root_certs.h"

time_t zoneEnd;

int offset;
String city_name;

// The one clock everything displays: the SNTP-synced system clock (UTC, see
// setClock()) plus the timezonedb offset. TZ is UTC, so format the result
// with gmtime_r(), never localtime_r(). This replaced NTPClient (a second NTP
// client, used for display) and TimeLib (a third clock, used for the minute
// switch), which each kept their own time from millis().
time_t localEpoch() { return time(nullptr) + offset; }

// True when zoneEnd is a real DST transition from timezonedb, false when it
// is only the 24 h recheck set for zones without DST.
static bool zoneEndIsTransition = false;

// getTimezone() only refetches once zoneEnd has passed, so a zone fetched for
// the wrong coordinates (the boot-time geolocation failed and the defaults
// were used) would otherwise be kept until the next DST change, months away.
void invalidateTimezone() {
  zoneEnd = 0;
  zoneEndIsTransition = false;
}

// The offset changes at zoneEnd, but getTimezone() only runs in the 20-minute
// update cycle, so the clock could show the old offset for up to 20 minutes
// after a DST switch. loop() polls this to start a cycle right away. Fires
// once per transition; a failed fetch is retried by the regular cycles.
bool timezoneChangeDue() {
  // A minute's margin so the server is certainly past the switch too,
  // instead of answering with the old zone and the same zoneEnd.
  constexpr time_t MARGIN_SEC = 60;
  static time_t handledZoneEnd = 0;

  if (!zoneEndIsTransition || zoneEnd == handledZoneEnd ||
      time(nullptr) < zoneEnd + MARGIN_SEC) {
    return false;
  }
  handledZoneEnd = zoneEnd;
  return true;
}


void getTimezone() {
  LOG_DEBUG_F("Checking timezone...");

  // zoneEnd is a UTC epoch, so compare it with the UTC system clock, not
  // localEpoch(). Comparing against local time refreshed hours early east of
  // UTC and hours late west of UTC (showing the wrong time after a DST change).
  time_t nowUtc = time(nullptr);
  LOG_VERBOSE_FMT("Zone end: %lu, Current UTC time: %lu",
                  (unsigned long)zoneEnd, (unsigned long)nowUtc);

  if (zoneEnd > nowUtc) {
    time_t untilTimeMove = zoneEnd - nowUtc;
    int daysUntilTimeMove = untilTimeMove / 86400;
    LOG_DEBUG_FMT("Days until timezone change: %d", daysUntilTimeMove);
    LOG_INFO_F("Timezone is current, no update needed");
    return;
  }

  LOG_INFO_F("Fetching timezone information...");

  // BearSSL needs a real system clock to validate the certificate's
  // notBefore/notAfter dates; this is a no-op once NTP has already synced.
  setClock();

  // rootCA is declared before client so that client is destroyed first — the
  // client must never outlive the trust anchors it points at.
  BearSSL::X509List rootCA(ISRG_ROOT_X1);
  BearSSL::WiFiClientSecure client;
  client.setTrustAnchors(&rootCA);
  client.setBufferSizes(Buffer::TLS_RX_SIZE, Buffer::TLS_TX_SIZE);
  HTTPClient http;

  // Optimize URL construction to avoid multiple String concatenations
  char path[Buffer::PATH_BUFFER_SIZE];
  snprintf(path, sizeof(path),
           "https://api.timezonedb.com/v2.1/get-time-zone?key=%s&format=json&lat=%.2f&lng=%.2f&by=position",
           apiKeyTimezone, latitude, longitude);
  
  LOG_DEBUG_FMT("Timezone API URL: %s", path);

  int attempts = 0;
  bool success = false;

  while (attempts < Retry::MAX_ATTEMPTS_TIMEZONE && !success) {
    if (http.begin(client, path)) {
      LOG_DEBUG_FMT("Timezone API attempt %d/%d", attempts + 1, Retry::MAX_ATTEMPTS_TIMEZONE);
      // No session cache here: this runs only at DST boundaries (or daily in
      // zones without DST), so any ticket would be long expired by then.
      int httpCode = http.GET();  // Send the request

      if (httpCode == HTTP_CODE_OK) {
        String payload = http.getString();
        LOG_VERBOSE_FMT("Timezone API response: %s", payload.c_str());

        // Keep only the fields used below; the response carries ~15.
        JsonDocument filter;
        filter["status"] = true;
        filter["gmtOffset"] = true;
        filter["zoneEnd"] = true;
        filter["cityName"] = true;

        JsonDocument doc;
        DeserializationError error = deserializeJson(
            doc, payload, DeserializationOption::Filter(filter));
        if (!error) {
          LOG_VERBOSE_F("Timezone JSON deserialization succeeded");
          JsonObject root = doc.as<JsonObject>();

          const char* status = root["status"];
          if (status != nullptr && strcmp(status, "OK") == 0) {
            offset = (int)root["gmtOffset"];

            zoneEnd = (unsigned long)root["zoneEnd"];
            zoneEndIsTransition = (zoneEnd != 0);
            if (zoneEnd == 0) {
              // zoneEnd is null for zones without DST transitions. Left at 0,
              // the "zoneEnd > nowUtc" check above never passes and every
              // update cycle would repeat this full TLS handshake. Recheck
              // daily instead. time() is the SNTP-synced UTC clock that
              // setClock() waited for above; if it never synced, leave 0 so
              // the next cycle simply tries again.
              time_t utcNow = time(nullptr);
              if (utcNow >= Timing::MIN_VALID_EPOCH) {
                zoneEnd = utcNow + 86400;
              }
              LOG_DEBUG_F("Timezone has no DST transition, rechecking in 24 h");
            }

            const char* name_ct = root["cityName"];
            city_name = String(name_ct);

            LOG_INFO_FMT("Timezone updated: %s (UTC%s%d)", city_name.c_str(), offset >= 0 ? "+" : "", offset/3600);
            LOG_DEBUG_FMT("GMT offset: %d seconds", offset);

            success = true;
            // Bug fix #7: removed redundant `maxAttemptsTimes = 1` — the
            // while condition already checks `!success`.
          }
        } else {
          LOG_ERROR_FMT("Timezone JSON deserialization failed: %s",
                        error.c_str());
        }
      } else {
        LOG_WARNING_FMT("Timezone API HTTP error: %d", httpCode);
      }
    } else {
      LOG_ERROR_F("Failed to begin timezone HTTP connection");
    }

    http.end();

    if (!success) {
      attempts++;
      if (attempts < Retry::MAX_ATTEMPTS_TIMEZONE) {
        LOG_WARNING_FMT("Retrying timezone request (%d/%d)...", attempts, Retry::MAX_ATTEMPTS_TIMEZONE);
        delay(Timing::RETRY_DELAY_MS);
      } else {
        LOG_ERROR_FMT("Failed to get timezone data after %d attempts", Retry::MAX_ATTEMPTS_TIMEZONE);    
      }
    }
  }
}

void printTimeToScreen() {
  time_t epochTime = localEpoch();
  struct tm tmValue;
  if (gmtime_r(&epochTime, &tmValue) == nullptr) {
    return;
  }

  char tape[6];
  snprintf(tape, sizeof(tape), "%02d:%02d", tmValue.tm_hour, tmValue.tm_min);
  drawString(String(tape));
}

void printDateToScreen() {
  time_t epochTime = localEpoch();
  // Use re-entrant conversion and a fixed buffer to avoid extra String churn.
  struct tm tmValue;
  if (gmtime_r(&epochTime, &tmValue) == nullptr) {
    return;
  }
  char tape[6];
  // The % 100u bounds each field to two digits for -Wformat-truncation;
  // mday and mon are already in range.
  snprintf(tape, sizeof(tape), "%02u/%02u", (unsigned)tmValue.tm_mday % 100u,
           (unsigned)(tmValue.tm_mon + 1) % 100u);
  drawString(String(tape));
}

void printDayToScreen() {
  time_t epochTime = localEpoch();
  struct tm tmValue;
  if (gmtime_r(&epochTime, &tmValue) == nullptr) {
    return;
  }
  drawString(String(getDayOfWeek(tmValue.tm_wday)));
}

void printCityToScreen() {
  displayTextInSetup(city_name);
}

void ntp_init() {
  LOG_INFO_F("Initializing NTP time...");
  // Starts SNTP (once per boot) and waits for the first sync. SNTP then
  // re-syncs in the background (hourly by default), so the update cycle no
  // longer polls NTP itself.
  setClock();
  getTimezone();
  LOG_INFO_FMT("Local time: %s", formatTime(localEpoch()).c_str());
  printCityToScreen();
}
