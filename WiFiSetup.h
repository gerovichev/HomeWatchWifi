#pragma once

#include <ESP8266WiFi.h>

class WIFISetup
{
  public:
      // Function declarations for WiFi setup
      void wifi_init();

  private:
      // Attempt direct connection to saved WiFi credentials
      bool attemptDirectConnection(int maxAttempts);
      
      // Check if WiFi credentials are saved
      bool hasSavedCredentials();
};
