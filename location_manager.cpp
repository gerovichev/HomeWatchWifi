#include "location_manager.h"
#include "constants.h"
#include "logger.h"
#include "time_manager.h"
#include <ArduinoJson.h>
#include <ESP8266HTTPClient.h>
#include <LittleFS.h>
#include <WiFiClientSecureBearSSL.h>
#include <memory>

// GTS Root R4 (ECDSA). api.ipify.org chains WE1 -> this root (valid until
// 2036), so pinning it here survives normal leaf/intermediate renewal. Also
// one of the two anchors for www.googleapis.com, below.
static const char GTS_ROOT_R4[] PROGMEM = R"CERT(
-----BEGIN CERTIFICATE-----
MIICCTCCAY6gAwIBAgINAgPlwGjvYxqccpBQUjAKBggqhkjOPQQDAzBHMQswCQYD
VQQGEwJVUzEiMCAGA1UEChMZR29vZ2xlIFRydXN0IFNlcnZpY2VzIExMQzEUMBIG
A1UEAxMLR1RTIFJvb3QgUjQwHhcNMTYwNjIyMDAwMDAwWhcNMzYwNjIyMDAwMDAw
WjBHMQswCQYDVQQGEwJVUzEiMCAGA1UEChMZR29vZ2xlIFRydXN0IFNlcnZpY2Vz
IExMQzEUMBIGA1UEAxMLR1RTIFJvb3QgUjQwdjAQBgcqhkjOPQIBBgUrgQQAIgNi
AATzdHOnaItgrkO4NcWBMHtLSZ37wWHO5t5GvWvVYRg1rkDdc/eJkTBa6zzuhXyi
QHY7qca4R9gq55KRanPpsXI5nymfopjTX15YhmUPoYRlBtHci8nHc8iMai/lxKvR
HYqjQjBAMA4GA1UdDwEB/wQEAwIBhjAPBgNVHRMBAf8EBTADAQH/MB0GA1UdDgQW
BBSATNbrdP9JNqPV2Py1PsVq8JQdjDAKBggqhkjOPQQDAwNpADBmAjEA6ED/g94D
9J+uHXqnLrmvT/aDHQ4thQEd0dlq7A/Cr8deVl5c1RxYIigL9zC2L7F8AjEA8GE8
p/SgguMh1YQdc4acLa/KNJvxn7kjNuK8YAOdgLOaVsjh4rsUecrNIdSUtUlD
-----END CERTIFICATE-----
)CERT";

