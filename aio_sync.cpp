#include "aio_sync.h"

#include <Arduino.h>

#if AIO_ENABLED
#include <WiFi.h>
#include <esp_crt_bundle.h>
#include <esp_sntp.h>
#include <esp_http_client.h>
#include <sys/time.h>
#endif

// ---- configuration ---------------------------------------------------------

static constexpr uint8_t AIO_UPLOAD_EVERY_WAKES = 5;   // ~15 min at one wake per 3 min
static constexpr uint16_t AIO_BUFFER_SIZE = 240;       // ~12 h of readings if Wi-Fi is down
static constexpr uint8_t AIO_MAX_RECORDS_PER_FEED = 5; // 5 records x 5 feeds = 25 points/upload,
                                                       // under the free tier's 30 points/min
static constexpr uint32_t WIFI_TIMEOUT_MS = 10000;
static constexpr uint32_t NTP_TIMEOUT_MS = 5000;
static constexpr time_t VALID_TIME = 1700000000;       // anything earlier means the clock was never set
static constexpr const char *AIO_GROUP = "adanet";

enum Feed : uint8_t
{
  FEED_CO2,
  FEED_TEMPERATURE,
  FEED_HUMIDITY,
  FEED_PRESSURE,
  FEED_BATTERY,
  NUM_FEEDS
};
static const char *const FEED_KEYS[NUM_FEEDS] = {"co2", "temperature", "humidity", "pressure", "battery"};
static constexpr uint8_t ALL_FEEDS_SENT = (1 << NUM_FEEDS) - 1;

// ---- state kept across deep sleep -----------------------------------------

struct Record
{
  uint32_t time;     // seconds since epoch, or since boot if the clock wasn't set yet
  uint16_t co2;      // ppm
  int16_t temp10;    // tenths of a degree, in display units
  uint16_t rh10;     // tenths of a percent
  uint16_t pressure; // hPa
  uint8_t batt;      // percent
  uint8_t sentMask;  // bit per feed already uploaded
};

RTC_DATA_ATTR static Record buffer[AIO_BUFFER_SIZE];
RTC_DATA_ATTR static uint16_t bufHead = 0;  // index of the oldest record
RTC_DATA_ATTR static uint16_t bufCount = 0;
RTC_DATA_ATTR static uint8_t wakesSinceUpload = 0;
RTC_DATA_ATTR static bool lastUploadOk = true;
RTC_DATA_ATTR static int64_t bootClockShift = 0; // how far the clock jumped at its first NTP sync since boot

time_t aioFixTime(const time_t t)
{
  if (t >= VALID_TIME)
    return t;
  if (bootClockShift != 0 && t + bootClockShift >= VALID_TIME)
    return t + bootClockShift; // taken before the first sync: convert seconds-since-boot to real time
  return 0;
}

static char status[96];

static Record &recordAt(const uint16_t i) { return buffer[(bufHead + i) % AIO_BUFFER_SIZE]; }

static void dropOldest()
{
  bufHead = (bufHead + 1) % AIO_BUFFER_SIZE;
  bufCount--;
}

uint16_t aioPending() { return bufCount; }

void aioRecord(const uint16_t co2, const float temperature, const float humidity, const uint16_t pressure,
               const float batt)
{
#if AIO_ENABLED
  if (bufCount == AIO_BUFFER_SIZE)
    dropOldest(); // full: lose the oldest rather than the newest

  Record &r = buffer[(bufHead + bufCount) % AIO_BUFFER_SIZE];
  r.time = static_cast<uint32_t>(time(nullptr)); // keeps running through deep sleep
  r.co2 = co2;
  r.temp10 = static_cast<int16_t>(lroundf(temperature * 10.0f));
  r.rh10 = static_cast<uint16_t>(lroundf(humidity * 10.0f));
  r.pressure = pressure;
  r.batt = static_cast<uint8_t>(constrain(lroundf(batt), 0L, 100L));
  r.sentMask = 0;
  bufCount++;
#endif
}

#if AIO_ENABLED

static void formatValue(const Record &r, const Feed feed, char *out, const size_t size)
{
  switch (feed)
  {
  case FEED_CO2:
    snprintf(out, size, "%u", r.co2);
    break;
  case FEED_TEMPERATURE:
    snprintf(out, size, "%.1f", r.temp10 / 10.0f);
    break;
  case FEED_HUMIDITY:
    snprintf(out, size, "%.1f", r.rh10 / 10.0f);
    break;
  case FEED_PRESSURE:
    snprintf(out, size, "%u", r.pressure);
    break;
  default:
    snprintf(out, size, "%u", r.batt);
    break;
  }
}

