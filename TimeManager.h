#pragma once

#include <ArduinoJson.h>
#include <WiFiClientSecureBearSSL.h>
#include <ESP8266HTTPClient.h>
#include "global_config.h"
#include "location_manager.h"

// Global variables and objects
extern time_t zoneEnd;

extern int offset;
extern String city_name;

time_t localEpoch();
void getTimezone();
void printTimeToScreen();
void printDateToScreen();
void printDayToScreen();
void printCityToScreen();
void ntp_init();
