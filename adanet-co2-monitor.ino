// #define DEBUG
// This unit is an early build: its original v0.2.0 firmware used the LC709203F fuel gauge and
// the ThinkInk_213_Tricolor_RW panel driver, so both of these must stay off for it.
// #define USE_MAX17048
// #define USE_TRICOLOR_MFGNR

#include <stdarg.h>
#include <stdio.h>

#include <Adafruit_DPS310.h>
#ifdef USE_MAX17048
#include "Adafruit_MAX1704X.h"
#else
#include <Adafruit_LC709203F.h>
#endif
#include <Adafruit_ThinkInk.h>
#include <Preferences.h>
#include <SensirionI2cScd4x.h>
#include <Wire.h>

#include "aio_sync.h"

static constexpr uint32_t VERSION_MAJOR = 0;
static constexpr uint32_t VERSION_MINOR = 2;
static constexpr uint32_t VERSION_PATCH = 4;

static constexpr int16_t EPD_DC = 10;    // can be any pin, but required!
static constexpr int16_t EPD_CS = 9;     // can be any pin, but required!
static constexpr int16_t EPD_RESET = -1; // can set to -1 and share with chip Reset (can't deep sleep)
static constexpr int16_t EPD_BUSY = -1;  // can set to -1 to not use a pin (will wait a fixed delay)

static constexpr int16_t CHAR_WIDTH = 6;  // width of a character in pixels
static constexpr int16_t CHAR_HEIGHT = 8; // height of a character in pixels

static constexpr int16_t HEADER_SIZE = 3; // text size of header
static constexpr int16_t BODY_SIZE = 6;   // text size of body
static constexpr int16_t FOOTER_SIZE = 2; // text size of footer
static constexpr int16_t ERROR_SIZE = 2;  // text size of error
static constexpr int16_t MAXVAL_SIZE = 2; // text size of max value
static constexpr int16_t MAXLBL_SIZE = 1; // text size of max label

static constexpr uint32_t DISPLAY_WAIT = 180; // wait between display updates in seconds

static constexpr uint32_t NUM_MEASUREMENTS = 2; // number of measurements to take
static constexpr uint32_t MEASUREMENT_WAIT = 5; // nominal SCD4x measurement interval in seconds
static constexpr uint32_t READY_INITIAL_WAIT_MS = 4000; // sleep before polling the SCD4x data-ready flag
static constexpr uint32_t READY_POLL_MS = 250;          // interval between data-ready polls
static constexpr uint32_t READY_TIMEOUT_MS = 4000;      // give up if no data this long after the initial wait
static constexpr uint16_t SCD4X_NOT_READY = 0x00FF;     // low-16-bit error code for data-ready timeout
static constexpr uint32_t MIN_DEEP_SLEEP_S = 60;        // never deep sleep for less than this
static constexpr uint16_t CO2_LIMIT = 800;      // CDC CO2 ppm limit
static constexpr uint16_t CO2_CLEAR = 750;      // once red, CO2 stays red until it drops below this

// no screen refreshes from QUIET_START_HOUR to QUIET_END_HOUR local time (measuring and uploading continue)
static constexpr int QUIET_START_HOUR = 0; // midnight
static constexpr int QUIET_END_HOUR = 7;   // 7 AM

static constexpr int16_t SPARK_HEIGHT = 15; // pixel height of the 24-hour CO2 graph in the footer
static constexpr int16_t STATUS_SIZE = 1;   // text size of the status lines under the CO2 value

// only redraw the e-ink screen when something visible changes by at least these amounts
static constexpr uint16_t CO2_DELTA = 25;           // ppm, applies to current, day max and week max
static constexpr float TEMP_DELTA_F = 1.0f;         // degrees, when displaying Fahrenheit
static constexpr float TEMP_DELTA_C = 0.5f;         // degrees, when displaying Celsius
static constexpr float HUMIDITY_DELTA = 3.0f;       // %RH
static constexpr uint16_t PRESSURE_DELTA = 2;       // hPa
static constexpr uint8_t FORCE_REFRESH_WAKES = 5;   // always redraw at least every 5 wakes (15 min)
static constexpr uint32_t DRAW_STATE_MAGIC = 0xADA0C023;

static constexpr int16_t BATT_WIDTH = 3 * FOOTER_SIZE * CHAR_WIDTH;
static constexpr float BATT_WARN_LIMIT = 15.0f;
static constexpr float BATT_ERROR_LIMIT = 5.0f;

static constexpr size_t MESSAGE_SIZE = 256;

