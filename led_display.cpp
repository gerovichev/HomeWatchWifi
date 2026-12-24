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
  long dayEnd = 0; // Only meaningful (and logged) when sunrise/sunset are known
  if (sunrise != 0 && sunset != 0) {
    long dayStart = (long)(sunrise % 86400L);
    // Night starts NIGHT_DELAY_AFTER_SUNSET_SEC after sunset. That can pass
    // midnight (late summer sunsets at high latitudes), in which case the
    // day window wraps: day is after sunrise OR before the wrapped end.
    dayEnd = ((long)(sunset % 86400L) + Display::NIGHT_DELAY_AFTER_SUNSET_SEC) % 86400L;
    if (dayEnd > dayStart) {
      isDay = nowOfDay > dayStart && nowOfDay < dayEnd;
    } else {
      isDay = nowOfDay > dayStart || nowOfDay < dayEnd;
    }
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
  LOG_DEBUG_FMT("night from: %s", formatTime(dayEnd).c_str());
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

// Upper-cases ASCII and Cyrillic UTF-8 in place. String::toUpperCase() is
// byte-wise toupper(), which leaves multi-byte Cyrillic untouched, so Russian
// weather descriptions stayed lower case while English ones were capitalised.
// Every Cyrillic case pair is 2 bytes in UTF-8, so the length never changes.
void toUpperUtf8(String &text) {
  text.toUpperCase();
  for (unsigned int i = 0; i + 1 < text.length(); ++i) {
    uint8_t lead = text[i];
    uint8_t next = text[i + 1];
    if (lead == 0xD0 && next >= 0xB0 && next <= 0xBF) {        // а..п -> А..П
      text[i + 1] = char(next - 0x20);
    } else if (lead == 0xD1 && next >= 0x80 && next <= 0x8F) { // р..я -> Р..Я
      text[i] = char(0xD0);
      text[i + 1] = char(next + 0x20);
    } else if (lead == 0xD1 && next == 0x91) {                 // ё -> Ё
      text[i] = char(0xD0);
      text[i + 1] = char(0x81);
    } else if (lead < 0xC0) {
      continue; // ASCII (or a stray continuation byte): nothing to skip
    }
    ++i; // Step over the second byte of this 2-byte sequence
  }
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

  M.displayReset();
  M.displayClear();

  // Allow display to stabilize and show the text
  delay(200);

  // Process display animation to ensure text is shown
  for (int i = 0; i < 10; i++) {
    M.displayAnimate();
    delay(50);
  }
}

// Shows short status text at once, without scrolling, for callers that cannot
// pump displayAnimate() (the OTA callbacks run inside ESPhttpUpdate.update()).
// The matrix fits about 5 characters; longer text is clipped, so use
// displayTextInSetup() for anything that must be read in full. This used to
// scroll by hand at 250 ms per character, stalling the OTA download.
void printText(const String& text) {
  LOG_DEBUG_FMT("Printing text: %s", text.c_str());
  // static, not stack: Parola keeps a pointer to the text instead of copying
  // it. displayText() is called directly because M.print() goes through
  // Print::print() -> MD_Parola::write(buffer, size), which animates a heap
  // copy and then frees it, leaving Parola pointing at freed memory.
  static char dataText[Buffer::LED_BUFFER_SIZE];
  strlcpy(dataText, utf2rus(text).c_str(), sizeof(dataText));
  // This bypasses drawStringMax(), so forget what it last drew: otherwise a
  // later drawString() of that same text counts as "unchanged" and never
  // replaces this one on the matrix.
  lastDisplayedText = "";
  newMessageAvailable = false;

  textPosition_t align = (strlen(dataText) > 5) ? PA_LEFT : PA_CENTER;
  M.displayText(dataText, align, 0, 0, PA_PRINT, PA_NO_EFFECT);
  M.displayAnimate(); // PA_PRINT draws on the first call
}
