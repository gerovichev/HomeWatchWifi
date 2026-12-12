#ifndef WEATHER_MANAGER_H
#define WEATHER_MANAGER_H

#include <Arduino.h>
#include "data_freshness.h"

class WeatherManager {
public:
    // Constructor
    WeatherManager();

    // Methods to interact with weather data
    void readWeather();                       // Reads weather data (replace with real data fetch)
    void printWeatherToScreen() const;        // Prints all weather data
    void printMaxTempToScreen() const;        // Prints max temperature
    void printPressureToScreen() const;       // Prints pressure
    void printHumidityToScreen() const;       // Prints humidity
    void printDescriptionWeatherToScreen() const; // Prints weather description

private:
    // Member variables to store weather data
    int temperature;
    int temp_max;
    int pressure;
    unsigned int main_ext_humidity;
    String description_weather;
    DataFreshness freshness; // Last successful readWeather()

    // True when there is weather data worth drawing; otherwise skips the
    // current display slot and returns false.
    bool hasFreshData() const;
};

#endif // WEATHER_MANAGER_H