static constexpr uint8_t CO2_VAL_STRING_LEN = 10;

// number of seconds in a day: 60s * 60min * 24hrs = 86400
static constexpr int32_t UPDATES_PER_DAY = (86400 / DISPLAY_WAIT);
static constexpr int32_t UPDATES_PER_WEEK = UPDATES_PER_DAY * 7;

#ifdef USE_TRICOLOR_MFGNR
static ThinkInk_213_Tricolor_MFGNR display(EPD_DC, EPD_RESET, EPD_CS, -1, EPD_BUSY);
#else
static ThinkInk_213_Tricolor_RW display(EPD_DC, EPD_RESET, EPD_CS, -1, EPD_BUSY);
#endif

static SensirionI2cScd4x scd4x;

#ifdef USE_MAX17048
static Adafruit_MAX17048 maxlipo;
#else
static Adafruit_LC709203F lc;
#endif

static Adafruit_DPS310 dps;

static uint32_t error;
static char message[MESSAGE_SIZE];

static Preferences pref;

typedef enum
{
  ALIGN_LEFT,
  ALIGN_CENTER,
  ALIGN_RIGHT
} Alignment;

typedef enum
{
  ERROR_NONE,
  ERROR_CO2_SENSOR,
  ERROR_PRESSURE_SENSOR,
  ERROR_BATT_SENSOR,
  ERROR_LOW_BATT,
} Error;

// the week of history (6.7 KB) lives in RTC fast memory, leaving RTC slow memory for Wi-Fi
// and the Adafruit IO upload buffer; the ESP32-S3 always keeps RTC fast memory powered in deep sleep
RTC_FAST_ATTR static uint16_t co2HistoryFifo[UPDATES_PER_WEEK] = {0};
RTC_FAST_ATTR static uint16_t co2HistoryHead = 0;

RTC_DATA_ATTR static uint32_t errorPrev = ERROR_NONE;

// values shown by the last successful (non-error) draw, used to skip redundant redraws
RTC_DATA_ATTR static uint32_t lastDrawMagic = 0; // != DRAW_STATE_MAGIC means nothing valid drawn yet
RTC_DATA_ATTR static uint16_t lastCo2 = 0;
RTC_DATA_ATTR static uint16_t lastDayMax = 0;
RTC_DATA_ATTR static uint16_t lastWeekMax = 0;
RTC_DATA_ATTR static uint16_t lastPressure = 0;
RTC_DATA_ATTR static float lastDispTemp = 0.0f; // in displayed units
RTC_DATA_ATTR static float lastHumidity = 0.0f;
RTC_DATA_ATTR static int8_t lastTempUnits = 0;
RTC_DATA_ATTR static int16_t lastBattPx = -1;
RTC_DATA_ATTR static bool lastBattWarn = false;
RTC_DATA_ATTR static uint8_t wakesSinceDraw = 0;
RTC_DATA_ATTR static bool errorScreenShown = false; // the screen currently shows the error in errorPrev
RTC_DATA_ATTR static bool screenStale = false;      // a refresh was held back during quiet hours

// when CO2 last moved by CO2_DELTA or more (time() value; see aioFixTime) and the value it moved to
RTC_DATA_ATTR static uint32_t co2ChangeTime = 0;
RTC_DATA_ATTR static uint16_t co2ChangeRef = 0;

// whether the current CO2 value counts as high (red), with hysteresis between CO2_CLEAR and CO2_LIMIT
RTC_DATA_ATTR static bool co2High = false;
RTC_DATA_ATTR static bool lastCo2High = false;

typedef enum
{
  REFRESH_SKIP,
  REFRESH_BOOT,
  REFRESH_ERROR_CHANGED,
  REFRESH_FORCED,
  REFRESH_UNITS,
  REFRESH_TEMP,
  REFRESH_CO2,
  REFRESH_DAY_MAX,
  REFRESH_WEEK_MAX,
  REFRESH_HUMIDITY,
  REFRESH_PRESSURE,
  REFRESH_BATTERY,
} RefreshReason;

static const char *const REFRESH_REASON_NAMES[] = {
    "skip", "boot", "error changed", "forced", "units", "temp", "co2",
    "day max", "week max", "humidity", "pressure", "battery"};

static bool changedBy(const uint16_t a, const uint16_t b, const uint16_t delta)
{
  return abs(static_cast<int32_t>(a) - static_cast<int32_t>(b)) >= delta;
}

