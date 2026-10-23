#include "led_display.h"
#include "constants.h"
#include "logger.h"

// Global variables
bool newMessageAvailable = false;
MD_Parola M = MD_Parola(HARDWARE_TYPE, CS_PIN, MAX_DEVICES);
String lastDisplayedText = "";

// MD_Parola keeps a raw pointer to the text it animates instead of copying it.
// Handing it lastDisplayedText.c_str() let drawStringMax() rewrite (or, for a
// longer string, reallocate) that memory mid-scroll, e.g. on a minute change.
// This buffer is written only in showTextOnDisplay(), right after
// displayReset(), so it never changes under a running animation.
static char parolaText[Buffer::LED_BUFFER_SIZE];


// Sets the intensity of the display
void setIntensity(byte intensity) { M.setIntensity(intensity); }

// Function to convert time_t to a readable string format
String formatTime(time_t rawTime) {
  int hours = (rawTime % 86400L) / 3600;
  int minutes = (rawTime % 3600) / 60;
  int seconds = rawTime % 60;

  char timeStr[Buffer::TIME_STRING_SIZE];
  sprintf(timeStr, "%02d:%02d:%02d", hours, minutes, seconds);

  return String(timeStr);
}

// Sets the intensity based on the current local time. Called every minute
// from loop() and after each update cycle; only writes to the display when
// the level changes.
void setIntensityByTime(time_t timeNow) {
  static int appliedIntensity = -1;

  // timeNow, sunrise and sunset are all local-time epochs (the weather
  // manager adds the timezone offset), so % 86400 is the local time of day.
  // Comparing times of day rather than full epochs keeps working when the
  // weather fetch fails for a while: yesterday's sunrise/sunset are only
  // minutes off, while comparing against yesterday's full epochs would read
  // as "after sunset" all day.
  long nowOfDay = (long)(timeNow % 86400L);
  bool isDay;
  if (sunrise != 0 && sunset != 0) {
    isDay = nowOfDay > (long)(sunrise % 86400L) &&
            nowOfDay < (long)(sunset % 86400L);
  } else {
    // No weather data yet (e.g. the boot-time fetch failed): fall back to a
    // fixed window instead of leaving the display at night level all day.
    int hour = nowOfDay / 3600;
    isDay = hour >= Display::FALLBACK_DAY_START_HOUR &&
            hour < Display::FALLBACK_DAY_END_HOUR;
  }
  int intensity = isDay ? intensity_day : Display::INTENSITY_NIGHT;

  if (intensity == appliedIntensity) {
    return;
  }
  appliedIntensity = intensity;

  LOG_DEBUG_FMT("sunrise: %s", formatTime(sunrise).c_str());
  LOG_DEBUG_FMT("Time: %s", formatTime(timeNow).c_str());
  LOG_DEBUG_FMT("sunset: %s", formatTime(sunset).c_str());
  LOG_DEBUG_FMT("intensity: %d", intensity);
  M.setIntensity(intensity);
}

// Converts UTF-8 to Russian characters
String utf2rus(const String &source) {
  String target;
  target.reserve(source.length());

  for (int i = 0, k = source.length(); i < k; ++i) {
    unsigned char n = source[i];
    if (n >= 0xC0) {
      switch (n) {
      case 0xD0: {
        if (i + 1 >= k) { // Truncated sequence: drop the dangling lead byte
          continue;
        }
        n = source[++i];
        if (n == 0x81) {
          n = 0xA8;
        } else if (n >= 0x90 && n <= 0xBF) {
          n += 0x30;
        }
        break;
      }
      case 0xD1: {
        if (i + 1 >= k) {
          continue;
        }
        n = source[++i];
        if (n == 0x91) {
          n = 0xB8;
        } else if (n >= 0x80 && n <= 0x8F) {
          n += 0x70;
        }
        break;
      }
      }
    }
    target += char(n);
  }

  return target;
}

