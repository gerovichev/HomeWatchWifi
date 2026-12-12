// File: mqtt_client.cpp

#include "mqtt_client.h"
#include "dht22_manager.h"
#include "clock.h"
#include "logger.h"
#include "constants.h"

WiFiClient espClient;
PubSubClient client(espClient);

// Connects to the broker, retrying within this call. It runs once per
// 20-minute update cycle (connect, publish, disconnect), so the earlier
// millis()-throttled single attempt meant one transient failure dropped that
// cycle's reading entirely. Returns true when connected.
bool reconnect() {
  if (client.connected()) {
    return true;
  }

  for (int attempt = 1; attempt <= Retry::MAX_ATTEMPTS_MQTT; attempt++) {
    if (WiFi.status() != WL_CONNECTED) {
      LOG_WARNING_F("WiFi not connected, skipping MQTT connection");
      return false;
    }

    LOG_DEBUG_FMT("Attempting MQTT connection (%d/%d)...", attempt,
                  Retry::MAX_ATTEMPTS_MQTT);
    if (client.connect(hostname_m.c_str(), mqtt_user, mqtt_password)) {
      LOG_INFO_F("MQTT connected successfully");
      return true;
    }

    LOG_WARNING_FMT("MQTT connection failed, rc=%d", client.state());
    if (attempt < Retry::MAX_ATTEMPTS_MQTT) {
      delay(Timing::MQTT_RECONNECT_DELAY_MS); // delay() yields
    }
  }

  LOG_ERROR_FMT("MQTT connection failed after %d attempts",
                Retry::MAX_ATTEMPTS_MQTT);
  return false;
}


void setup_mqtt() {
  LOG_INFO_FMT("MQTT broker: %s:1883", mqtt_server);
  client.setServer(mqtt_server, 1883);
  client.setSocketTimeout(Timing::MQTT_SOCKET_TIMEOUT_SEC);
  LOG_INFO_FMT("MQTT topic: %s", mqtt_topic_str.c_str());
}

void publish_temperature() {
  if (!client.connected()) {
    LOG_DEBUG_F("Skipping MQTT publish: broker is disconnected");
    return;
  }

  Dht22_manager& dht22_manager = Clock::getInstance().getDht22();
  float temperature = dht22_manager.getHomeTemp();
  
  if (isnan(temperature)) {
    LOG_ERROR_F("Failed to read temperature from DHT sensor!");
    return;
  }

  LOG_DEBUG_FMT("Publishing temperature: %.2f C", temperature);

  // snprintf bounds-checks and truncates; dtostrf does not and will write past
  // the end of the buffer for unexpectedly large/garbled sensor values.
  char tempString[Buffer::TEMP_STRING_SIZE];
  snprintf(tempString, sizeof(tempString), "%.2f", temperature);

  if (client.publish(mqtt_topic_str.c_str(), tempString)) {
    LOG_VERBOSE_F("Temperature published to MQTT successfully");
  } else {
    LOG_WARNING_F("Failed to publish temperature to MQTT");
  }
}