struct WifiNetwork
{
  const char *ssid;
  const char *password;
};
static const WifiNetwork WIFI_LIST[] = WIFI_NETWORKS;
static constexpr int8_t NUM_WIFI = sizeof(WIFI_LIST) / sizeof(WIFI_LIST[0]);

RTC_DATA_ATTR static int8_t lastGoodWifi = -1; // index into WIFI_LIST that last connected

const char *aioWifiLabel()
{
#ifdef WIFI_LABELS
  static const char *const labels[] = WIFI_LABELS;
  constexpr int8_t numLabels = sizeof(labels) / sizeof(labels[0]);
  if (lastGoodWifi >= 0 && lastGoodWifi < numLabels && labels[lastGoodWifi][0] != '\0')
    return labels[lastGoodWifi];
#endif
  return nullptr;
}

static bool tryWifi(const int8_t i)
{
  WiFi.begin(WIFI_LIST[i].ssid, WIFI_LIST[i].password);
  const uint32_t start = millis();
  while (WiFi.status() != WL_CONNECTED)
  {
    if (millis() - start > WIFI_TIMEOUT_MS)
    {
      WiFi.disconnect();
      return false;
    }
    delay(50);
  }
  lastGoodWifi = i;
  return true;
}

// Fast path: retry the network that worked last time, without scanning. Otherwise scan
// once and join the first network, in WIFI_NETWORKS order, that is in range.
static bool connectWifi()
{
  WiFi.mode(WIFI_STA);
  const int8_t previous = lastGoodWifi;
  if (previous >= 0 && previous < NUM_WIFI && tryWifi(previous))
    return true;

  bool visible[NUM_WIFI] = {};
  const int16_t found = WiFi.scanNetworks();
  for (int16_t n = 0; n < found; n++)
    for (int8_t i = 0; i < NUM_WIFI; i++)
      if (WiFi.SSID(n) == WIFI_LIST[i].ssid)
        visible[i] = true;
  WiFi.scanDelete();

  for (int8_t i = 0; i < NUM_WIFI; i++)
    if (visible[i] && i != previous && tryWifi(i))
      return true;
  return false;
}

static void wifiOff()
{
  WiFi.disconnect(true);
  WiFi.mode(WIFI_OFF);
}

// Set the clock from NTP. Records taken before the clock was ever set carry
// seconds-since-boot, so shift them by however far the clock jumped.
static bool syncClock()
{
  const time_t before = time(nullptr);
  sntp_set_sync_status(SNTP_SYNC_STATUS_RESET);
  configTzTime(LOCAL_TIMEZONE, "pool.ntp.org", "time.nist.gov");
  const uint32_t start = millis();
  // wait for an actual NTP reply, even if the clock already looks valid, so that the drift
  // of the deep-sleep clock gets corrected on every upload
  while (sntp_get_sync_status() != SNTP_SYNC_STATUS_COMPLETED || time(nullptr) < VALID_TIME)
  {
    if (millis() - start > NTP_TIMEOUT_MS)
      return false;
    delay(50);
  }
  if (before < VALID_TIME)
  {
    const int64_t shift = static_cast<int64_t>(time(nullptr)) - static_cast<int64_t>(before) -
                          static_cast<int64_t>((millis() - start) / 1000);
    for (uint16_t i = 0; i < bufCount; i++)
    {
      Record &r = recordAt(i);
      if (r.time < VALID_TIME)
        r.time = static_cast<uint32_t>(r.time + shift);
    }
    bootClockShift = shift;
  }
  return true;
}