// Draws a string on the LED display
void drawStringMax(const String &tape) {
  String convertedText = utf2rus(tape);
  if (convertedText != lastDisplayedText) {
    lastDisplayedText = convertedText;
    newMessageAvailable = true;
  }
}

// Helper to display text with correct alignment based on length
static void showTextOnDisplay(const char *prefix) {
  if (newMessageAvailable) {
    newMessageAvailable = false;
    M.displayReset();
    LOG_INFO_FMT("%s%s", prefix, lastDisplayedText.c_str());
    M.displayClear();
    strlcpy(parolaText, lastDisplayedText.c_str(), sizeof(parolaText));

    if (strlen(parolaText) > 5) {
      M.displayText(parolaText, PA_LEFT,
                    Display::SCROLL_SPEED_MS, Display::PAUSE_TIME_MS,
                    PA_SCROLL_LEFT, PA_NO_EFFECT);
    } else {
      M.displayText(parolaText, PA_CENTER,
                    Display::SCROLL_SPEED_MS, Display::PAUSE_TIME_MS, PA_PRINT,
                    PA_NO_EFFECT);
    }
  }
}

// Displays the text on the LED display
void realDisplayText() {
  if (M.displayAnimate()) {
    showTextOnDisplay(">> Display: ");
  }
}

// Force display text (for use in setup when display may not be ready)
void forceDisplayText() {
  showTextOnDisplay(">> Force Display: ");
}

// Wait for animation to complete — guarded by a 5 s timeout so a stalled
// display never hangs setup() long enough to trip the hardware watchdog.
void waitForAnimation() {
  const unsigned long start = millis();
  while (!displayAnimate()) {
    if (millis() - start > 5000UL) {
      LOG_WARNING_F("waitForAnimation() timeout — display may be stalled");
      break;
    }
    yield();
    delay(50);
  }
}

// Display text in setup (draw, force display, and wait for animation)
void displayTextInSetup(const String &text) {
  drawStringMax(text);
  forceDisplayText();
  waitForAnimation();
}

// Animates the display
bool displayAnimate() { return M.displayAnimate(); }

// Initializes the LED matrix display
void matrixSetup() {
  M.begin();
  M.displayClear();
  M.displaySuspend(false);
  M.setInvert(false);
  M.setFont(CRMrusTxt);
  M.setIntensity(Display::INTENSITY_NIGHT); // Set visible intensity for startup

  // Small delay to ensure display is ready
  delay(100);

  // Display "MAX7201" immediately at startup with points
  M.displayReset();
  M.displayClear();
  // M.displayText("MAX7201", PA_CENTER, 0, 0, PA_PRINT, PA_NO_EFFECT);

  // Allow display to stabilize and show the text
  delay(200);

  // Process display animation to ensure text is shown
  for (int i = 0; i < 10; i++) {
    M.displayAnimate();
    delay(50);
  }
}

// Prints the given text on the LED display
void printText(const String& text) {
  LOG_DEBUG_FMT("Printing text: %s", text.c_str());
  // static, not stack: M.print() does not block until the text is drawn
  // (MD_Parola::write() loops `while (displayAnimate())`, which exits at once),
  // so Parola keeps pointing at this buffer after we return.
  static char dataText[Buffer::LED_BUFFER_SIZE];
  String converted = utf2rus(text);
  snprintf(dataText, sizeof(dataText), "     %s", converted.c_str());

  // Bug fix #11: 5 spaces are prepended, so subtract 5 (was 6, off by one).
  int textLength = (int)strlen(dataText) - 5;
  if (textLength < 0) {
    textLength = 0;
  }

  if (textLength > 5) {
    for (int i = 0; i < textLength; i++) {
      M.print(&dataText[i]);
      // Use yield() instead of delay() to allow other tasks to run
      // Small delay is acceptable here for display animation
      yield();
      delay(250); // Keep delay for display timing, but allow yield
    }
  } else {
    M.print(&dataText[5]);
  }
}
