// Adafruit IO sync for the Adanet CO2 monitor.
//
// Readings are buffered in RTC memory (survives deep sleep) and uploaded in
// batches over Wi-Fi + HTTPS every AIO_UPLOAD_EVERY_WAKES wakes, so the radio
// is only on for a few seconds every ~15 minutes instead of every wake.
//
// Enabled only when secrets.h exists (copy secrets.example.h -> secrets.h).
#pragma once

#include <stdint.h>
#include <time.h>

#if __has_include("secrets.h")
#include "secrets.h"
#define AIO_ENABLED 1
#else
#define AIO_ENABLED 0
#endif

// Record one reading. temperature is in the units shown on screen ('C' or 'F').
// Known limitation: the Adafruit IO "temperature" feed doesn't record its units. If the display
// units are ever changed (by re-running adanet-init), the feed will mix °C and °F values, and
// readings still waiting in the buffer will upload in the old units. This unit is set to °F and
// isn't expected to change; to fix it properly, always upload Celsius and convert only for display.
void aioRecord(uint16_t co2, float temperature, float humidity, uint16_t pressure, float batt);

// Upload buffered readings if due. Call once per wake, right before deep sleep.
// Returns a short human-readable status for logging.
const char *aioSync();

// Number of readings waiting to be uploaded.
uint16_t aioPending();

// Short on-screen label (WIFI_LABELS in secrets.h) for the Wi-Fi network that last connected,
// or nullptr if there is none yet or no labels are defined.
const char *aioWifiLabel();

// Local time zone for on-screen times (POSIX TZ string). US Central with daylight saving.
#define LOCAL_TIMEZONE "CST6CDT,M3.2.0,M11.1.0"

// Convert a time() value recorded on this wake or earlier into real wall-clock time.
// Returns 0 if the clock hasn't been set from the internet yet (no upload has happened).
time_t aioFixTime(time_t t);
