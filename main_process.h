#pragma once

#include "global_config.h"
#include "led_display.h"
#include "wifi_setup.h"
#include "location_manager.h"
#include "time_manager.h"
#include "dht22_manager.h"
#include "weather_manager.h"
#include "ota_update.h"
#include "clock.h"
#include <Ticker.h>
#include "mqtt_client.h"
#include "constants.h"

extern Ticker updateDataTicker;
extern volatile bool isRunWeather;

// Function prototypes
void runAllUpdates();
void setup();
void fetchWeatherAndCurrency();
void loop();