static bool crossedLimit(const uint16_t a, const uint16_t b, const uint16_t limit)
{
  return (a >= limit) != (b >= limit);
}

// decide whether the e-ink screen needs a (slow, flickery) full refresh
RefreshReason shouldRefresh(const bool timerWake, const int8_t tempUnits, const float dispTemp, const float humidity,
                            const uint16_t co2, const uint16_t pressure, const uint16_t dayMax, const uint16_t weekMax,
                            const int16_t battPx, const bool battWarn, const bool high)
{
  if (!timerWake || screenStale)
    return REFRESH_BOOT; // power-on, reset, new firmware, or end of quiet hours: redraw everything
  if (error != ERROR_NONE)
    return (error == errorPrev && errorScreenShown) ? REFRESH_SKIP // same error already on screen
                                                    : REFRESH_ERROR_CHANGED;
  if (error != errorPrev || lastDrawMagic != DRAW_STATE_MAGIC)
    return REFRESH_ERROR_CHANGED; // error cleared, or no good reading drawn yet
  if ((wakesSinceDraw + 1) >= FORCE_REFRESH_WAKES)
    return REFRESH_FORCED;
  if (tempUnits != lastTempUnits)
    return REFRESH_UNITS;
  if (fabsf(dispTemp - lastDispTemp) >= ((tempUnits == 'F') ? TEMP_DELTA_F : TEMP_DELTA_C))
    return REFRESH_TEMP;
  if (changedBy(co2, lastCo2, CO2_DELTA) || (high != lastCo2High))
    return REFRESH_CO2;
  if (changedBy(dayMax, lastDayMax, CO2_DELTA) || crossedLimit(dayMax, lastDayMax, CO2_LIMIT) ||
      ((dayMax == weekMax) != (lastDayMax == lastWeekMax)))
    return REFRESH_DAY_MAX;
  if (changedBy(weekMax, lastWeekMax, CO2_DELTA) || crossedLimit(weekMax, lastWeekMax, CO2_LIMIT))
    return REFRESH_WEEK_MAX;
  if (fabsf(humidity - lastHumidity) >= HUMIDITY_DELTA)
    return REFRESH_HUMIDITY;
  if (changedBy(pressure, lastPressure, PRESSURE_DELTA))
    return REFRESH_PRESSURE;
  if ((battPx != lastBattPx) || (battWarn != lastBattWarn))
    return REFRESH_BATTERY;
  return REFRESH_SKIP;
}

void checkSCD4xError(const uint16_t scd4xError)
{
  if (scd4xError)
  {
    error = (ERROR_CO2_SENSOR << 16) | scd4xError;
    errorToString(scd4xError, message, MESSAGE_SIZE);
  }
}

void printfAligned(const uint8_t size, const Alignment alignment, const int16_t y, const uint16_t color, const char *fmt, ...)
{
  char buffer[MESSAGE_SIZE];
  va_list args;
  va_start(args, fmt);
  vsnprintf(buffer, sizeof(buffer), fmt, args);
  va_end(args);

  display.setTextSize(size);
  display.setTextColor(color);
  switch (alignment)
  {
  case ALIGN_CENTER:
    display.setCursor((display.width() - strlen(buffer) * size * CHAR_WIDTH) / 2, y);
    break;
  case ALIGN_RIGHT:
    display.setCursor(display.width() - 1 - strlen(buffer) * size * CHAR_WIDTH, y);
    break;
  // ALIGN_LEFT
  default:
    display.setCursor(0, y);
    break;
  }
  display.print(buffer);
}

// co2HisotryAdd() and co2HistoryRead() manipulate a circular buffer
// stored in co2HisotryFifo array located in RTC memory space which survives deep sleep
// co2HistoryHead points to where the next value will be stored
void co2HistoryAdd(const uint16_t co2)
{
  co2HistoryFifo[co2HistoryHead] = co2;
  ++co2HistoryHead %= UPDATES_PER_WEEK;
}

uint16_t co2HistoryRead(const uint16_t index)
{
  // following a call to co2HistoryAdd, co2HistoryHead points to the next available slot
  // therefore the latest/most recently updated value is located at (co2HistoryHead - 1)
  // and the value index steps back is located at (co2HistoryHead - 1 - index)
  int16_t idx = co2HistoryHead - 1 - index;

  // handle the wraparound of the circular buffer
  while (idx < 0)
  {
    idx += UPDATES_PER_WEEK;
  }

  return co2HistoryFifo[idx];
}

