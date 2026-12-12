#pragma once

#include <Arduino.h>
#include "global_config.h"

/**
 * Класс для управления состоянием устройства
 * Инкапсулирует глобальные переменные состояния
 */
class DeviceState {
public:
    static DeviceState& getInstance();

    // Hostname
    String getHostname() const { return hostname_m; }

    // Watch name
    String getWatchName() const { return nameofWatch; }

    // OTA
    bool isOtaRequired() const { return isOTAreq; }

    // MQTT
    bool isMqttEnabled() const { return isMQTT; }

private:
    DeviceState() = default;
    DeviceState(const DeviceState&) = delete;
    DeviceState& operator=(const DeviceState&) = delete;
};
