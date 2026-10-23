#include "main_process.h"
#include "device_state.h"
#include "calendar_manager.h"

#include "constants.h"
#include <ESP8266WiFi.h>
#include <TimeLib.h> // For advanced time manipulation

volatile bool isRunWeather = false;

Ticker updateDataTicker;

// WiFi reconnection tracking
static unsigned long lastWiFiCheck = 0;
static bool wifiDown = false;
static unsigned long wifiDownSince = 0;

// Brightness re-evaluation, see loop().
static unsigned long lastIntensityCheck = 0;
constexpr unsigned long INTENSITY_CHECK_INTERVAL_MS = 60000; // 1 minute

// Hourly location refresh. Set in setup() right after the boot-time
// location_init() so the first update cycle does not repeat it.
static unsigned long lastLocationCheck = 0;
constexpr unsigned long LOCATION_CHECK_INTERVAL_MS = 3600000UL; // 1 hour
constexpr unsigned long WIFI_CHECK_INTERVAL_MS = 60000;  // Check WiFi every 60 seconds

// Timer interrupt handler to trigger weather and currency updates
void IRAM_ATTR runAllUpdates() { isRunWeather = true; }

// Setup function, called once at startup
void setup() {
  Logger::getInstance().begin(115200);
  Logger::getInstance().setLogLevel(LOG_LEVEL_NONE); // Set desired log level   LOG_LEVEL_INFO  // LOG_LEVEL_NONE

  LOG_INFO_F("Starting HomeWatchWifi...");
  LOG_INFO_FMT("Version: %s", version_prg.c_str());
  LOG_INFO_FMT("Reset reason: %s", ESP.getResetReason().c_str());
  LOG_INFO_FMT("Reset info: %s", ESP.getResetInfo().c_str());

  initPerDevice();
  matrixSetup();

  // Optimize String concatenation
  String helloMsg;
  helloMsg.reserve(10 + DeviceState::getInstance().getWatchName().length());
  helloMsg = F("Hello ");
  helloMsg += DeviceState::getInstance().getWatchName();
  displayTextInSetup(helloMsg);

  displayTextInSetup(version_prg);

  LOG_INFO_F("Initializing WiFi...");
  displayTextInSetup(F("Connect WIFI"));

  WIFISetup wifiSetup;
  wifiSetup.wifi_init(); // Initialize Wi-Fi

  displayTextInSetup(WiFi.localIP().toString());

  LOG_INFO_FMT("IP Address: %s", WiFi.localIP().toString().c_str());

  LOG_INFO_F("Initializing location services...");
  location_init();
  lastLocationCheck = millis();

  LOG_INFO_F("Initializing NTP time...");
  ntp_init();

  LOG_INFO_F("Starting DHT22 sensor...");
  Dht22_manager &dht22_manager = Clock::getInstance().getDht22();
  dht22_manager.dht22Start(); // Start DHT22 sensor

  if (DeviceState::getInstance().isOtaRequired()) {
    LOG_INFO_F("Initializing OTA updates...");
    web_ota_init();
  }

  if (DeviceState::getInstance().isMqttEnabled()) {
    LOG_INFO_F("Initializing MQTT client...");
    setup_mqtt(); // Initialize MQTT client
  }

  timeNow = timeClient.getEpochTime(); // Get the current time

  // Initialize calendar events
  LOG_INFO_F("Initializing calendar events...");
  Clock::getInstance().getCalendarManager().readCalendarEvents();

  isRunWeather = true; // Set flag to trigger weather updates

  // printCityToScreen();  // Display the city

  // Set up ticker to call services every configured interval
  updateDataTicker.attach(Timing::DATA_UPDATE_INTERVAL_SEC, runAllUpdates);

  LOG_INFO_F("Setup completed successfully!");
}

