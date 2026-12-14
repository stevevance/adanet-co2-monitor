// Read-only SCD4x probe for the Adanet board: times how long the sensor takes
// to produce measurements, then runs the sensor's built-in self test.
// Writes nothing persistent to the sensor (no persistSettings / FRC / reset).
#include <Wire.h>
#include <SensirionI2cScd4x.h>

static SensirionI2cScd4x scd4x;
static char msg[128];

static bool check(const char *what, int16_t err)
{
  if (err)
  {
    errorToString(err, msg, sizeof msg);
    Serial.printf("[%7lu ms] %s FAILED: 0x%04X %s\n", millis(), what, err, msg);
    return false;
  }
  return true;
}

void setup()
{
  digitalWrite(I2C_POWER, HIGH);
  digitalWrite(NEOPIXEL_POWER, !NEOPIXEL_POWER_ON);
  Serial.begin(115200);
  delay(4000); // give the host time to open the port
  Serial.println("=== SCD4x probe start");

  Wire.begin();
  scd4x.begin(Wire, 0x62);
  delay(1000); // sensor power-up time is 1 s max

  // in case it was left measuring
  scd4x.stopPeriodicMeasurement();
  delay(500);

  uint64_t serial = 0;
  if (check("getSerialNumber", scd4x.getSerialNumber(serial)))
    Serial.printf("Serial: %012llX\n", serial);

  SCD4xSensorVariant variant;
  if (check("getSensorVariant", scd4x.getSensorVariant(variant)))
    Serial.printf("Variant raw: 0x%04X (0x0000=SCD40, 0x1000=SCD41)\n", (unsigned)variant);

  uint16_t asc = 0;
  if (check("getAutomaticSelfCalibrationEnabled", scd4x.getAutomaticSelfCalibrationEnabled(asc)))
    Serial.printf("Auto self-calibration: %u\n", asc);

  for (int round = 1; round <= 2; round++)
  {
    Serial.printf("\n--- Round %d: periodic measurement, polling data-ready every 250 ms\n", round);
    if (!check("startPeriodicMeasurement", scd4x.startPeriodicMeasurement()))
      continue;
    const unsigned long t0 = millis();
    int got = 0;
    while (millis() - t0 < 40000 && got < 4)
    {
      delay(250);
      bool ready = false;
      if (!check("getDataReadyStatus", scd4x.getDataReadyStatus(ready)))
        continue;
      if (ready)
      {
        uint16_t co2 = 0;
        float t = 0, rh = 0;
        if (check("readMeasurement", scd4x.readMeasurement(co2, t, rh)))
          Serial.printf("[+%5lu ms] READY  CO2=%u ppm  T=%.2f C  RH=%.1f%%\n", millis() - t0, co2, t, rh);
        got++;
      }
    }
    if (got == 0)
      Serial.println("No measurement became ready within 40 s");
    check("stopPeriodicMeasurement", scd4x.stopPeriodicMeasurement());
    delay(500);
    // Also try the exact read the firmware does: read at 5 s without checking ready
    if (round == 1)
    {
      Serial.println("\n--- Firmware-style read: start, wait exactly 5 s, read");
      check("startPeriodicMeasurement", scd4x.startPeriodicMeasurement());
      delay(5000);
      uint16_t co2 = 0;
      float t = 0, rh = 0;
      if (check("readMeasurement@5s", scd4x.readMeasurement(co2, t, rh)))
        Serial.printf("@5s CO2=%u ppm T=%.2f C RH=%.1f%%\n", co2, t, rh);
      delay(1500);
      if (check("readMeasurement@6.5s", scd4x.readMeasurement(co2, t, rh)))
        Serial.printf("@6.5s CO2=%u ppm T=%.2f C RH=%.1f%%\n", co2, t, rh);
      check("stopPeriodicMeasurement", scd4x.stopPeriodicMeasurement());
      delay(500);
    }
  }

  Serial.println("\n--- Self test (takes ~10 s)");
  uint16_t status = 0xFFFF;
  if (check("performSelfTest", scd4x.performSelfTest(status)))
    Serial.printf("Self test status: 0x%04X (%s)\n", status, status == 0 ? "PASS" : "MALFUNCTION");

  Serial.println("=== SCD4x probe done");
}

void loop()
{
  delay(1000);
}