// GTS Root R1 (RSA, valid until 2036). www.googleapis.com currently serves
// leaf -> WR2 -> GTS Root R1 (verified 2026-10-13). Google also issues ECDSA
// chains ending at GTS Root R4, so the geolocation client trusts both roots.
static const char GTS_ROOT_R1[] PROGMEM = R"CERT(
-----BEGIN CERTIFICATE-----
MIIFVzCCAz+gAwIBAgINAgPlk28xsBNJiGuiFzANBgkqhkiG9w0BAQwFADBHMQsw
CQYDVQQGEwJVUzEiMCAGA1UEChMZR29vZ2xlIFRydXN0IFNlcnZpY2VzIExMQzEU
MBIGA1UEAxMLR1RTIFJvb3QgUjEwHhcNMTYwNjIyMDAwMDAwWhcNMzYwNjIyMDAw
MDAwWjBHMQswCQYDVQQGEwJVUzEiMCAGA1UEChMZR29vZ2xlIFRydXN0IFNlcnZp
Y2VzIExMQzEUMBIGA1UEAxMLR1RTIFJvb3QgUjEwggIiMA0GCSqGSIb3DQEBAQUA
A4ICDwAwggIKAoICAQC2EQKLHuOhd5s73L+UPreVp0A8of2C+X0yBoJx9vaMf/vo
27xqLpeXo4xL+Sv2sfnOhB2x+cWX3u+58qPpvBKJXqeqUqv4IyfLpLGcY9vXmX7w
Cl7raKb0xlpHDU0QM+NOsROjyBhsS+z8CZDfnWQpJSMHobTSPS5g4M/SCYe7zUjw
TcLCeoiKu7rPWRnWr4+wB7CeMfGCwcDfLqZtbBkOtdh+JhpFAz2weaSUKK0Pfybl
qAj+lug8aJRT7oM6iCsVlgmy4HqMLnXWnOunVmSPlk9orj2XwoSPwLxAwAtcvfaH
szVsrBhQf4TgTM2S0yDpM7xSma8ytSmzJSq0SPly4cpk9+aCEI3oncKKiPo4Zor8
Y/kB+Xj9e1x3+naH+uzfsQ55lVe0vSbv1gHR6xYKu44LtcXFilWr06zqkUspzBmk
MiVOKvFlRNACzqrOSbTqn3yDsEB750Orp2yjj32JgfpMpf/VjsPOS+C12LOORc92
wO1AK/1TD7Cn1TsNsYqiA94xrcx36m97PtbfkSIS5r762DL8EGMUUXLeXdYWk70p
aDPvOmbsB4om3xPXV2V4J95eSRQAogB/mqghtqmxlbCluQ0WEdrHbEg8QOB+DVrN
VjzRlwW5y0vtOUucxD/SVRNuJLDWcfr0wbrM7Rv1/oFB2ACYPTrIrnqYNxgFlQID
AQABo0IwQDAOBgNVHQ8BAf8EBAMCAYYwDwYDVR0TAQH/BAUwAwEB/zAdBgNVHQ4E
FgQU5K8rJnEaK0gnhS9SZizv8IkTcT4wDQYJKoZIhvcNAQEMBQADggIBAJ+qQibb
C5u+/x6Wki4+omVKapi6Ist9wTrYggoGxval3sBOh2Z5ofmmWJyq+bXmYOfg6LEe
QkEzCzc9zolwFcq1JKjPa7XSQCGYzyI0zzvFIoTgxQ6KfF2I5DUkzps+GlQebtuy
h6f88/qBVRRiClmpIgUxPoLW7ttXNLwzldMXG+gnoot7TiYaelpkttGsN/H9oPM4
7HLwEXWdyzRSjeZ2axfG34arJ45JK3VmgRAhpuo+9K4l/3wV3s6MJT/KYnAK9y8J
ZgfIPxz88NtFMN9iiMG1D53Dn0reWVlHxYciNuaCp+0KueIHoI17eko8cdLiA6Ef
MgfdG+RCzgwARWGAtQsgWSl4vflVy2PFPEz0tv/bal8xa5meLMFrUKTX5hgUvYU/
Z6tGn6D/Qqc6f1zLXbBwHSs09dR2CQzreExZBfMzQsNhFRAbd03OIozUhfJFfbdT
6u9AWpQKXCBfTkBdYiJ23//OYb2MI3jSNwLgjt7RETeJ9r/tSQdirpLsQBqvFAnZ
0E6yove+7u7Y/9waLd64NnHi/Hm3lCXRSHNboTXns5lndcEZOitHTtNCjv0xyBZm
2tIMPNuzjsmhDYAPexZ3FL//2wmUspO8IFgV6dtxQ/PeEMMA3KgqlbbC1j+Qa3bb
bP6MvPJwNQzcmRk13NfIRmPVNnGuV/u3gm3c
-----END CERTIFICATE-----
)CERT";

// Define global variables
String ip;
float latitude = 31.66;
float longitude = 34.56;
Config config;

// Path for configuration file
const char *filenamecnf = "/config.txt";

// Loads the configuration from a file
void loadConfiguration() {
  int result = LittleFS.begin();
  LOG_DEBUG_FMT("LittleFS opened with result: %d", result);

  File file = LittleFS.open(filenamecnf, "r");
  if (file) {
    JsonDocument doc; // Location config is small: lat, lon, ip
    DeserializationError error = deserializeJson(doc, file);

    if (error) {
      LOG_WARNING_F("Failed to read location config file, using defaults");
    } else {
      config.latitude = doc["latitude"];
      config.longitude = doc["longitude"];
      config.ip = String(doc["ip"]);
      LOG_INFO_FMT("Loaded location config: lat=%.6f, lon=%.6f, ip=%s",
                   config.latitude, config.longitude, config.ip.c_str());
    }

    file.close();
  } else {
    LOG_WARNING_F("Location config file not found");
  }

  LittleFS.end();
}

// Saves the configuration to a file
void saveConfiguration() {
  int result = LittleFS.begin();
  LOG_DEBUG_FMT("LittleFS opened for writing: %d", result);

  File file = LittleFS.open(filenamecnf, "w");
  if (!file) {
    LOG_ERROR_F("Failed to create location config file");
    LittleFS.end();
    return;
  }

  JsonDocument doc; // Location config is small: lat, lon, ip
  doc["latitude"] = config.latitude;
  doc["longitude"] = config.longitude;
  doc["ip"] = config.ip;

  if (serializeJson(doc, file) == 0) {
    LOG_ERROR_F("Failed to write location config to file");
  } else {
    LOG_INFO_FMT("Location config saved: lat=%.6f, lon=%.6f, ip=%s",
                 config.latitude, config.longitude, config.ip.c_str());
  }

  file.close();
  LittleFS.end();
}