void computeCo2Max(uint16_t &dayMax, uint16_t &weekMax)
{
  dayMax = 0;
  weekMax = 0;

  for (uint16_t i = 0; i < UPDATES_PER_WEEK; i++)
  {
    if (i < UPDATES_PER_DAY)
    {
      if (co2HistoryRead(i) > dayMax)
      {
        dayMax = co2HistoryRead(i);
      }
    }
    if (co2HistoryRead(i) > weekMax)
    {
      weekMax = co2HistoryRead(i);
    }
  }
}

void formatCo2(const uint16_t primaryCo2Val, const uint16_t secondaryCo2Val, char *str)
{
  if ((primaryCo2Val > 9999 && secondaryCo2Val > 999) || (primaryCo2Val > 999 && secondaryCo2Val > 9999))
  {
    snprintf(str, CO2_VAL_STRING_LEN, "%.0fK", static_cast<float>(secondaryCo2Val) / 1000.f);
  }
  else
  {
    snprintf(str, CO2_VAL_STRING_LEN, "%u", secondaryCo2Val);
  }
}

// format a time as e.g. "8:05 AM" (no leading zero)
static const char *formatClock(const time_t t, char *out, const size_t size)
{
  struct tm local;
  localtime_r(&t, &local);
  strftime(out, size, "%I:%M %p", &local);
  return (out[0] == '0') ? out + 1 : out;
}

// true between QUIET_START_HOUR and QUIET_END_HOUR local time; false while the clock is unknown
static bool inQuietHours()
{
  const time_t now = aioFixTime(time(nullptr));
  if (now == 0)
    return false;
  struct tm local;
  localtime_r(&now, &local);
  return (local.tm_hour >= QUIET_START_HOUR) && (local.tm_hour < QUIET_END_HOUR);
}

// draw the last 24 hours of CO2 as a filled area graph, oldest on the left. Each column is the
// average of the readings it covers; gaps (no reading or an error) stay blank; columns at or above
// CO2_LIMIT are red. The vertical scale fits the data but always spans at least 300 ppm, so a
// quiet day stays flat instead of magnifying sensor noise.
static void drawSparkline(const int16_t x, const int16_t bottom, const int16_t width, const int16_t height)
{
  if (width < 2)
    return;
  static uint16_t columns[250];
  const int16_t n = min<int16_t>(width, 250);
  uint16_t lo = UINT16_MAX;
  uint16_t hi = 0;
  for (int16_t c = 0; c < n; c++)
  {
    // history index 0 is the newest reading, UPDATES_PER_DAY - 1 the oldest
    const int32_t newest = static_cast<int32_t>(n - 1 - c) * UPDATES_PER_DAY / n;
    const int32_t oldest = static_cast<int32_t>(n - c) * UPDATES_PER_DAY / n;
    uint32_t sum = 0;
    uint16_t count = 0;
    for (int32_t i = newest; i < oldest; i++)
    {
      const uint16_t v = co2HistoryRead(static_cast<uint16_t>(i));
      if (v != 0)
      {
        sum += v;
        count++;
      }
    }
    columns[c] = count ? static_cast<uint16_t>(sum / count) : 0;
    if (columns[c] != 0)
    {
      lo = min(lo, columns[c]);
      hi = max(hi, columns[c]);
    }
  }
  if (hi == 0)
    return; // no data yet
  if (hi - lo < 300)
    lo = (hi > 300) ? hi - 300 : 0;

  for (int16_t c = 0; c < n; c++)
  {
    if (columns[c] == 0)
      continue;
    const int16_t h = 1 + static_cast<int16_t>(static_cast<int32_t>(columns[c] - lo) * (height - 1) / (hi - lo));
    display.drawFastVLine(x + c, bottom - h + 1, h, columns[c] >= CO2_LIMIT ? EPD_RED : EPD_BLACK);
  }
}