// POST up to AIO_MAX_RECORDS_PER_FEED unsent records for one feed as a batch.
// Returns the HTTP status (or -1 on a network error); sets *sent to how many went.
static int uploadFeed(esp_http_client_handle_t client, const Feed feed, uint8_t *sent)
{
  static char body[1024];
  static char url[160];
  uint16_t idx[AIO_MAX_RECORDS_PER_FEED];
  uint8_t n = 0;

  size_t len = snprintf(body, sizeof(body), "{\"data\":[");
  for (uint16_t i = 0; i < bufCount && n < AIO_MAX_RECORDS_PER_FEED; i++)
  {
    const Record &r = recordAt(i);
    if (r.sentMask & (1 << feed))
      continue;
    char value[16];
    char when[24];
    const time_t t = r.time;
    struct tm tmUtc;
    gmtime_r(&t, &tmUtc);
    strftime(when, sizeof(when), "%Y-%m-%dT%H:%M:%SZ", &tmUtc);
    formatValue(r, feed, value, sizeof(value));
    len += snprintf(body + len, sizeof(body) - len, "%s{\"value\":\"%s\",\"created_at\":\"%s\"}", n ? "," : "",
                    value, when);
    idx[n++] = i;
  }
  snprintf(body + len, sizeof(body) - len, "]}");
  *sent = 0;
  if (n == 0)
    return 200;

  snprintf(url, sizeof(url), "https://io.adafruit.com/api/v2/%s/feeds/%s.%s/data/batch", AIO_USERNAME, AIO_GROUP,
           FEED_KEYS[feed]);
  esp_http_client_set_url(client, url);
  esp_http_client_set_post_field(client, body, strlen(body));
  if (esp_http_client_perform(client) != ESP_OK)
    return -1;

  const int code = esp_http_client_get_status_code(client);
  if (code >= 200 && code < 300)
  {
    for (uint8_t k = 0; k < n; k++)
      recordAt(idx[k]).sentMask |= (1 << feed);
    *sent = n;
  }
  return code;
}

const char *aioSync()
{
  if (bufCount == 0)
    return "aio: nothing to send";

  // upload on schedule; after a successful upload that left a backlog, keep going every wake
  // (each upload stays under the per-minute rate limit and wakes are ~3 min apart).
  // After a failure (e.g. out of Wi-Fi range), wait for the normal schedule to save battery.
  if (++wakesSinceUpload < AIO_UPLOAD_EVERY_WAKES && !(lastUploadOk && bufCount >= AIO_MAX_RECORDS_PER_FEED))
  {
    snprintf(status, sizeof(status), "aio: %u pending, next upload in %u wakes", bufCount,
             AIO_UPLOAD_EVERY_WAKES - wakesSinceUpload);
    return status;
  }

  const uint32_t start = millis();
  if (!connectWifi())
  {
    wifiOff();
    lastUploadOk = false;
    wakesSinceUpload = 0;
    snprintf(status, sizeof(status), "aio: wifi failed, %u pending", bufCount);
    return status;
  }
  if (!syncClock() && time(nullptr) < VALID_TIME)
  {
    wifiOff();
    lastUploadOk = false;
    wakesSinceUpload = 0;
    snprintf(status, sizeof(status), "aio: no NTP time, %u pending", bufCount);
    return status;
  }

  esp_http_client_config_t cfg = {};
  cfg.url = "https://io.adafruit.com/api/v2/";
  cfg.method = HTTP_METHOD_POST;
  cfg.crt_bundle_attach = esp_crt_bundle_attach; // verify the server against built-in root CAs
  cfg.timeout_ms = 10000;
  cfg.keep_alive_enable = true;
  esp_http_client_handle_t client = esp_http_client_init(&cfg);
  if (client == nullptr)
  {
    wifiOff();
    lastUploadOk = false;
    wakesSinceUpload = 0;
    snprintf(status, sizeof(status), "aio: http client init failed, %u pending", bufCount);
    return status;
  }
  esp_http_client_set_header(client, "Content-Type", "application/json");
  esp_http_client_set_header(client, "X-AIO-Key", AIO_KEY);

  int lastCode = 200;
  uint16_t total = 0;
  for (uint8_t f = 0; f < NUM_FEEDS; f++)
  {
    uint8_t sent = 0;
    lastCode = uploadFeed(client, static_cast<Feed>(f), &sent);
    total += sent;
    if (lastCode < 200 || lastCode >= 300)
      break; // 429 = rate limited, 401 = bad key, -1 = network: retry next wake
  }
  esp_http_client_cleanup(client);
  wifiOff();

  // drop records every feed has received
  while (bufCount > 0 && recordAt(0).sentMask == ALL_FEEDS_SENT)
    dropOldest();
  lastUploadOk = (lastCode >= 200 && lastCode < 300);
  wakesSinceUpload = 0;

  snprintf(status, sizeof(status), "aio: wifi \"%s\", http %d, %u points sent in %lu ms, %u pending",
           WIFI_LIST[lastGoodWifi].ssid, lastCode, total, static_cast<unsigned long>(millis() - start), bufCount);
  return status;
}

#else

const char *aioSync() { return "aio: disabled (no secrets.h)"; }
const char *aioWifiLabel() { return nullptr; }

#endif