// Sets time via NTP for x.509 validation.
//
// configTime() restarts SNTP, so it is called once per boot rather than before
// every TLS request; once synced the system clock is kept by SNTP and this
// returns immediately. It also sets TZ to UTC, which mktime() in
// calendar_manager.cpp relies on.
void setClock() {
  static bool sntpStarted = false;
  static bool lastWaitTimedOut = false;
  static unsigned long lastTimeoutMs = 0;

  time_t now = time(nullptr);
  if (now >= Timing::MIN_VALID_EPOCH) {
    return;
  }

  if (!sntpStarted) {
    LOG_DEBUG_F("Setting system clock for SSL validation...");
    configTime(0, 0, "pool.ntp.org", "time.nist.gov");
    sntpStarted = true;
  }

  // Every TLS call in the update cycle comes through here. If NTP is
  // unreachable, waiting the full 25 s each time would stall one cycle for
  // minutes, so after a timeout skip the wait for a while.
  if (lastWaitTimedOut && millis() - lastTimeoutMs < 60000UL) {
    return;
  }

  int waitCount = 0;
  // Wait for time to be set, but with a timeout (approx 25 seconds)
  while (now < Timing::MIN_VALID_EPOCH && waitCount < 50) {
    delay(Timing::NTP_SYNC_WAIT_MS);
    if (++waitCount % 10 == 0) {
      LOG_VERBOSE_F("Waiting for NTP time sync...");
    }
    now = time(nullptr);
  }

  lastWaitTimedOut = (now < Timing::MIN_VALID_EPOCH);
  if (lastWaitTimedOut) {
    lastTimeoutMs = millis();
    LOG_WARNING_F("NTP sync timeout, continuing with unsynchronized time");
  }

  struct tm timeinfo;
  gmtime_r(&now, &timeinfo);
  const char *timeStr = asctime(&timeinfo);
  LOG_DEBUG_FMT("System clock set: %s", timeStr ? timeStr : "n/a");
}

// Scans for nearby access points and writes the Geolocation API request body
// into buf, using the strongest Network::GEO_MAX_ACCESS_POINTS of them.
// Returns the number of access points included.
static int buildGeolocationBody(char *buf, size_t bufSize) {
  // Synchronous scan: blocks for ~2 s, but yields to the SDK internally while
  // it waits for the scan-done callback, so it does not starve the watchdog.
  int found = WiFi.scanNetworks(false, false);
  LOG_DEBUG_FMT("WiFi scan found %d networks", found);

  // Indices of the strongest networks, kept sorted by RSSI (strongest first).
  int top[Network::GEO_MAX_ACCESS_POINTS];
  int topCount = 0;
  for (int i = 0; i < found; i++) {
    // Google's documented opt-out: APs whose SSID ends in "_nomap" must not
    // be sent to location services.
    if (WiFi.SSID(i).endsWith(F("_nomap"))) {
      continue;
    }
    int rssi = WiFi.RSSI(i);
    int pos = topCount;
    while (pos > 0 && WiFi.RSSI(top[pos - 1]) < rssi) {
      pos--;
    }
    if (pos >= Network::GEO_MAX_ACCESS_POINTS) {
      continue;
    }
    int last = (topCount < Network::GEO_MAX_ACCESS_POINTS) ? topCount++ : topCount - 1;
    for (int j = last; j > pos; j--) {
      top[j] = top[j - 1];
    }
    top[pos] = i;
  }

  size_t len = snprintf(buf, bufSize, "{\"considerIP\":false,\"wifiAccessPoints\":[");
  for (int k = 0; k < topCount && len < bufSize; k++) {
    const uint8_t *b = WiFi.BSSID(top[k]);
    len += snprintf(buf + len, bufSize - len,
                    "%s{\"macAddress\":\"%02X:%02X:%02X:%02X:%02X:%02X\","
                    "\"signalStrength\":%d,\"channel\":%d}",
                    k ? "," : "", b[0], b[1], b[2], b[3], b[4], b[5],
                    WiFi.RSSI(top[k]), WiFi.channel(top[k]));
  }
  if (len < bufSize) {
    snprintf(buf + len, bufSize - len, "]}");
  }

  WiFi.scanDelete(); // Free the scan results before the TLS allocations
  return topCount;
}