void setup()
{
  // must be read before any light sleep below, which overwrites the wakeup cause
  const bool timerWake = (esp_sleep_get_wakeup_cause() == ESP_SLEEP_WAKEUP_TIMER);

#ifdef LOG_REFRESH
  Serial.begin(115200);
#endif

  // the TZ environment variable doesn't survive deep sleep, so set it on every wake
  setenv("TZ", LOCAL_TIMEZONE, 1);
  tzset();

  // turn on i2c power
  digitalWrite(I2C_POWER, HIGH);

  // turn off neopixel power
  digitalWrite(NEOPIXEL_POWER, !NEOPIXEL_POWER_ON);

#ifdef DEBUG
  Serial.begin(115200);
  while (!Serial)
    delay(10);
  Serial.print("Adanet CO2 Monitor v");
  Serial.print(VERSION_MAJOR);
  Serial.print(".");
  Serial.print(VERSION_MINOR);
  Serial.print(".");
  Serial.println(VERSION_PATCH);
#else
  // TODO(drw): is this necessary?
  delay(1000);
#endif

  error = ERROR_NONE;

  pref.begin("adanet-co2", true);
  // get temperature display units preference from flash
  const int8_t tempUnits = pref.getChar("temp_units", 'C');
  pref.end();

float batt = 0.0f;
#ifdef USE_MAX17048
  // setup max17048 battery fuel gauge
  if (!maxlipo.begin())
  {
    error = ERROR_BATT_SENSOR << 16;
    snprintf(message, MESSAGE_SIZE, "Couldn't find Adafruit MAX17048, make sure a battery is plugged in");
  }

  if (error == ERROR_NONE)
  {
#ifdef DEBUG
    Serial.println(F("Found MAX17048"));
#endif
    esp_sleep_enable_timer_wakeup(1000000ull);
    esp_light_sleep_start();

    batt = maxlipo.cellPercent();
    maxlipo.hibernate();

#ifdef DEBUG
    Serial.print("Battery = ");
    Serial.println(batt);
#endif

    if (batt < BATT_ERROR_LIMIT)
    {
      error = ERROR_LOW_BATT << 16;
      snprintf(message, MESSAGE_SIZE, "Battery voltage too low, please charge");
    }
  }
#else
  // setup lc709203f battery fuel gauge
  if (!lc.begin())
  {
    error = ERROR_BATT_SENSOR << 16;
    snprintf(message, MESSAGE_SIZE, "Couldn't find LC709203F, make sure a battery is plugged in");
  }

  if (error == ERROR_NONE)
  {
#ifdef DEBUG
    Serial.println(F("Found LC709203F"));
#endif

    // TODO(drw): set with DPS310 value? (default temperature in i2c mode is 25C)
    lc.setTemperatureMode(LC709203F_TEMPERATURE_I2C);
#ifdef DEBUG
    Serial.print("Cell Temperature = ");
    Serial.println(lc.getCellTemperature());
#endif

    lc.setPackSize(LC709203F_APA_2000MAH);

    batt = lc.cellPercent();
    lc.setPowerMode(LC709203F_POWER_SLEEP);

#ifdef DEBUG
    Serial.print("Battery = ");
    Serial.println(batt);
#endif

    if (batt < BATT_ERROR_LIMIT)
    {
      error = ERROR_LOW_BATT << 16;
      snprintf(message, MESSAGE_SIZE, "Battery voltage too low, please charge");
    }
  }
#endif

  // setup dps310 pressure sensor
  if ((error == ERROR_NONE) && !dps.begin_I2C())
  {
    error = ERROR_PRESSURE_SENSOR << 16;
    snprintf(message, MESSAGE_SIZE, "Failed to find DPS");
  }

  if (error == ERROR_NONE)
  {
    dps.configureTemperature(DPS310_64HZ, DPS310_64SAMPLES);
    dps.configurePressure(DPS310_64HZ, DPS310_64SAMPLES);

    // setup scd4x co2 sensor
    Wire.begin();
    scd4x.begin(Wire, 0x62);

    checkSCD4xError(scd4x.startPeriodicMeasurement());
  }

  uint32_t measurements = 0;
  uint16_t co2 = 0, pressure = 0;
  float temperature = 0.0f, humidity = 0.0f;
  uint32_t readyMs = 0; // how long the last measurement took to become ready (for logging)
  while ((error == ERROR_NONE) && (measurements++ < NUM_MEASUREMENTS))
  {
    // sleep most of the measurement interval, then poll the sensor's data-ready flag
    // instead of assuming a reading exists after a fixed delay
    const uint32_t waitStart = millis();
#ifdef DEBUG
    delay(READY_INITIAL_WAIT_MS);
#else
    esp_sleep_enable_timer_wakeup(READY_INITIAL_WAIT_MS * 1000ull);
    esp_light_sleep_start();
#endif

    bool dataReady = false;
    while (error == ERROR_NONE)
    {
      checkSCD4xError(scd4x.getDataReadyStatus(dataReady));
      if (dataReady || (error != ERROR_NONE) || (millis() - waitStart >= READY_INITIAL_WAIT_MS + READY_TIMEOUT_MS))
        break;
#ifdef DEBUG
      delay(READY_POLL_MS);
#else
      esp_sleep_enable_timer_wakeup(READY_POLL_MS * 1000ull);
      esp_light_sleep_start();
#endif
    }
    readyMs = millis() - waitStart;

    if ((error == ERROR_NONE) && !dataReady)
    {
      error = (ERROR_CO2_SENSOR << 16) | SCD4X_NOT_READY;
      snprintf(message, MESSAGE_SIZE, "CO2 sensor not ready - check wiring/insulation");
    }

    if (error != ERROR_NONE)
      break;

    if (dps.temperatureAvailable() && dps.pressureAvailable())
    {
      sensors_event_t temp_event, pressure_event;
      dps.getEvents(&temp_event, &pressure_event);

#ifdef DEBUG
      Serial.print(F("Temperature = "));
      Serial.println(temp_event.temperature);
      Serial.print(F("Pressure = "));
      Serial.println(pressure_event.pressure);
#endif

      pressure = static_cast<uint16_t>(pressure_event.pressure);
      checkSCD4xError(scd4x.setAmbientPressureRaw(pressure));
    }
    else
    {
      error = ERROR_PRESSURE_SENSOR << 16;
      snprintf(message, MESSAGE_SIZE, "Pressure data not available");
    }

    if (error == ERROR_NONE)
    {
      // try to read measurement
      checkSCD4xError(scd4x.readMeasurement(co2, temperature, humidity));
    }

#ifdef DEBUG
    if (error == ERROR_NONE)
    {
      Serial.print("CO2 = ");
      Serial.println(co2);
      Serial.print("Temperature = ");
      Serial.println(temperature);
      Serial.print("Humidity = ");
      Serial.println(humidity);
    }
#endif
  }

  if (error == ERROR_NONE)
  {
    checkSCD4xError(scd4x.stopPeriodicMeasurement());
  }

  if ((error == ERROR_NONE) && (co2 == 0))
  {
    error = ERROR_CO2_SENSOR << 16;
    snprintf(message, MESSAGE_SIZE, "Invalid sample detected");
  }

  // turn off i2c power
  digitalWrite(I2C_POWER, LOW);

#ifdef DEBUG
  if (error != ERROR_NONE)
  {
    Serial.print("Error = ");
    Serial.println(error, HEX);
    Serial.print("Message = ");
    Serial.println(message);
  }
  Serial.println();
#else
  // add co2 to history regardless of error in order to properly track time
  co2HistoryAdd(error == ERROR_NONE ? co2 : 0); // 0 = gap (ignored by the maxima and the graph)

  // values that appear on screen, computed up front so the refresh decision can compare them
  const float dispTemp = (tempUnits == 'C') ? temperature : (temperature / 5.f * 9.f + 32.f);
  uint16_t co2DayMax = 0;
  uint16_t co2WeekMax = 0;
  computeCo2Max(co2DayMax, co2WeekMax);
  const int16_t battPx = static_cast<int16_t>(batt / 100.0f * static_cast<float>(BATT_WIDTH));
  const bool battWarn = batt < BATT_WARN_LIMIT;

  // track when CO2 last moved by CO2_DELTA or more
  if (error == ERROR_NONE && (co2ChangeTime == 0 || !timerWake || changedBy(co2, co2ChangeRef, CO2_DELTA)))
  {
    co2ChangeRef = co2;
    co2ChangeTime = static_cast<uint32_t>(time(nullptr));
  }

  // red at CO2_LIMIT and above; once red, stay red until CO2 drops below CO2_CLEAR
  if (error == ERROR_NONE)
  {
    co2High = (co2 >= CO2_LIMIT) || (co2High && co2 >= CO2_CLEAR);
  }

  // only redraw when something on screen changed meaningfully (each refresh flickers for ~15 s)
  RefreshReason reason = shouldRefresh(timerWake, tempUnits, dispTemp, humidity, co2, pressure,
                                             co2DayMax, co2WeekMax, battPx, battWarn, co2High);

  // quiet hours: hold any timer-driven refresh, and mark the screen stale so the first wake
  // after quiet hours redraws everything. A reset or power-on still draws immediately.
  const bool quiet = timerWake && (reason != REFRESH_SKIP) && inQuietHours();
  if (quiet)
  {
    screenStale = true;
    reason = REFRESH_SKIP;
  }

#ifdef LOG_REFRESH
  Serial.printf("v%u.%u.%u timerWake=%d ready=%lums err=%08X co2 %u->%u t %.1f->%.1f rh %.1f->%.1f p %u->%u "
                "day %u->%u week %u->%u batt %.0f%% px %d->%d wakes=%u%s -> %s\n",
                VERSION_MAJOR, VERSION_MINOR, VERSION_PATCH, timerWake, readyMs, error,
                lastCo2, co2, lastDispTemp, dispTemp, lastHumidity, humidity, lastPressure, pressure,
                lastDayMax, co2DayMax, lastWeekMax, co2WeekMax, batt, lastBattPx, battPx, wakesSinceDraw,
                quiet ? " (quiet hours)" : "", REFRESH_REASON_NAMES[reason]);
  Serial.flush();
#endif

  if (reason != REFRESH_SKIP)
  {
    // setup display
    display.begin(THINKINK_TRICOLOR);

    // enum | orientation | USB
    // -----|-------------|-------
    //   0  | landscape   | right
    //   1  | portrait    | top
    //   2  | landscape   | left
    //   3  | portrait    | bottom
    display.setRotation(2);

    display.clearBuffer();

    const int16_t headerY = 0;
    const int16_t bodyY = (display.height() - BODY_SIZE * CHAR_HEIGHT) / 2;
    const int16_t maxValueY = display.height() / 2 - MAXVAL_SIZE * CHAR_HEIGHT;
    const int16_t maxLabelY = display.height() / 2;
    const int16_t footerY = display.height() - 1 - FOOTER_SIZE * CHAR_HEIGHT;
    if (error == ERROR_NONE)
    {
      printfAligned(HEADER_SIZE, ALIGN_LEFT, headerY, EPD_BLACK, "%5.1f%c%c", dispTemp, 0xF7, tempUnits);
      printfAligned(HEADER_SIZE, ALIGN_RIGHT, headerY, EPD_BLACK, "%5.1f%%", humidity);

      uint16_t co2Color = co2High ? EPD_RED : EPD_BLACK;
      printfAligned(BODY_SIZE, ALIGN_CENTER, bodyY, co2Color, "%u", co2);

      char formattedCo2Str[CO2_VAL_STRING_LEN];
      formatCo2(co2, co2DayMax, formattedCo2Str);
      co2Color = co2DayMax >= CO2_LIMIT ? EPD_RED : EPD_BLACK;
      printfAligned(MAXVAL_SIZE, ALIGN_LEFT, maxValueY, co2Color, "%s", formattedCo2Str);

      if (co2DayMax == co2WeekMax)
      {
        // day and week maxima are the same (e.g. less than a day of history): show it once
        printfAligned(MAXLBL_SIZE, ALIGN_LEFT, maxLabelY, EPD_BLACK, "%s", "max");
      }
      else
      {
        formatCo2(co2, co2WeekMax, formattedCo2Str);
        co2Color = co2WeekMax >= CO2_LIMIT ? EPD_RED : EPD_BLACK;
        printfAligned(MAXVAL_SIZE, ALIGN_RIGHT, maxValueY, co2Color, "%s", formattedCo2Str);

        printfAligned(MAXLBL_SIZE, ALIGN_LEFT, maxLabelY, EPD_BLACK, "%s", "max/");
        printfAligned(MAXLBL_SIZE, ALIGN_LEFT, maxLabelY + MAXLBL_SIZE * CHAR_HEIGHT, EPD_BLACK, "%s", "day");
        printfAligned(MAXLBL_SIZE, ALIGN_RIGHT, maxLabelY, EPD_BLACK, "%s", "max/");
        printfAligned(MAXLBL_SIZE, ALIGN_RIGHT, maxLabelY + MAXLBL_SIZE * CHAR_HEIGHT, EPD_BLACK, "%s", "week");
      }

      // status lines (times only once the clock has been set over Wi-Fi):
      //   "CO2 changed 8:12 AM"           when CO2 last moved by CO2_DELTA or more
      //   "Home              as of 8:21 AM"  location (from the Wi-Fi it last joined) and draw time
      const int16_t statusY = bodyY + BODY_SIZE * CHAR_HEIGHT + 2;
      char clock[12];
      const time_t changed = aioFixTime(co2ChangeTime);
      if (changed != 0)
      {
        printfAligned(STATUS_SIZE, ALIGN_CENTER, statusY, EPD_BLACK, "CO2 changed %s",
                      formatClock(changed, clock, sizeof(clock)));
      }
      const int16_t status2Y = statusY + STATUS_SIZE * CHAR_HEIGHT + 1;
      const char *place = aioWifiLabel();
      if (place != nullptr)
      {
        printfAligned(STATUS_SIZE, ALIGN_LEFT, status2Y, EPD_BLACK, "%s", place);
      }
      const time_t now = aioFixTime(time(nullptr));
      if (now != 0)
      {
        printfAligned(STATUS_SIZE, ALIGN_RIGHT, status2Y, EPD_BLACK, "as of %s", formatClock(now, clock, sizeof(clock)));
      }

      // footer: battery | 24-hour CO2 graph | pressure
      const uint16_t battColor = battWarn ? EPD_RED : EPD_BLACK;
      const int16_t x0 = FOOTER_SIZE * CHAR_WIDTH / 2;
      const int16_t y0 = footerY;
      const int16_t w = BATT_WIDTH;
      const int16_t h = FOOTER_SIZE * CHAR_HEIGHT;
      const int16_t x1 = x0 + w;
      display.fillRect(x0, y0, battPx, h, battColor);
      display.drawRect(x0, y0, w, h, battColor);
      display.fillRect(x1, y0 + h / 4, FOOTER_SIZE * CHAR_WIDTH / 4, h / 2, battColor);

      char pressureStr[16];
      snprintf(pressureStr, sizeof(pressureStr), "%u hPa", pressure);
      printfAligned(FOOTER_SIZE, ALIGN_RIGHT, footerY, EPD_BLACK, "%s", pressureStr);

      const int16_t sparkX = x1 + FOOTER_SIZE * CHAR_WIDTH / 4 + 6;
      const int16_t sparkRight = display.width() - 1 - strlen(pressureStr) * FOOTER_SIZE * CHAR_WIDTH - 6;
      drawSparkline(sparkX, y0 + h - 1, sparkRight - sparkX, SPARK_HEIGHT);
    }
    else
    {
      printfAligned(ERROR_SIZE, ALIGN_LEFT, 0, EPD_BLACK, "%012llX", ESP.getEfuseMac());
      printfAligned(ERROR_SIZE, ALIGN_RIGHT, 0, EPD_BLACK, "v%u.%u.%u", VERSION_MAJOR, VERSION_MINOR, VERSION_PATCH);
      printfAligned(ERROR_SIZE, ALIGN_LEFT, ERROR_SIZE * CHAR_HEIGHT, EPD_RED, "Error: %08X", error);
      printfAligned(ERROR_SIZE, ALIGN_LEFT, ERROR_SIZE * CHAR_HEIGHT * 2, EPD_RED, message);
    }

    display.display(true);

    if (error == ERROR_NONE)
    {
      // remember what is now on screen
      lastCo2 = co2;
      lastDayMax = co2DayMax;
      lastWeekMax = co2WeekMax;
      lastPressure = pressure;
      lastDispTemp = dispTemp;
      lastHumidity = humidity;
      lastTempUnits = tempUnits;
      lastBattPx = battPx;
      lastBattWarn = battWarn;
      lastCo2High = co2High;
      lastDrawMagic = DRAW_STATE_MAGIC;
      errorScreenShown = false;
    }
    else
    {
      // error screen replaced the readings, so the next good reading must redraw
      lastDrawMagic = 0;
      errorScreenShown = true;
    }
    screenStale = false;
    wakesSinceDraw = 0;
  }
  else if (wakesSinceDraw < UINT8_MAX)
  {
    wakesSinceDraw++;
  }

  // store previous error
  errorPrev = error;

  // queue good readings for Adafruit IO and upload them in batches (no-op without secrets.h)
  if (error == ERROR_NONE)
  {
    aioRecord(co2, dispTemp, humidity, pressure, batt);
  }
  // don't power up Wi-Fi on an almost empty battery; readings stay buffered until it's charged
  const char *aioStatus = ((error >> 16) == ERROR_LOW_BATT) ? "aio: skipped, battery low" : aioSync();
#ifdef LOG_REFRESH
  Serial.println(aioStatus);
  Serial.flush();
#else
  (void)aioStatus;
#endif

  // keep the wake cycle at DISPLAY_WAIT seconds regardless of how long this wake took
  const uint32_t awakeS = millis() / 1000;
  const uint32_t sleepS = (awakeS + MIN_DEEP_SLEEP_S < DISPLAY_WAIT) ? (DISPLAY_WAIT - awakeS) : MIN_DEEP_SLEEP_S;
  esp_sleep_enable_timer_wakeup(sleepS * 1000000ull);
  esp_deep_sleep_start();
#endif
}

void loop()
{
  // shouldn't reach here during normal operation
  delay(10);
}
