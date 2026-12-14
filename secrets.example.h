// Copy this file to secrets.h (which is git-ignored) and fill in your values.
// Without secrets.h the firmware builds and runs with Adafruit IO sync turned off.
#pragma once

// Wi-Fi networks in order of preference (2.4 GHz only; the ESP32 can't join 5 GHz).
// The device first retries whichever network worked last time. If that one isn't
// available, it scans and joins the first network in this list that it can see.
// Add or remove lines as needed; keep the comma after each } except the last.
#define WIFI_NETWORKS                            \
  {                                              \
    {"first-wifi-name", "first-wifi-password"},  \
    {"second-wifi-name", "second-wifi-password"} \
  }

// Optional short name shown on screen for each network above, in the same order, so you can
// tell at a glance which apartment the monitor is in. Use "" to show nothing for a network.
#define WIFI_LABELS {"Home", "Other apt"}

#define AIO_USERNAME "your-adafruit-io-username"
#define AIO_KEY "your-adafruit-io-key" // io.adafruit.com -> the yellow key icon