// Get location via Google API using WiFi data. Returns true on success.
//
// Replaces the WifiLocation library, whose internal WiFiClientSecure could
// not be configured from outside: it used BearSSL's default 16 KB receive
// buffer together with a trust anchor (the exact allocation burst that throws
// OOM, see Buffer::TLS_RX_SIZE), built the request through repeated String
// concatenation, and kept its client alive past its local trust anchor.
bool getLocationAPI(const String &ip) {
  LOG_INFO_F("Fetching location via Google Geolocation API...");

  // Scan before any TLS allocation, and keep the body off the ~4 KB stack.
  std::unique_ptr<char[]> body(new (std::nothrow) char[Buffer::GEO_BODY_SIZE]);
  if (!body) {
    LOG_ERROR_F("Out of memory for geolocation request body");
    return false;
  }
  int apCount = buildGeolocationBody(body.get(), Buffer::GEO_BODY_SIZE);
  if (apCount < 2) {
    // Google needs at least two access points to resolve a WiFi location.
    LOG_WARNING_FMT("Only %d usable access points, skipping geolocation", apCount);
    return false;
  }
  LOG_VERBOSE_FMT("Geolocation request: %s", body.get());

  // BearSSL needs a real system clock to validate the certificate's
  // notBefore/notAfter dates; this is a no-op once NTP has already synced.
  setClock();

  char url[Buffer::PATH_BUFFER_SIZE];
  snprintf(url, sizeof(url),
           "https://www.googleapis.com/geolocation/v1/geolocate?key=%s",
           googleApiKey);

  // rootCA is declared before client so that client is destroyed first — the
  // client must never outlive the trust anchors it points at.
  BearSSL::X509List rootCA(GTS_ROOT_R1);
  rootCA.append(GTS_ROOT_R4);
  BearSSL::WiFiClientSecure client;
  client.setTrustAnchors(&rootCA);
  client.setBufferSizes(Buffer::TLS_RX_SIZE_GEOLOCATION, Buffer::TLS_TX_SIZE);
  HTTPClient http;

  if (!http.begin(client, url)) {
    LOG_ERROR_F("Failed to begin geolocation HTTP connection");
    return false;
  }
  http.addHeader(F("Content-Type"), F("application/json"));

  // No session cache: this runs at most once per boot (plus hourly retries
  // while it keeps failing), so a ticket would always have expired.
  int httpCode = http.POST(reinterpret_cast<uint8_t *>(body.get()),
                           strlen(body.get()));
  body.reset(); // Request sent; release the buffer before parsing

  if (httpCode != HTTP_CODE_OK) {
    if (httpCode < 0) {
      char sslErr[80] = {0};
      int sslCode = client.getLastSSLError(sslErr, sizeof(sslErr));
      LOG_ERROR_FMT("Geolocation request failed (code %d): SSL error %d (%s)",
                    httpCode, sslCode, sslErr);
    } else {
      LOG_ERROR_FMT("Geolocation API HTTP error: %d", httpCode);
    }
    http.end();
    return false;
  }

  String payload = http.getString();
  http.end();

  JsonDocument filter;
  filter["location"]["lat"] = true;
  filter["location"]["lng"] = true;
  filter["accuracy"] = true;

  JsonDocument doc;
  DeserializationError error =
      deserializeJson(doc, payload, DeserializationOption::Filter(filter));
  if (error || !doc["location"]["lat"].is<float>() ||
      !doc["location"]["lng"].is<float>()) {
    LOG_ERROR_FMT("Geolocation response not usable: %s",
                  error ? error.c_str() : "missing location");
    return false;
  }

  latitude = doc["location"]["lat"];
  longitude = doc["location"]["lng"];

  LOG_INFO_FMT("Location updated: lat=%.7f, lon=%.7f", latitude, longitude);
  LOG_DEBUG_FMT("Location accuracy: %.0f meters", (double)doc["accuracy"]);

  config.latitude = latitude;
  config.longitude = longitude;
  config.ip = ip;
  return true;
}

