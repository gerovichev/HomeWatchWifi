#ifndef LOGGER_H
#define LOGGER_H

#include <Arduino.h>

// Log levels
enum LogLevel {
    LOG_LEVEL_NONE = 0,
    LOG_LEVEL_ERROR = 1,
    LOG_LEVEL_WARNING = 2,
    LOG_LEVEL_INFO = 3,
    LOG_LEVEL_DEBUG = 4,
    LOG_LEVEL_VERBOSE = 5
};

class Logger {
public:
    static Logger& getInstance();
    
    void begin(unsigned long baudRate = 115200);
    void setLogLevel(LogLevel level);
    LogLevel getLogLevel() const;
    // Checked by the LOG_* macros BEFORE their arguments are evaluated.
    bool isEnabled(LogLevel level) const { return isInitialized && level <= logLevel; }
    
    void error(const String& message);
    void warning(const String& message);
    void info(const String& message);
    void debug(const String& message);
    void verbose(const String& message);
    
    void error(const __FlashStringHelper* message);
    void warning(const __FlashStringHelper* message);
    void info(const __FlashStringHelper* message);
    void debug(const __FlashStringHelper* message);
    void verbose(const __FlashStringHelper* message);

    void logf(LogLevel level, const char* format, ...);

private:
    Logger() : logLevel(LOG_LEVEL_INFO), isInitialized(false) {}
    Logger(const Logger&) = delete;
    Logger& operator=(const Logger&) = delete;
    
    void log(LogLevel level, const String& message);
    void log(LogLevel level, const __FlashStringHelper* message);
    const char* getLevelString(LogLevel level);
    
    LogLevel logLevel;
    bool isInitialized;
};

// All macros test the level first and only then evaluate their arguments.
// Without the guard, every argument expression ran even at LOG_LEVEL_NONE
// (the stock setting): String building, IPAddress::toString(), formatTime()
// and friends cost heap churn on every call for output nobody would see.
#define LOG_AT(level, call)                          \
  do {                                               \
    if (Logger::getInstance().isEnabled(level)) {    \
      Logger::getInstance().call;                    \
    }                                                \
  } while (0)

// Convenience macros for logging
#define LOG_ERROR(msg) LOG_AT(LOG_LEVEL_ERROR, error(msg))
#define LOG_WARNING(msg) LOG_AT(LOG_LEVEL_WARNING, warning(msg))
#define LOG_INFO(msg) LOG_AT(LOG_LEVEL_INFO, info(msg))
#define LOG_DEBUG(msg) LOG_AT(LOG_LEVEL_DEBUG, debug(msg))
#define LOG_VERBOSE(msg) LOG_AT(LOG_LEVEL_VERBOSE, verbose(msg))

// Macros with Flash strings
#define LOG_ERROR_F(msg) LOG_AT(LOG_LEVEL_ERROR, error(F(msg)))
#define LOG_WARNING_F(msg) LOG_AT(LOG_LEVEL_WARNING, warning(F(msg)))
#define LOG_INFO_F(msg) LOG_AT(LOG_LEVEL_INFO, info(F(msg)))
#define LOG_DEBUG_F(msg) LOG_AT(LOG_LEVEL_DEBUG, debug(F(msg)))
#define LOG_VERBOSE_F(msg) LOG_AT(LOG_LEVEL_VERBOSE, verbose(F(msg)))

// Macros for formatted logging
#define LOG_ERROR_FMT(fmt, ...) LOG_AT(LOG_LEVEL_ERROR, logf(LOG_LEVEL_ERROR, fmt, __VA_ARGS__))
#define LOG_WARNING_FMT(fmt, ...) LOG_AT(LOG_LEVEL_WARNING, logf(LOG_LEVEL_WARNING, fmt, __VA_ARGS__))
#define LOG_INFO_FMT(fmt, ...) LOG_AT(LOG_LEVEL_INFO, logf(LOG_LEVEL_INFO, fmt, __VA_ARGS__))
#define LOG_DEBUG_FMT(fmt, ...) LOG_AT(LOG_LEVEL_DEBUG, logf(LOG_LEVEL_DEBUG, fmt, __VA_ARGS__))
#define LOG_VERBOSE_FMT(fmt, ...) LOG_AT(LOG_LEVEL_VERBOSE, logf(LOG_LEVEL_VERBOSE, fmt, __VA_ARGS__))

#endif // LOGGER_H