// Function to fetch weather and currency data
void fetchWeatherAndCurrency() {
  if (isRunWeather) {
    isRunWeather = false;
    LOG_INFO_F("Starting data update cycle...");

    detachInterrupt_clock_process(); // Detach clock interrupt
    LOG_DEBUG_F("Clock process detached");

    if (WiFi.status() == WL_CONNECTED) {
      LOG_DEBUG_F("WiFi connected, updating services...");

      if (DeviceState::getInstance().isOtaRequired()) {
        LOG_DEBUG_F("Checking for OTA updates...");
        update_ota(); // Handle OTA updates
      }

      LOG_DEBUG_F("Updating location (if 1 hour has passed)...");
      if (millis() - lastLocationCheck > LOCATION_CHECK_INTERVAL_MS) {
        location_init();
        lastLocationCheck = millis();
      }

      if (DeviceState::getInstance().isMqttEnabled()) {
        // Connect, publish, disconnect. The broker is only needed once per
        // cycle, and PubSubClient's 15 s keepalive cannot be serviced across a
        // 20-minute gap: a connection held open between cycles was dropped by
        // the broker each time, leaving a half-open socket on which the next
        // publish could be silently lost.
        LOG_DEBUG_F("Publishing temperature to MQTT...");
        if (reconnect()) {
          publish_temperature();
          client.disconnect();
        }
      }

      LOG_DEBUG_F("Updating time from NTP...");
      timeClient.update(); // Update the time from NTP server
      timeNow = timeClient.getEpochTime();
      setTime(timeNow);
      LOG_VERBOSE_FMT("Current epoch time: %lu", (unsigned long)timeNow);

      LOG_DEBUG_F("Updating timezone...");
      getTimezone(); // Update timezone info

      LOG_DEBUG_F("Fetching weather data...");
      Clock::getInstance()
          .getWeatherManager()
          .readWeather(); // Fetch weather data

      LOG_DEBUG_F("Fetching currency rates...");
      Clock::getInstance()
          .getCurrencyManager()
          .initialize(); // Initialize currency data

      LOG_DEBUG_F("Updating calendar events...");
      CalendarManager &calendarManager = Clock::getInstance().getCalendarManager();
      if (calendarManager.shouldUpdateToday()) {
        calendarManager.readCalendarEvents(); // Update calendar events
      }

      LOG_DEBUG_F("Adjusting display intensity...");
      setIntensityByTime(timeNow); // Adjust display intensity based on time

      // Fragmentation matters more than raw free space on ESP8266: a falling
      // max-free-block while total free stays flat is what precedes an
      // allocation failure.
      uint32_t freeHeap = ESP.getFreeHeap();
      uint16_t maxBlock = ESP.getMaxFreeBlockSize();
      LOG_INFO_FMT("Heap: %u free, %u largest block, %u%% fragmentation",
                   freeHeap, maxBlock, ESP.getHeapFragmentation());

      LOG_INFO_F("Data update cycle completed successfully");
    } else {
      LOG_ERROR_F("WiFi not connected, skipping data update");
    }

    init_clock_process(); // Reinitialize clock process
  }
}

// Main loop, called repeatedly
void loop() {
  // Check for minute change on every iteration (independent of displayAnimate)
  Clock::getInstance().checkMinuteChange();

  // Periodically check WiFi connection and attempt reconnection if needed.
  // Bug fix #4: the previous call to attemptReconnect() blocked loop() for up
  // to 10 s with no watchdog feeding, risking a
  // hardware-watchdog reset. Instead, we kick off a non-blocking reconnect:
  // WiFi auto-reconnect (enabled in wifi_init) will finish the work in the
  // background. We just log and nudge the stack.
  unsigned long currentTime = millis();
  if (currentTime - lastWiFiCheck > WIFI_CHECK_INTERVAL_MS) {
    lastWiFiCheck = currentTime;

    if (WiFi.status() != WL_CONNECTED) {
      // Auto-reconnect (enabled in wifi_init) is already retrying. Calling
      // WiFi.reconnect() on every tick disconnected first, aborting the
      // SDK's attempt in progress every 60 s, which on a slow AP could keep
      // association from ever completing. Only force it after a long outage,
      // in case auto-reconnect itself has stalled.
      if (!wifiDown) {
        wifiDown = true;
        wifiDownSince = currentTime;
        LOG_WARNING_F("WiFi disconnected, waiting for auto-reconnect...");
      } else if (currentTime - wifiDownSince >= Network::WIFI_FORCE_RECONNECT_MS) {
        LOG_WARNING_F("WiFi still down, forcing non-blocking reconnect...");
        // wifi_init() already leaves the radio in WIFI_STA; only set it if
        // something actually changed it (e.g. a stray WIFI_AP_STA).
        if (WiFi.getMode() != WIFI_STA) {
          WiFi.mode(WIFI_STA);
        }
        // Do NOT block here. The data update cycle already guards all HTTP
        // calls with a WiFi check.
        WiFi.reconnect();
        wifiDownSince = currentTime; // Next forced attempt one interval later
      }
    } else if (wifiDown) {
      wifiDown = false;
      LOG_INFO_F("WiFi reconnected");
    }
  }

  // Brightness follows sunrise/sunset in real time rather than only at the
  // end of each 20-minute update cycle. Cheap: setIntensityByTime() touches
  // the display only when the level actually changes.
  if (currentTime - lastIntensityCheck >= INTENSITY_CHECK_INTERVAL_MS) {
    lastIntensityCheck = currentTime;
    setIntensityByTime(timeClient.getEpochTime());
  }

  if (displayAnimate()) {

    fetchWeatherAndCurrency(); // Fetch weather and currency data
    clock_loop();              // Handle clock logic
    realDisplayText();         // Update the display
  }

  ESP.wdtFeed(); // Feed the watchdog timer
}