// Get external IP address using an API. Returns an empty String on failure.
String getIp() {
  LOG_INFO_F("Fetching external IP address...");

  // BearSSL needs a real system clock to validate the certificate's
  // notBefore/notAfter dates; this is a no-op once NTP has already synced.
  setClock();

  String payload;
  // rootCA is declared before client so that client is destroyed first — the
  // client must never outlive the trust anchors it points at.
  BearSSL::X509List rootCA(GTS_ROOT_R4);
  BearSSL::WiFiClientSecure client;
  client.setTrustAnchors(&rootCA);
  client.setBufferSizes(Buffer::TLS_RX_SIZE, Buffer::TLS_TX_SIZE);
  HTTPClient http;

  String path = "https://api.ipify.org";
  int attempts = 0;
  bool success = false;

  while (attempts < Retry::MAX_ATTEMPTS_LOCATION && !success) {
    if (http.begin(client, path)) {
      LOG_DEBUG_FMT("IP retrieval attempt %d/%d", attempts + 1, Retry::MAX_ATTEMPTS_LOCATION);
      // No session cache here: this runs hourly, far enough apart that the
      // ticket has usually expired, and it is a single request per pass.
      int httpCode = http.GET(); // Send the request

      if (httpCode == HTTP_CODE_OK) {
        payload = http.getString(); // Get the response payload
        LOG_INFO_FMT("External IP retrieved: %s", payload.c_str());
        success = true;
        // Bug fix #7: removed redundant `maxAttemptsLoc = 1` — the while
        // condition already checks `!success`.
      } else {
        LOG_WARNING_FMT("IP retrieval HTTP error: %d", httpCode);
      }

      http.end();
    } else {
      LOG_ERROR_F("Failed to begin IP retrieval HTTP connection");
    }

    if (!success) {
      attempts++;
      if (attempts < Retry::MAX_ATTEMPTS_LOCATION) {
        LOG_WARNING_FMT("Retrying IP retrieval (%d/%d)...", attempts,
                        Retry::MAX_ATTEMPTS_LOCATION);
        delay(Timing::RETRY_DELAY_MS);
      } else {
        // No restart here: with no cached location that turned an ipify
        // outage into a boot loop, although the built-in default coordinates
        // are perfectly usable. location_init() handles the empty result.
        LOG_ERROR_FMT("Failed to get IP after %d attempts.", Retry::MAX_ATTEMPTS_LOCATION);
      }
    }
  }

  return payload;
}

// Set once getLocationAPI() has produced a usable lat/lon (fresh or cached).
// The device is stationary, so the Google Geolocation lookup — a blocking
// WiFi scan plus a TLS handshake, the longest single stall in the update
// cycle — only ever needs to run once per boot. Everything else in
// location_init() (IP refresh for the OTA URL) still runs on its normal
// hourly schedule.
static bool locationResolved = false;

// Initialize location by loading config or calling API
void location_init() {
  LOG_INFO_F("Initializing location services...");

  // Load the cached location BEFORE getIp(): getIp() reads config.latitude to
  // decide whether a failed IP lookup is fatal, and `config` is a zero-init
  // global. With the old order that check always saw 0 on the first call of a
  // boot, so a transient ipify failure rebooted the device even though a
  // perfectly good cached location was sitting in LittleFS.
  loadConfiguration();
  String newIp = getIp();
  bool hasCachedLocation = (config.latitude != 0 || config.longitude != 0);

  if (newIp.length() == 0) {
    // An unknown IP is not an IP change: do not spend a Geolocation API call
    // on it, and never write the empty value over the cached one.
    if (hasCachedLocation) {
      latitude = config.latitude;
      longitude = config.longitude;
      LOG_WARNING_FMT("IP unknown, using cached location: lat=%.7f, lon=%.7f",
                      latitude, longitude);
    } else {
      LOG_WARNING_FMT("IP unknown and no cached location, using lat=%.7f, lon=%.7f",
                      latitude, longitude);
    }
    if (ip.length() == 0) {
      ip = config.ip; // Best known value, used by the OTA URL
    }
    return;
  }

  ip = newIp;

  if (locationResolved) {
    // Already have a location from earlier this boot; a public-IP change
    // (e.g. ISP DHCP lease renewal) is not a device move, so don't re-scan.
    return;
  }

  if (ip.equals(config.ip) && hasCachedLocation) {
    latitude = config.latitude;
    longitude = config.longitude;
    locationResolved = true;
    LOG_INFO_FMT("Using cached location: lat=%.7f, lon=%.7f", latitude,
                 longitude);
  } else {
    LOG_INFO_F("IP changed or no cached location, fetching new location...");
    // Save only on success, so a failed lookup is retried next hour instead
    // of rewriting flash with an unchanged location.
    if (getLocationAPI(ip)) {
      saveConfiguration();
      locationResolved = true;
      // The timezone may have been fetched for the previous (default or
      // cached) coordinates; make the next getTimezone() use the new ones.
      invalidateTimezone();
    } else if (hasCachedLocation) {
      latitude = config.latitude;
      longitude = config.longitude;
      locationResolved = true; // Usable location in hand; stop scanning for it.
      LOG_WARNING_FMT("Using cached location: lat=%.7f, lon=%.7f", latitude,
                      longitude);
    }
    // else: no cached location and the API call failed — locationResolved
    // stays false, so the next hourly call retries the lookup.
  }
}
