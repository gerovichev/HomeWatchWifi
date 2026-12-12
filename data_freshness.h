#pragma once

#include <Arduino.h>
#include "constants.h"

// Tracks whether a value fetched from a REST API is recent enough to show.
//
// A failed fetch keeps the previous value instead of clearing it, so one
// transient error does not blank the display for a whole update cycle. Once
// no fetch has succeeded for Timing::DATA_MAX_AGE_MS the value counts as
// missing, and its display slot is skipped rather than showing stale data.
// Before the first successful fetch the value is always missing, so the
// zero-initialised defaults ("0°C", "$ 0.00") are never drawn.
class DataFreshness {
public:
  void markUpdated() {
    valid = true;
    updatedMs = millis();
  }

  // Not a pure read: an expired value is latched invalid here, so millis()
  // wrapping after ~49.7 days cannot make a long-stale value look fresh again.
  bool isFresh() const {
    if (valid && millis() - updatedMs > Timing::DATA_MAX_AGE_MS) {
      valid = false;
    }
    return valid;
  }

private:
  mutable bool valid = false;
  unsigned long updatedMs = 0;
};
