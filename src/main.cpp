#define LGFX_AUTODETECT

#include <LovyanGFX.hpp>
#include <NTPClient.h>
#include <PubSubClient.h>
#include <RTC_SAMD51.h>
#include <WiFiUdp.h>
#include <rpcWiFi.h>
#include <Seeed_Arduino_FS.h>
#include <Seeed_SFUD.h>

LGFX tft;
RTC_SAMD51 rtc;
WiFiUDP ntpUDP;
NTPClient timeClient(ntpUDP);

// Presets for feeding schedules
enum FeedingPreset {
  PRESET_TWICE_DAILY,     // 12 hours
  PRESET_DAILY,           // 24 hours
  PRESET_EVERY_OTHER_DAY, // 48 hours
  PRESET_TWICE_WEEKLY,    // 84 hours (3.5 days)
  PRESET_WEEKLY,          // 168 hours (7 days)
  PRESET_CUSTOM,          // User-defined
  PRESET_COUNT            // Total number of presets
};

// ===== WiFi and MQTT Configuration =====
// Edit these values for your network
#ifndef ENABLE_MQTT
#define ENABLE_MQTT true
#endif

#ifndef TIMEZONE_HOURS
#define TIMEZONE_HOURS 0 // Default to UTC
#endif

#ifndef DEVICE_NAME
#define DEVICE_NAME "fishfeeder"
#endif

const bool ENABLE_MQTT_CONST = ENABLE_MQTT;
const char *DEVICE_NAME_CONST = DEVICE_NAME;

// Default preset schedule. Options:
// PRESET_TWICE_DAILY, PRESET_DAILY, PRESET_EVERY_OTHER_DAY,
// PRESET_TWICE_WEEKLY, PRESET_WEEKLY, PRESET_CUSTOM
const FeedingPreset DEFAULT_FEEDING_PRESET = PRESET_TWICE_DAILY;

// Default number of days to use *only* if PRESET_CUSTOM is the default
// schedule.
const unsigned long DEFAULT_CUSTOM_DAYS = 7;

#ifndef WIFI_SSID
#define WIFI_SSID ""
#endif

#ifndef WIFI_PASSWORD
#define WIFI_PASSWORD ""
#endif

#ifndef MQTT_BROKER
#define MQTT_BROKER "mqtt.lan"
#endif

#ifndef MQTT_PORT
#define MQTT_PORT 1883
#endif

#ifndef MQTT_USER
#define MQTT_USER ""
#endif

#ifndef MQTT_PASSWORD
#define MQTT_PASSWORD ""
#endif

const char *WIFI_SSID_CONST = WIFI_SSID;
const char *WIFI_PASSWORD_CONST = WIFI_PASSWORD;
const char *MQTT_BROKER_CONST = MQTT_BROKER;
const int MQTT_PORT_CONST = MQTT_PORT;
const char *MQTT_USER_CONST = MQTT_USER;
const char *MQTT_PASSWORD_CONST = MQTT_PASSWORD;

// MQTT Topics - Dynamically generated in setup()
String mqtt_topic_elapsed;
String mqtt_topic_threshold;
String mqtt_topic_feeding_time;
String mqtt_topic_set_threshold;
String mqtt_topic_preset_state;
String mqtt_topic_set_preset;
String mqtt_topic_diagnostics;
String mqtt_topic_next_feeding;

// ===== Flash persistence =====
static const uint32_t CONFIG_MAGIC = 0xFEED1234UL;

// Packed to exactly 16 bytes — static_assert below enforces this.
// __attribute__((packed)) prevents the 3-byte gap the compiler would insert
// after the uint8_t preset field to align the following uint32_t.
struct __attribute__((packed)) Config {
  uint32_t magic;
  uint8_t  preset;       // FeedingPreset enum value
  uint32_t customDays;   // uint32_t, not unsigned long, for stable sizing
  uint16_t lastFedYear;
  uint8_t  lastFedMonth;
  uint8_t  lastFedDay;
  uint8_t  lastFedHour;
  uint8_t  lastFedMin;
  uint8_t  lastFedSec;
};
static_assert(sizeof(Config) == 16, "Config struct size changed");

bool sfudReady = false;

// Home Assistant MQTT Discovery topics
const char *HA_DISCOVERY_PREFIX = "homeassistant";
String ha_device_id;
String ha_device_name;

// WiFi and MQTT clients
WiFiClient wifiClient;
PubSubClient mqttClient(wifiClient);

unsigned long lastMqttPublish = 0;
const unsigned long MQTT_PUBLISH_INTERVAL = 10000; // 10 seconds

// WiFi connection state
enum WiFiState { WIFI_IDLE, WIFI_CONNECTING, WIFI_CONNECTED, WIFI_FAILED };
WiFiState wifiState = WIFI_IDLE;
unsigned long wifiConnectStart = 0;
const unsigned long WIFI_CONNECT_TIMEOUT = 15000; // 15 seconds total

// MQTT connection state
bool mqttConnected = false;
int mqttRetryCount = 0;
const int MAX_MQTT_RETRIES = 1; // Only try once, then wait for reset interval
unsigned long lastMqttAttempt = 0;
const unsigned long MQTT_RETRY_INTERVAL = 30000; // 30 seconds between retries
bool discoveryPublished = false; // Track if HA discovery has been published
// ===== End Configuration =====

// Constants
// Constants
// const unsigned long THRESHOLD_MS = 24 * 60 * 60 * 1000UL; // Removed fixed
// constant

// State
enum AppState { STATE_MAIN, STATE_MENU, STATE_STATUS };

// Schedule state variables - initialized in setup()
FeedingPreset currentPreset;
unsigned long thresholdHours;
unsigned long customThresholdDays;

AppState currentState = STATE_MAIN;

unsigned long lastFedTime = 0; // Keep for animations
DateTime lastFedDateTime;      // For scheduling
bool isRedState = false;
bool ntpSynced = false;
DateTime lastNtpSyncTime;

// Buttons
const int BTN_RESET = WIO_5S_PRESS;
const int BTN_MENU = WIO_KEY_C;
const int BTN_UP = WIO_5S_UP;
const int BTN_DOWN = WIO_5S_DOWN;
const int BTN_LEFT = WIO_5S_LEFT;
const int BTN_RIGHT = WIO_5S_RIGHT;
const int BTN_TEST = WIO_KEY_A;
const int BTN_STATUS = WIO_KEY_B;

bool isTestMode = false;

// ===== Helper Functions for Presets =====

// Returns the threshold in hours for a given preset
unsigned long getPresetHours(FeedingPreset preset) {
  switch (preset) {
  case PRESET_TWICE_DAILY:
    return 12;
  case PRESET_DAILY:
    return 24;
  case PRESET_EVERY_OTHER_DAY:
    return 48;
  case PRESET_TWICE_WEEKLY:
    return 84;
  case PRESET_WEEKLY:
    return 168;
  case PRESET_CUSTOM:
    return customThresholdDays * 24;
  default:
    return 168;
  }
}

// Returns a short name for the preset
const char *getPresetName(FeedingPreset preset) {
  switch (preset) {
  case PRESET_TWICE_DAILY:
    return "Twice Daily";
  case PRESET_DAILY:
    return "Daily";
  case PRESET_EVERY_OTHER_DAY:
    return "Every Other Day";
  case PRESET_TWICE_WEEKLY:
    return "Twice a Week";
  case PRESET_WEEKLY:
    return "Weekly";
  case PRESET_CUSTOM:
    return "Custom";
  default:
    return "Unknown";
  }
}

// Returns a display-friendly string for the preset's interval
String getPresetMenuString(FeedingPreset preset) {
  unsigned long hours = getPresetHours(preset);
  if (preset == PRESET_CUSTOM) {
    unsigned long days = thresholdHours / 24;
    unsigned long remainingHours = thresholdHours % 24;
    String customStr = "";

    if (days > 0) {
      customStr += String(days) + (days == 1 ? " Day" : " Days");
    }
    if (remainingHours > 0) {
      if (days > 0) {
        customStr += " and ";
      }
      customStr +=
          String(remainingHours) + (remainingHours == 1 ? " Hour" : " Hours");
    }

    // Handle edge case if customStr is still empty (e.g., thresholdHours was 0)
    // This should ideally not happen with current minimum threshold.
    if (customStr == "") {
      return "0 Hours";
    }
    return customStr;
  }

  if (hours < 48) {
    return String(hours) + " Hours";
  } else {
    // For 3.5 days, show a mixed value
    if (hours == 84) {
      return "3-4 Days";
    }
    return String(hours / 24) + " Days";
  }
}

void saveConfig(); // forward declaration (defined after setup helpers)

void syncRTC() {
  if (wifiState == WIFI_CONNECTED) {
    // Try to update NTP
    if (timeClient.update()) {
      unsigned long epoch = timeClient.getEpochTime();

      // Validate epoch: Must be after Jan 1, 2025 (approx 1735689600)
      // This prevents setting the clock to 1970 or other garbage values
      if (epoch > 1735689600) {
        rtc.adjust(DateTime(epoch));
        ntpSynced = true;
        lastNtpSyncTime = rtc.now();
        Serial.print("RTC synced with NTP. Epoch: ");
        Serial.println(epoch);

        // If lastFedDateTime is invalid (e.g. year 2000 from boot), update it
        // to now
        if (lastFedDateTime.year() < 2025) {
          lastFedDateTime = rtc.now();
          Serial.println("Updated invalid lastFedDateTime to current time");
          saveConfig();
        }
      } else {
        Serial.print("NTP received invalid epoch (too old): ");
        Serial.println(epoch);
      }
    } else {
      Serial.println("NTP update failed (no response)");
    }
  }
}

DateTime getNextFeedingTime() {
  DateTime now = rtc.now();
  DateTime nextFeed;

  // If RTC is not valid (e.g. year 2000), return a dummy far future or handle
  // it.
  if (now.year() < 2024) {
    // Not synced yet, fallback to relative
    return lastFedDateTime + TimeSpan(thresholdHours * 3600);
  }

  switch (currentPreset) {
  case PRESET_TWICE_DAILY: // 9:00 and 18:00
  {
    DateTime ref = lastFedDateTime;
    DateTime slot1(ref.year(), ref.month(), ref.day(), 9, 0, 0);
    DateTime slot2(ref.year(), ref.month(), ref.day(), 18, 0, 0);

    if (ref < slot1) {
      nextFeed = slot1;
    } else if (ref < slot2) {
      nextFeed = slot2;
    } else {
      DateTime tomorrow = ref + TimeSpan(1, 0, 0, 0);
      nextFeed =
          DateTime(tomorrow.year(), tomorrow.month(), tomorrow.day(), 9, 0, 0);
    }
  } break;

  case PRESET_DAILY: // 9:00
  {
    DateTime ref = lastFedDateTime;
    DateTime slot(ref.year(), ref.month(), ref.day(), 9, 0, 0);

    if (ref < slot) {
      nextFeed = slot;
    } else {
      DateTime tomorrow = ref + TimeSpan(1, 0, 0, 0);
      nextFeed =
          DateTime(tomorrow.year(), tomorrow.month(), tomorrow.day(), 9, 0, 0);
    }
  } break;

  case PRESET_EVERY_OTHER_DAY: // 9:00 every 2 days
    // We need a reference point. Let's say epoch day 0.
    // But simpler: if last fed was today, next is day+2.
    // If last fed was yesterday, next is tomorrow.
    // Actually, "Every Other Day" usually means 48h interval but aligned to
    // morning. Let's assume we want to feed at 9:00. If we fed today, next is
    // day+2 9:00.
    {
      DateTime today9am(now.year(), now.month(), now.day(), 9, 0, 0);
      // If we haven't fed today (lastFed < today9am) and it's past 9am, we are
      // late? Or just: Next feeding is LastFed + 48h, but snapped to 9am? Let's
      // use the user's "implied" logic: "feeding them during the day". Let's
      // stick to: Next feeding is at 9:00 on (LastFedDay + 2).
      DateTime lastDate = lastFedDateTime;
      DateTime nextDate = lastDate + TimeSpan(2, 0, 0, 0);
      nextFeed =
          DateTime(nextDate.year(), nextDate.month(), nextDate.day(), 9, 0, 0);

      // If that time is already passed (e.g. we forgot), it should be "Due".
      // If we reset just now, next is +2 days.
    }
    break;

  case PRESET_TWICE_WEEKLY: // Mon, Thu 9:00
    // Find next Mon or Thu strictly after lastFedDateTime
    {
      DateTime ref = lastFedDateTime;
      // Check up to 7 days ahead
      for (int i = 0; i <= 7; i++) {
        DateTime targetDate = ref + TimeSpan(i, 0, 0, 0);
        DateTime targetTime(targetDate.year(), targetDate.month(),
                            targetDate.day(), 9, 0, 0);

        // 1=Mon, 4=Thu
        uint8_t day = targetDate.dayOfTheWeek();
        if ((day == 1 || day == 4) && targetTime > ref) {
          nextFeed = targetTime;
          break;
        }
      }
    }
    break;

  case PRESET_WEEKLY: // Mon 9:00
  {
    DateTime ref = lastFedDateTime;
    // Check up to 7 days ahead
    for (int i = 0; i <= 7; i++) {
      DateTime targetDate = ref + TimeSpan(i, 0, 0, 0);
      DateTime targetTime(targetDate.year(), targetDate.month(),
                          targetDate.day(), 9, 0, 0);

      // 1=Mon
      if (targetDate.dayOfTheWeek() == 1 && targetTime > ref) {
        nextFeed = targetTime;
        break;
      }
    }
  } break;

  case PRESET_CUSTOM:
  default:
    nextFeed = lastFedDateTime + TimeSpan(thresholdHours * 3600);
    break;
  }
  return nextFeed;
}

// Forward declarations
void mqttCallback(char *topic, byte *payload, unsigned int length);
void connectMQTT();
void publishHomeAssistantDiscovery();
void saveConfig();

void drawFish(int x, int y, uint32_t baseColor) {
  // Black outline for body (slightly larger)
  tft.fillEllipse(x, y, 63, 33, TFT_BLACK);
  // Body - Red/Orange base for calico goldfish
  tft.fillEllipse(x, y, 60, 30, TFT_RED);

  // Black outline for tail
  tft.fillTriangle(x - 50, y, x - 80, y - 22, x - 80, y + 22, TFT_BLACK);
  // Tail
  tft.fillTriangle(x - 50, y, x - 80, y - 20, x - 80, y + 20, TFT_ORANGE);

  // Calico patches - White and black spots
  tft.fillCircle(x + 20, y - 5, 15, TFT_WHITE);
  tft.fillCircle(x - 10, y + 10, 12, TFT_WHITE);
  tft.fillCircle(x + 5, y - 15, 8, TFT_BLACK);
  tft.fillCircle(x - 25, y, 10, TFT_BLACK);
  tft.fillCircle(x - 60, y - 5, 8, TFT_ORANGE);

  // Eye - larger and more expressive
  tft.fillCircle(x + 35, y - 10, 6, TFT_WHITE);
  tft.fillCircle(x + 37, y - 10, 3, TFT_BLACK);

  // Open mouth (hungry!) - small circle to show "O" shape
  tft.fillCircle(x + 55, y + 5, 5, TFT_BLACK);
  tft.fillCircle(x + 55, y + 5, 3, isRedState ? TFT_RED : TFT_GREEN);
}

void drawBubbles(unsigned long elapsed) {
  // Use elapsed time to animate bubbles rising
  // Each bubble rises at different speeds
  int baseY = 105; // Fish mouth area
  int baseX = 230; // Further right to avoid fish mouth (x=160 + 70)

  // Calculate animation offset (wraps around every 3 seconds)
  int animOffset = (elapsed / 30) % 100;

  // Draw 3 bubbles of varying sizes at different heights
  // Bubble 1 - Small
  int y1 = baseY - animOffset;
  if (y1 > 0) {
    tft.fillCircle(baseX, y1, 3, TFT_CYAN);
    tft.drawCircle(baseX, y1, 3, TFT_BLUE);
  }

  // Bubble 2 - Medium (slower)
  int y2 = baseY - (animOffset * 2 / 3);
  if (y2 > 0 && y2 < 240) {
    tft.fillCircle(baseX + 10, y2, 5, TFT_CYAN);
    tft.drawCircle(baseX + 10, y2, 5, TFT_BLUE);
  }

  // Bubble 3 - Large (slowest)
  int y3 = baseY - (animOffset / 2);
  if (y3 > 0 && y3 < 240) {
    tft.fillCircle(baseX + 20, y3, 4, TFT_CYAN);
    tft.drawCircle(baseX + 20, y3, 4, TFT_BLUE);
  }
}

void drawFoodFlakes(unsigned long elapsed) {
  // Fish food flakes falling down when hungry
  int baseY = 10;  // Top of screen
  int baseX = 230; // Above fish area

  // Calculate animation offset (falling down, wraps around every 3 seconds)
  int animOffset = (elapsed / 30) % 100;

  // Draw 4 food flakes of varying sizes falling down
  // Flake 1 - Small brown flake
  int y1 = baseY + animOffset;
  if (y1 < 120) {
    tft.fillRect(baseX - 5, y1, 4, 3, TFT_BROWN);
    tft.drawRect(baseX - 5, y1, 4, 3, TFT_ORANGE);
  }

  // Flake 2 - Medium (slower)
  int y2 = baseY + (animOffset * 2 / 3);
  if (y2 < 120) {
    tft.fillRect(baseX + 10, y2, 5, 4, TFT_ORANGE);
    tft.drawRect(baseX + 10, y2, 5, 4, TFT_BROWN);
  }

  // Flake 3 - Small (fastest)
  int y3 = baseY + (animOffset * 4 / 3);
  if (y3 < 120) {
    tft.fillRect(baseX + 20, y3, 3, 3, TFT_BROWN);
  }

  // Flake 4 - Tiny
  int y4 = baseY + (animOffset / 2);
  if (y4 < 120) {
    tft.fillRect(baseX + 5, y4, 3, 2, TFT_ORANGE);
  }
}

void updateMainDisplay(unsigned long elapsed) {
  DateTime now = rtc.now();
  DateTime nextFeed = getNextFeedingTime();

  tft.setTextDatum(MC_DATUM);
  tft.setTextPadding(320);

  if (isRedState) {
    tft.setTextColor(TFT_WHITE, TFT_RED);
    tft.drawString("FEEDING DUE!", 160, 180, 4);

    // Show how long overdue
    // Check if now > nextFeed to avoid negative timespan issues if clock jumps
    // back
    if (now >= nextFeed) {
      TimeSpan overdue = now - nextFeed;
      String overdueStr =
          "Overdue: " + String(overdue.days() * 24 + overdue.hours()) + "h " +
          String(overdue.minutes()) + "m";
      tft.drawString(overdueStr, 160, 210, 2);
    } else {
      tft.drawString("Overdue", 160, 210, 2);
    }
  } else {
    tft.setTextColor(TFT_BLACK, TFT_GREEN);

    // Show next feeding time
    String timeStr = "Next: ";

    // Check if today, tomorrow, or later
    // Use simple day comparison (works within same month/year)
    // For correct date logic across months, we should compare dates.
    DateTime today(now.year(), now.month(), now.day(), 0, 0, 0);
    DateTime feedDay(nextFeed.year(), nextFeed.month(), nextFeed.day(), 0, 0,
                     0);

    TimeSpan diff = feedDay - today;
    int daysDiff = diff.days();

    if (daysDiff == 0) {
      timeStr += "Today ";
    } else if (daysDiff == 1) {
      timeStr += "Tmrw ";
    } else {
      const char *days[] = {"Sun", "Mon", "Tue", "Wed", "Thu", "Fri", "Sat"};
      timeStr += String(days[nextFeed.dayOfTheWeek()]) + " ";
    }

    char buf[10];
    sprintf(buf, "%02d:%02d", nextFeed.hour(), nextFeed.minute());
    timeStr += String(buf);

    tft.drawString(timeStr, 160, 180, 4);

    // Show time until
    if (nextFeed > now) {
      TimeSpan remaining = nextFeed - now;
      String remainStr = "in ";
      if (remaining.days() > 0)
        remainStr += String(remaining.days()) + "d ";
      remainStr +=
          String(remaining.hours()) + "h " + String(remaining.minutes()) + "m";
      tft.drawString(remainStr, 160, 210, 2);
    } else {
      tft.drawString("Soon...", 160, 210, 2);
    }
  }
  tft.setTextPadding(0);
}

void drawConnectionIcons() {
  // Disabled for now due to blue background artifact issue
  // TODO: Fix graphics library issue causing blue fill
  return;
}

void drawStatusScreenStatic() {
  tft.fillScreen(TFT_BLACK);

  // Title
  tft.setTextDatum(MC_DATUM);
  tft.setTextColor(TFT_WHITE, TFT_BLACK);
  tft.drawString("SYSTEM STATUS", 160, 10, 2);
  tft.drawFastHLine(0, 25, 320, TFT_DARKGREY);

  // Device Name
  tft.setTextDatum(ML_DATUM);
  tft.setTextColor(TFT_LIGHTGREY, TFT_BLACK);
  tft.drawString("Device:", 10, 40, 2);
  tft.setTextColor(TFT_WHITE, TFT_BLACK);
  tft.drawString(String(DEVICE_NAME_CONST), 80, 40, 2);

  tft.drawFastHLine(0, 55, 320, TFT_DARKGREY);

  // [NETWORK] Section
  tft.setTextColor(TFT_CYAN, TFT_BLACK);
  tft.drawString("[NETWORK]", 10, 70, 2);

  tft.setTextColor(TFT_LIGHTGREY, TFT_BLACK);
  tft.drawString("WiFi:", 10, 90, 2);
  tft.drawString("IP:", 10, 110, 2);

  tft.drawFastHLine(0, 125, 320, TFT_DARKGREY);

  // [MQTT] Section
  tft.setTextColor(TFT_CYAN, TFT_BLACK);
  tft.drawString("[MQTT]", 10, 140, 2);

  tft.setTextColor(TFT_LIGHTGREY, TFT_BLACK);
  tft.drawString("Broker:", 10, 160, 2);
  tft.drawString("Status:", 10, 180, 2);

  tft.drawFastHLine(0, 195, 320, TFT_DARKGREY);

  // [TIME] Section
  tft.setTextColor(TFT_CYAN, TFT_BLACK);
  tft.drawString("[TIME]", 10, 210, 2);

  // Exit instruction
  tft.setTextDatum(MC_DATUM);
  tft.setTextColor(TFT_DARKGREY, TFT_BLACK);
  tft.drawString("Press any key to exit", 160, 235, 1);
}

void drawStatusScreenDynamic() {
  tft.setTextDatum(ML_DATUM);

  // --- NETWORK ---
  // WiFi Status & Signal
  String wifiStatus = "";
  uint32_t wifiColor = TFT_RED;
  if (wifiState == WIFI_CONNECTED) {
    wifiStatus = String(WiFi.SSID()) + " (" + String(WiFi.RSSI()) + "dBm)";
    wifiColor = TFT_GREEN;
  } else if (wifiState == WIFI_CONNECTING) {
    wifiStatus = "Connecting...";
    wifiColor = TFT_YELLOW;
  } else {
    wifiStatus = "Disconnected";
  }
  tft.setTextColor(wifiColor, TFT_BLACK);
  tft.drawString(wifiStatus + "          ", 60, 90, 2);

  // IP Address
  tft.setTextColor(TFT_WHITE, TFT_BLACK);
  String ipStr = "---.---.---.---";
  if (wifiState == WIFI_CONNECTED) {
    ipStr = WiFi.localIP().toString();
  }
  tft.drawString(ipStr + "      ", 60, 110, 2);

  // --- MQTT ---
  // Broker Address
  tft.setTextColor(TFT_WHITE, TFT_BLACK);
  String brokerStr = "";
  if (ENABLE_MQTT_CONST) {
    brokerStr = String(MQTT_BROKER);
  } else {
    brokerStr = "                ";
  }
  tft.drawString(brokerStr + "   ", 80, 160, 2);

  // MQTT Status
  String mqttStatus = "";
  uint32_t mqttColor = TFT_RED;
  if (!ENABLE_MQTT_CONST) {
    mqttStatus = "Disabled";
    mqttColor = TFT_RED;
  } else if (mqttConnected) {
    mqttStatus = "Connected";
    mqttColor = TFT_GREEN;
  } else if (wifiState == WIFI_CONNECTED && !mqttConnected) {
    mqttStatus = "Connecting...";
    mqttColor = TFT_YELLOW;
  } else {
    mqttStatus = "Disconnected";
  }
  tft.setTextColor(mqttColor, TFT_BLACK);
  tft.drawString(mqttStatus + "   ", 80, 180, 2);

  // --- TIME ---
  // Current Time & TZ
  DateTime now = rtc.now();
  char timeBuf[20];
  sprintf(timeBuf, "%02d:%02d:%02d", now.hour(), now.minute(), now.second());

  String tzStr = String(TIMEZONE_HOURS);
  if (TIMEZONE_HOURS >= 0)
    tzStr = "+" + tzStr;

  tft.setTextColor(TFT_WHITE, TFT_BLACK);
  tft.drawString(String(timeBuf) + " (UTC" + tzStr + ")", 80, 210, 2);

  // NTP Status
  String ntpStatus = "";
  uint32_t ntpColor = TFT_RED;
  if (ntpSynced) {
    ntpStatus = "NTP:OK";
    ntpColor = TFT_GREEN;
  } else {
    ntpStatus = "NTP:--";
  }
  tft.setTextColor(ntpColor, TFT_BLACK);
  tft.drawString(ntpStatus + "   ", 220, 210, 2);
}

void drawMenu() {
  tft.fillScreen(TFT_BLACK);
  tft.setTextColor(TFT_WHITE, TFT_BLACK);
  tft.setTextDatum(MC_DATUM);

  tft.drawString("Settings", 160, 40, 4);

  // Display the name of the current preset with pagination
  tft.drawString("Feeding Schedule:", 160, 100, 2);
  tft.setTextColor(TFT_CYAN, TFT_BLACK);
  String presetString = String(getPresetName(currentPreset)) + " (" +
                        String((int)currentPreset + 1) + "/" +
                        String(PRESET_COUNT) + ")";
  tft.drawString(presetString, 160, 130, 4);

  // Display the interval for the current preset
  tft.setTextColor(TFT_WHITE, TFT_BLACK);
  tft.drawString(getPresetMenuString(currentPreset), 160, 170, 4);

  if (currentPreset == PRESET_CUSTOM) {
    tft.drawString("Use Joystick L/R to change days", 160, 210, 2);
  } else {
    tft.drawString("Use Joystick to Select Schedule", 160, 210, 2);
  }
  tft.drawString("Press D-Pad or Left Button to Exit", 160, 230, 2);
}

// WiFi and MQTT Functions
void startWiFiConnection() {
  Serial.println("Starting WiFi connection...");
  WiFi.begin(WIFI_SSID, WIFI_PASSWORD);
  wifiState = WIFI_CONNECTING;
  wifiConnectStart = millis();
}

void checkWiFiConnection() {
  if (wifiState == WIFI_CONNECTING) {
    if (WiFi.status() == WL_CONNECTED) {
      wifiState = WIFI_CONNECTED;
      Serial.println("\nWiFi connected!");
      Serial.print("IP address: ");
      Serial.println(WiFi.localIP());

      // Setup MQTT configuration (connection will be attempted in main loop)
      if (ENABLE_MQTT_CONST) {
        wifiClient.setTimeout(2000); // 2 second timeout to prevent blocking
        mqttClient.setServer(MQTT_BROKER, MQTT_PORT);
        mqttClient.setCallback(mqttCallback);
      }
      // Don't call connectMQTT() here - it will be called from main loop's MQTT
      // handling
    } else if (millis() - wifiConnectStart > WIFI_CONNECT_TIMEOUT) {
      wifiState = WIFI_FAILED;
      Serial.println("\nWiFi connection timeout - continuing offline");
    }
    // Still connecting, do nothing (non-blocking)
  } else if (wifiState == WIFI_CONNECTED) {
    // Check if WiFi connection was lost
    if (WiFi.status() != WL_CONNECTED) {
      Serial.println("WiFi connection lost! Attempting to reconnect...");
      wifiState = WIFI_CONNECTING;
      wifiConnectStart = millis();
      WiFi.begin(WIFI_SSID, WIFI_PASSWORD);
    }
  } else if (wifiState == WIFI_FAILED) {
    // Retry WiFi connection every 5 minutes
    static unsigned long lastWiFiRetry = 0;
    if (millis() - lastWiFiRetry > 300000) { // 5 minutes
      Serial.println("Retrying WiFi connection...");
      lastWiFiRetry = millis();
      startWiFiConnection();
    }
  }
}

void mqttCallback(char *topic, byte *payload, unsigned int length) {
  // Handle incoming MQTT messages
  String message = "";
  for (unsigned int i = 0; i < length; i++) {
    message += (char)payload[i];
  }

  Serial.print("MQTT message received on ");
  Serial.print(topic);
  Serial.print(": ");
  Serial.println(message);

  String topicStr = String(topic);
  bool settingsChanged = false;

  // Handle threshold configuration (for custom values from HA)
  if (topicStr == mqtt_topic_set_threshold) {
    int newThresholdInHours = message.toInt();
    if (newThresholdInHours > 0) {
      // This topic always receives hours from HA.
      thresholdHours = newThresholdInHours;
      // Round up to the nearest day for the device's menu display.
      customThresholdDays = (newThresholdInHours + 23) / 24;

      currentPreset = PRESET_CUSTOM; // Switch to custom mode

      Serial.print("Threshold updated via MQTT to: ");
      Serial.print(thresholdHours);
      Serial.println(" hours");
      // Note: flash I/O inside an MQTT callback is safe here (no RTOS),
      // but adds ~few ms latency to MQTT stack processing.
      saveConfig();
      settingsChanged = true;
    }
  }

  // Handle preset selection from HA dropdown
  if (topicStr == mqtt_topic_set_preset) {
    bool presetUpdated = true;
    if (message == getPresetName(PRESET_TWICE_DAILY))
      currentPreset = PRESET_TWICE_DAILY;
    else if (message == getPresetName(PRESET_DAILY))
      currentPreset = PRESET_DAILY;
    else if (message == getPresetName(PRESET_EVERY_OTHER_DAY))
      currentPreset = PRESET_EVERY_OTHER_DAY;
    else if (message == getPresetName(PRESET_TWICE_WEEKLY))
      currentPreset = PRESET_TWICE_WEEKLY;
    else if (message == getPresetName(PRESET_WEEKLY))
      currentPreset = PRESET_WEEKLY;
    else if (message == getPresetName(PRESET_CUSTOM))
      currentPreset = PRESET_CUSTOM;
    else
      presetUpdated = false;

    if (presetUpdated) {
      thresholdHours = getPresetHours(currentPreset);
      Serial.print("Preset updated to: ");
      Serial.println(getPresetName(currentPreset));
      // Note: flash I/O inside an MQTT callback — safe, adds ~few ms latency.
      saveConfig();
      settingsChanged = true;
    }
  }

  // If settings were changed via MQTT and menu is open, redraw it
  if (settingsChanged && currentState == STATE_MENU) {
    drawMenu();
  }
}
void connectMQTT() {
  // Reset retry count periodically (every 5 minutes) to allow reconnection
  static unsigned long lastRetryReset = 0;
  if (millis() - lastRetryReset > 300000) { // 5 minutes
    if (mqttRetryCount >= MAX_MQTT_RETRIES) {
      Serial.println(
          "Resetting MQTT retry count to allow reconnection attempts");
      mqttRetryCount = 0;
    }
    lastRetryReset = millis();
  }

  // Only try if we haven't exceeded retry limit
  if (mqttRetryCount >= MAX_MQTT_RETRIES) {
    return; // Will retry after reset interval
  }

  // Don't retry too frequently - but allow immediate first attempt
  unsigned long now = millis();
  if (lastMqttAttempt > 0 && now - lastMqttAttempt < MQTT_RETRY_INTERVAL) {
    return; // Too soon to retry (applies only to retry attempts)
  }

  if (!mqttClient.connected()) {
    Serial.print("Connecting to MQTT broker...");
    lastMqttAttempt = now;

    // Attempt to connect (this can block briefly)
    String clientId = String("WioFishFeeder_") + String(DEVICE_NAME_CONST);
    if (mqttClient.connect(clientId.c_str(), MQTT_USER, MQTT_PASSWORD)) {
      Serial.println("connected!");
      mqttConnected = true;
      mqttRetryCount = 0; // Reset retry count on success

      // Subscribe to configuration topics
      // Subscribe to configuration topics
      mqttClient.subscribe(mqtt_topic_set_threshold.c_str());
      mqttClient.subscribe(mqtt_topic_set_preset.c_str());
      Serial.println("Subscribed to threshold and preset topics");

      // Publish Home Assistant discovery messages (only once)
      if (!discoveryPublished) {
        publishHomeAssistantDiscovery();
        discoveryPublished = true;
      }
    } else {
      Serial.print("failed, rc=");
      Serial.println(mqttClient.state());
      mqttRetryCount++;
      mqttConnected = false;
    }
  }
}

void publishMQTTStatus(unsigned long elapsed) {
  if (!mqttClient.connected())
    return;

  // Publish elapsed time (in seconds)
  unsigned long elapsedSeconds = elapsed / 1000;

  mqttClient.publish(mqtt_topic_elapsed.c_str(),
                     String(elapsedSeconds).c_str());

  // Publish threshold in hours
  mqttClient.publish(mqtt_topic_threshold.c_str(),
                     String(thresholdHours).c_str());

  // Publish current preset name
  mqttClient.publish(mqtt_topic_preset_state.c_str(),
                     getPresetName(currentPreset));

  // Publish feeding time status
  mqttClient.publish(mqtt_topic_feeding_time.c_str(),
                     isRedState ? "true" : "false");

  // Publish next feeding time
  DateTime nextFeed = getNextFeedingTime();
  char buf[30];
  sprintf(buf, "%04d-%02d-%02dT%02d:%02d:%02dZ", nextFeed.year(),
          nextFeed.month(), nextFeed.day(), nextFeed.hour(), nextFeed.minute(),
          nextFeed.second());
  mqttClient.publish(mqtt_topic_next_feeding.c_str(), buf);

  // Publish diagnostics
  String diagJson =
      String("{") + "\"rssi\":" + String(WiFi.RSSI()) + "," + "\"ip\":\"" +
      WiFi.localIP().toString() + "\"," + "\"ssid\":\"" + String(WiFi.SSID()) +
      "\"," + "\"uptime\":" + String(millis() / 1000) + "," +
      "\"timezone\":" + String(TIMEZONE_HOURS) + "," + "\"ntp_synced\":\"" +
      (ntpSynced ? "true" : "false") + "\"" + "}";
  mqttClient.publish(mqtt_topic_diagnostics.c_str(), diagJson.c_str());

  Serial.println("MQTT status published");
}

void publishHomeAssistantDiscovery() {
  if (!mqttClient.connected())
    return;

  Serial.println("Publishing Home Assistant discovery messages...");

  // Availability topic
  String ha_availability_topic = String(DEVICE_NAME_CONST) + "/status";
  // Publish online status (retain)
  mqttClient.publish(ha_availability_topic.c_str(), "online", true);

  // Discovery message for elapsed time sensor
  String elapsedConfig =
      String("{") + "\"name\":\"Fish Timer Elapsed\"," + "\"unique_id\":\"" +
      ha_device_id + "_elapsed\"," + "\"state_topic\":\"" + mqtt_topic_elapsed +
      "\"," + "\"unit_of_measurement\":\"s\"," +
      "\"device_class\":\"duration\"," + "\"icon\":\"mdi:timer-outline\"," +
      "\"availability_topic\":\"" + ha_availability_topic + "\"," +
      "\"payload_available\":\"online\"," +
      "\"payload_not_available\":\"offline\"," +
      "\"device\":{\"identifiers\":[\"" + ha_device_id + "\"],\"name\":\"" +
      ha_device_name +
      "\",\"model\":\"Wio Terminal\",\"manufacturer\":\"Seeed Studio\"}" + "}";
  mqttClient.publish((String(HA_DISCOVERY_PREFIX) + "/sensor/" + ha_device_id +
                      "/elapsed/config")
                         .c_str(),
                     elapsedConfig.c_str(), true);

  // Discovery message for feeding time binary sensor
  String feedingConfig =
      String("{") + "\"name\":\"Feeding Required\"," + "\"unique_id\":\"" +
      ha_device_id + "_feeding_required\"," + "\"state_topic\":\"" +
      mqtt_topic_feeding_time + "\"," + "\"payload_on\":\"true\"," +
      "\"payload_off\":\"false\"," + "\"device_class\":\"problem\"," +
      "\"icon\":\"mdi:fishbowl\"," + "\"availability_topic\":\"" +
      ha_availability_topic + "\"," + "\"payload_available\":\"online\"," +
      "\"payload_not_available\":\"offline\"," +
      "\"device\":{\"identifiers\":[\"" + ha_device_id + "\"]}" + "}";
  mqttClient.publish((String(HA_DISCOVERY_PREFIX) + "/binary_sensor/" +
                      ha_device_id + "/feeding/config")
                         .c_str(),
                     feedingConfig.c_str(), true);

  // Discovery message for next feeding time sensor
  String nextFeedConfig =
      String("{") + "\"name\":\"Next Feeding\"," + "\"unique_id\":\"" +
      ha_device_id + "_next_feeding\"," + "\"state_topic\":\"" +
      mqtt_topic_next_feeding + "\"," + "\"device_class\":\"timestamp\"," +
      "\"icon\":\"mdi:calendar-clock\"," + "\"availability_topic\":\"" +
      ha_availability_topic + "\"," + "\"payload_available\":\"online\"," +
      "\"payload_not_available\":\"offline\"," +
      "\"device\":{\"identifiers\":[\"" + ha_device_id + "\"]}" + "}";
  mqttClient.publish((String(HA_DISCOVERY_PREFIX) + "/sensor/" + ha_device_id +
                      "/next_feeding/config")
                         .c_str(),
                     nextFeedConfig.c_str(), true);

  // Discovery message for preset select dropdown
  String presetSelectConfig =
      String("{") + "\"name\":\"" + ha_device_name + " Preset\"," +
      "\"unique_id\":\"" + ha_device_id + "_preset\"," + "\"state_topic\":\"" +
      mqtt_topic_preset_state + "\"," + "\"command_topic\":\"" +
      mqtt_topic_set_preset + "\"," +
      "\"options\":[\"Twice Daily\",\"Daily\",\"Every Other Day\",\"Twice a "
      "Week\",\"Weekly\",\"Custom\"]," +
      "\"icon\":\"mdi:format-list-bulleted\"," +
      "\"device\":{\"identifiers\":[\"" + ha_device_id + "\"]}" + "}";
  mqttClient.publish((String(HA_DISCOVERY_PREFIX) + "/select/" + ha_device_id +
                      "/preset/config")
                         .c_str(),
                     presetSelectConfig.c_str(), true);

  // Discovery message for threshold number control (now for Custom)
  String thresholdConfig =
      String("{") + "\"name\":\"Custom Feeding Threshold\"," +
      "\"unique_id\":\"" + ha_device_id + "_threshold\"," +
      "\"state_topic\":\"" + mqtt_topic_threshold + "\"," +
      "\"command_topic\":\"" + mqtt_topic_set_threshold + "\"," +
      "\"unit_of_measurement\":\"h\"," + "\"min\":1," +
      "\"max\":720," + // 30 days in hours
      "\"step\":1," + "\"mode\":\"box\"," + "\"icon\":\"mdi:calendar-clock\"," +
      "\"device\":{" + "\"identifiers\":[\"" + ha_device_id + "\"]" + "}" + "}";
  mqttClient.publish((String(HA_DISCOVERY_PREFIX) + "/number/" + ha_device_id +
                      "/threshold/config")
                         .c_str(),
                     thresholdConfig.c_str(), true);

  // === Diagnostic Sensors ===

  // RSSI Sensor
  String rssiConfig = String("{") + "\"name\":\"WiFi Signal\"," +
                      "\"unique_id\":\"" + ha_device_id + "_rssi\"," +
                      "\"state_topic\":\"" + mqtt_topic_diagnostics + "\"," +
                      "\"value_template\":\"{{ value_json.rssi }}\"," +
                      "\"unit_of_measurement\":\"dBm\"," +
                      "\"device_class\":\"signal_strength\"," +
                      "\"entity_category\":\"diagnostic\"," +
                      "\"device\":{\"identifiers\":[\"" + ha_device_id +
                      "\"]}" + "}";
  mqttClient.publish(
      (String(HA_DISCOVERY_PREFIX) + "/sensor/" + ha_device_id + "/rssi/config")
          .c_str(),
      rssiConfig.c_str(), true);

  // IP Address Sensor
  String ipConfig =
      String("{") + "\"name\":\"IP Address\"," + "\"unique_id\":\"" +
      ha_device_id + "_ip\"," + "\"state_topic\":\"" + mqtt_topic_diagnostics +
      "\"," + "\"value_template\":\"{{ value_json.ip }}\"," +
      "\"icon\":\"mdi:ip-network\"," + "\"entity_category\":\"diagnostic\"," +
      "\"device\":{\"identifiers\":[\"" + ha_device_id + "\"]}" + "}";
  mqttClient.publish(
      (String(HA_DISCOVERY_PREFIX) + "/sensor/" + ha_device_id + "/ip/config")
          .c_str(),
      ipConfig.c_str(), true);

  // SSID Sensor
  String ssidConfig =
      String("{") + "\"name\":\"WiFi SSID\"," + "\"unique_id\":\"" +
      ha_device_id + "_ssid\"," + "\"state_topic\":\"" +
      mqtt_topic_diagnostics + "\"," +
      "\"value_template\":\"{{ value_json.ssid }}\"," +
      "\"icon\":\"mdi:wifi\"," + "\"entity_category\":\"diagnostic\"," +
      "\"device\":{\"identifiers\":[\"" + ha_device_id + "\"]}" + "}";
  mqttClient.publish(
      (String(HA_DISCOVERY_PREFIX) + "/sensor/" + ha_device_id + "/ssid/config")
          .c_str(),
      ssidConfig.c_str(), true);

  // Uptime Sensor
  String uptimeConfig =
      String("{") + "\"name\":\"Uptime\"," + "\"unique_id\":\"" + ha_device_id +
      "_uptime\"," + "\"state_topic\":\"" + mqtt_topic_diagnostics + "\"," +
      "\"value_template\":\"{{ value_json.uptime }}\"," +
      "\"unit_of_measurement\":\"s\"," + "\"device_class\":\"duration\"," +
      "\"entity_category\":\"diagnostic\"," +
      "\"device\":{\"identifiers\":[\"" + ha_device_id + "\"]}" + "}";
  mqttClient.publish((String(HA_DISCOVERY_PREFIX) + "/sensor/" + ha_device_id +
                      "/uptime/config")
                         .c_str(),
                     uptimeConfig.c_str(), true);

  // Timezone Sensor
  String tzSensorConfig =
      String("{") + "\"name\":\"Timezone Offset\"," + "\"unique_id\":\"" +
      ha_device_id + "_timezone\"," + "\"state_topic\":\"" +
      mqtt_topic_diagnostics + "\"," +
      "\"value_template\":\"{{ value_json.timezone }}\"," +
      "\"unit_of_measurement\":\"h\"," + "\"icon\":\"mdi:map-clock\"," +
      "\"entity_category\":\"diagnostic\"," +
      "\"device\":{\"identifiers\":[\"" + ha_device_id + "\"]}" + "}";
  mqttClient.publish((String(HA_DISCOVERY_PREFIX) + "/sensor/" + ha_device_id +
                      "/timezone/config")
                         .c_str(),
                     tzSensorConfig.c_str(), true);

  // NTP Synced Binary Sensor
  String ntpSensorConfig =
      String("{") + "\"name\":\"NTP Synced\"," + "\"unique_id\":\"" +
      ha_device_id + "_ntp_synced\"," + "\"state_topic\":\"" +
      mqtt_topic_diagnostics + "\"," +
      "\"value_template\":\"{{ value_json.ntp_synced }}\"," +
      "\"payload_on\":\"true\"," + "\"payload_off\":\"false\"," +
      "\"device_class\":\"connectivity\"," +
      "\"entity_category\":\"diagnostic\"," +
      "\"device\":{\"identifiers\":[\"" + ha_device_id + "\"]}" + "}";
  mqttClient.publish((String(HA_DISCOVERY_PREFIX) + "/binary_sensor/" +
                      ha_device_id + "/ntp_synced/config")
                         .c_str(),
                     ntpSensorConfig.c_str(), true);

  Serial.println("Home Assistant discovery published!");
}

void applyDefaults() {
  currentPreset       = DEFAULT_FEEDING_PRESET;
  customThresholdDays = DEFAULT_CUSTOM_DAYS;
  // Note: when DEFAULT_FEEDING_PRESET == PRESET_CUSTOM, getPresetHours()
  // reads customThresholdDays (just set above) to compute the threshold.
  thresholdHours      = getPresetHours(currentPreset);
  lastFedDateTime     = rtc.now();
  // When the default preset is not PRESET_CUSTOM, derive customThresholdDays
  // from the threshold hours so the custom field mirrors the active preset.
  if (DEFAULT_FEEDING_PRESET != PRESET_CUSTOM) {
    unsigned long days = thresholdHours / 24;
    customThresholdDays = (days > 0) ? days : 1;
  }
}

void saveConfig() {
  if (!sfudReady) return;

  Config cfg;
  cfg.magic        = CONFIG_MAGIC;
  cfg.preset       = (uint8_t)currentPreset;
  cfg.customDays   = (uint32_t)customThresholdDays;
  cfg.lastFedYear  = lastFedDateTime.year();
  cfg.lastFedMonth = lastFedDateTime.month();
  cfg.lastFedDay   = lastFedDateTime.day();
  cfg.lastFedHour  = lastFedDateTime.hour();
  cfg.lastFedMin   = lastFedDateTime.minute();
  cfg.lastFedSec   = lastFedDateTime.second();

  // "w" = FA_CREATE_ALWAYS | FA_WRITE: creates file if absent, truncates if present.
  File f = SFUD.open("/config.bin", "w");
  if (!f) {
    Serial.println("[config] saveConfig: failed to open /config.bin for write");
    return;
  }
  uint32_t written = f.write((uint8_t *)&cfg, sizeof(Config));
  f.close();

  if (written != sizeof(Config)) {
    Serial.print("[config] saveConfig: short write — expected ");
    Serial.print(sizeof(Config));
    Serial.print(" bytes, wrote ");
    Serial.println(written);
  } else {
    Serial.println("[config] saveConfig: OK");
  }
}

void loadConfig() {
  File f = SFUD.open("/config.bin", "r");
  if (!f) {
    // Normal on first boot — file does not exist yet.
    Serial.println("[config] loadConfig: /config.bin not found — applying defaults");
    applyDefaults();
    return;
  }

  Config cfg;
  uint32_t bytesRead = f.read((uint8_t *)&cfg, sizeof(Config));
  f.close();

  if (bytesRead != sizeof(Config)) {
    Serial.println("[config] loadConfig: truncated file — applying defaults");
    applyDefaults();
    return;
  }
  if (cfg.magic != CONFIG_MAGIC) {
    Serial.println("[config] loadConfig: bad magic — applying defaults");
    applyDefaults();
    return;
  }
  if (cfg.preset >= PRESET_COUNT) {
    Serial.println("[config] loadConfig: preset out of range — applying defaults");
    applyDefaults();
    return;
  }
  if (cfg.lastFedYear < 2025 || cfg.lastFedYear > 2035) {
    Serial.println("[config] loadConfig: lastFedYear out of range — applying defaults");
    applyDefaults();
    return;
  }
  // Guard against a corrupt customDays value for the PRESET_CUSTOM case.
  // The on-device menu enforces 1–30; restore the same constraint.
  if (cfg.preset == PRESET_CUSTOM && (cfg.customDays < 1 || cfg.customDays > 30)) {
    Serial.println("[config] loadConfig: customDays out of range — applying defaults");
    applyDefaults();
    return;
  }

  // All checks passed — apply stored values
  currentPreset       = (FeedingPreset)cfg.preset;
  customThresholdDays = cfg.customDays;
  thresholdHours      = getPresetHours(currentPreset);
  lastFedDateTime     = DateTime(cfg.lastFedYear, cfg.lastFedMonth, cfg.lastFedDay,
                                 cfg.lastFedHour, cfg.lastFedMin,   cfg.lastFedSec);

  Serial.print("[config] loadConfig: OK — preset=");
  Serial.print(getPresetName(currentPreset));
  Serial.print(" customDays=");
  Serial.print(customThresholdDays);
  Serial.print(" lastFed=");
  Serial.print(cfg.lastFedYear); Serial.print("-");
  Serial.print(cfg.lastFedMonth); Serial.print("-");
  Serial.println(cfg.lastFedDay);
}

void setup() {
  Serial.begin(115200);
  delay(1000); // Give serial time to initialize

  Serial.println("\n=== Wio Fish Timer Starting ===");

  // Initialize dynamic MQTT topics and IDs
  String deviceName = String(DEVICE_NAME_CONST);
  mqtt_topic_elapsed = deviceName + "/elapsed";
  mqtt_topic_threshold = deviceName + "/threshold";
  mqtt_topic_feeding_time = deviceName + "/feeding_time";
  mqtt_topic_set_threshold = deviceName + "/set_threshold";
  mqtt_topic_preset_state = deviceName + "/preset";
  mqtt_topic_set_preset = deviceName + "/set_preset";
  mqtt_topic_diagnostics = deviceName + "/diagnostics";
  mqtt_topic_next_feeding = deviceName + "/next_feeding";

  ha_device_id = "wio_" + deviceName;
  ha_device_name = "Fish Feeder (" + deviceName + ")";

  rtc.begin();

  // 104 MHz = QSPI flash max clock on Wio Terminal.
  // SFUD.begin() mounts the FAT filesystem on the 4MB external QSPI flash.
  // Use plain int (not UL) to match the begin(int hz) parameter type exactly.
  sfudReady = SFUD.begin(104000000);
  if (!sfudReady) {
    Serial.println("[config] SFUD init failed — settings will not be persisted");
    applyDefaults();
  } else {
    loadConfig();
  }

  timeClient.begin();
  timeClient.setTimeOffset(TIMEZONE_HOURS * 3600);
  if (ENABLE_MQTT_CONST) {
    // Increase MQTT buffer size to handle Home Assistant discovery JSON
    // Default is 256 bytes, which is too small for our config payloads
    mqttClient.setBufferSize(1024);
  }
  // Initialize Buttons
  pinMode(BTN_RESET, INPUT_PULLUP);
  pinMode(BTN_MENU, INPUT_PULLUP);
  pinMode(BTN_UP, INPUT_PULLUP);
  pinMode(BTN_DOWN, INPUT_PULLUP);
  pinMode(WIO_5S_LEFT, INPUT_PULLUP);
  pinMode(WIO_5S_RIGHT, INPUT_PULLUP);
  pinMode(BTN_TEST, INPUT_PULLUP);
  pinMode(BTN_STATUS, INPUT_PULLUP);

  // Initialize LCD FIRST - so user sees something immediately
  tft.init();
  tft.setRotation(1); // Landscape (Flipped)
  tft.fillScreen(TFT_GREEN);

  lastFedTime = millis();

  // Draw UI immediately
  drawFish(160, 100, TFT_ORANGE);
  updateMainDisplay(0);

  drawConnectionIcons(); // Show initial connection status
  // Start WiFi connection (non-blocking - will complete in loop())
  startWiFiConnection();

  Serial.println("Setup complete!");
}

unsigned long lastUpdate = 0;

void loop() {
  unsigned long currentMillis = millis();

  // Check WiFi connection status (non-blocking)
  WiFiState previousState = wifiState;

  // Handle WiFi Connection (Non-blocking)
  // Handle WiFi Connection (Non-blocking)
  checkWiFiConnection();

  // Sync RTC periodically (every hour)
  static unsigned long lastRTCSync = 0;
  if (wifiState == WIFI_CONNECTED &&
      (currentMillis - lastRTCSync > 3600000 || lastRTCSync == 0)) {
    syncRTC();
    lastRTCSync = currentMillis;
  }

  // Update connection icons if state changed
  if (wifiState != previousState || mqttClient.connected() != mqttConnected) {
    drawConnectionIcons();
    mqttConnected = mqttClient.connected();
  }

  // Handle MQTT (only if WiFi is connected)
  if (ENABLE_MQTT_CONST && wifiState == WIFI_CONNECTED &&
      mqttRetryCount < MAX_MQTT_RETRIES) {
    if (!mqttClient.connected()) {
      connectMQTT();
    } else {
      mqttClient.loop(); // Process incoming messages only if connected
    }

    // Publish status periodically (only if MQTT is connected)
    if (mqttClient.connected() &&
        currentMillis - lastMqttPublish > MQTT_PUBLISH_INTERVAL) {
      unsigned long elapsed = currentMillis - lastFedTime;
      publishMQTTStatus(elapsed);
      lastMqttPublish = currentMillis;
    }
  }

  // Handle Menu Toggle
  if (digitalRead(BTN_MENU) == LOW) {
    delay(200); // Debounce
    if (currentState == STATE_MAIN) {
      currentState = STATE_MENU;
      drawMenu();
    } else {
      currentState = STATE_MAIN;
      // Redraw Main
      isRedState = false; // Reset state to force correct background check
      tft.fillScreen(
          TFT_GREEN); // Default background, will be corrected in loop
      drawFish(160, 100, TFT_ORANGE);
    }
    while (digitalRead(BTN_MENU) == LOW)
      ; // Wait for release
  }

  // Handle Status Screen Toggle
  static unsigned long statusScreenStart = 0;
  if (digitalRead(BTN_STATUS) == LOW && currentState == STATE_MAIN) {
    delay(200); // Debounce
    currentState = STATE_STATUS;
    statusScreenStart = millis();
    drawStatusScreenStatic();  // Draw static elements once
    drawStatusScreenDynamic(); // Draw initial values
    while (digitalRead(BTN_STATUS) == LOW)
      ; // Wait for release
  }

  if (currentState == STATE_MENU) {
    bool changed = false;

    // UP cycles presets down
    if (digitalRead(BTN_UP) == LOW) {
      delay(150);
      int nextPreset = (int)currentPreset - 1;
      if (nextPreset < PRESET_TWICE_DAILY)
        nextPreset = PRESET_CUSTOM;
      currentPreset = (FeedingPreset)nextPreset;
      changed = true;
      while (digitalRead(BTN_UP) == LOW)
        ;
    }
    // DOWN cycles presets up
    if (digitalRead(BTN_DOWN) == LOW) {
      delay(150);
      int nextPreset = (int)currentPreset + 1;
      if (nextPreset >= PRESET_COUNT)
        nextPreset = PRESET_TWICE_DAILY;
      currentPreset = (FeedingPreset)nextPreset;
      changed = true;
      while (digitalRead(BTN_DOWN) == LOW)
        ;
    }

    // LEFT/RIGHT adjust custom days, but only in custom mode
    if (currentPreset == PRESET_CUSTOM) {
      if (digitalRead(BTN_RIGHT) == LOW) {
        delay(150);
        if (customThresholdDays < 30)
          customThresholdDays++;
        changed = true;
        while (digitalRead(BTN_RIGHT) == LOW)
          ;
      }
      if (digitalRead(BTN_LEFT) == LOW) {
        delay(150);
        if (customThresholdDays > 1)
          customThresholdDays--;
        changed = true;
        while (digitalRead(BTN_LEFT) == LOW)
          ;
      }
    }

    if (changed) {
      thresholdHours = getPresetHours(currentPreset);
      saveConfig();
      drawMenu();
      // Immediately publish the change to HA
      if (mqttClient.connected()) {
        publishMQTTStatus(millis() - lastFedTime);
      }
    }

    // Allow exiting menu with D-Pad press (without reset)
    if (digitalRead(BTN_RESET) == LOW) {
      delay(200); // Debounce
      currentState = STATE_MAIN;
      // Redraw Main
      isRedState = false; // Reset state to force correct background check
      tft.fillScreen(
          TFT_GREEN); // Default background, will be corrected in loop
      drawFish(160, 100, TFT_ORANGE);
      while (digitalRead(BTN_RESET) == LOW)
        ; // Wait for release
    }
  } else if (currentState == STATE_STATUS) {
    // Update status screen every second
    static unsigned long lastStatusUpdate = 0;
    if (millis() - lastStatusUpdate > 1000) {
      drawStatusScreenDynamic(); // Only update dynamic values
      lastStatusUpdate = millis();
    }

    // Check for timeout (30 seconds) or any button press
    if (millis() - statusScreenStart > 30000 || digitalRead(BTN_MENU) == LOW ||
        digitalRead(BTN_RESET) == LOW || digitalRead(BTN_TEST) == LOW ||
        digitalRead(BTN_UP) == LOW || digitalRead(BTN_DOWN) == LOW ||
        digitalRead(BTN_STATUS) == LOW) {

      currentState = STATE_MAIN;
      // Redraw Main
      isRedState = false; // Reset state to force correct background check
      tft.fillScreen(TFT_GREEN);
      drawFish(160, 100, TFT_ORANGE);
      updateMainDisplay(millis() - lastFedTime);

      // Debounce if button was pressed
      delay(200);
    }
  } else {
    // STATE_MAIN

    // Check Test Button
    if (digitalRead(BTN_TEST) == LOW) {
      delay(200); // Debounce
      isTestMode = !isTestMode;

      // Force update to reflect state immediately
      unsigned long thresholdMs = thresholdHours * 60 * 60 * 1000UL;
      unsigned long currentMillis = millis();
      unsigned long elapsed = currentMillis - lastFedTime;

      if (isTestMode) {
        isRedState = true;
        tft.fillScreen(TFT_RED);
        drawFish(160, 100, TFT_ORANGE);
      } else {
        // Restore correct state
        if (elapsed >= thresholdMs) {
          isRedState = true;
          tft.fillScreen(TFT_RED);
        } else {
          isRedState = false;
          tft.fillScreen(TFT_GREEN);
        }
        drawFish(160, 100, TFT_ORANGE);
      }
      updateMainDisplay(elapsed);
      drawConnectionIcons(); // Redraw icons after background change

      while (digitalRead(BTN_TEST) == LOW)
        ;
    }

    // Check Reset Button
    if (digitalRead(BTN_RESET) == LOW) {
      delay(50);
      if (digitalRead(BTN_RESET) == LOW) {
        lastFedTime = currentMillis;
        lastFedDateTime = rtc.now(); // Update RTC time
        saveConfig();
        isRedState = false;
        tft.fillScreen(TFT_GREEN);
        drawFish(160, 100, TFT_ORANGE);
        updateMainDisplay(0);
        while (digitalRead(BTN_RESET) == LOW)
          ;
      }
    }

    // Check Threshold
    DateTime now = rtc.now();
    DateTime nextFeed = getNextFeedingTime();

    if (!isTestMode) {
      if (!isRedState && now >= nextFeed) {
        isRedState = true;
        tft.fillScreen(TFT_RED);
        drawFish(160, 100, TFT_ORANGE);
      } else if (isRedState && now < nextFeed) {
        // Recovery from settings change or time update
        isRedState = false;
        tft.fillScreen(TFT_GREEN);
        drawFish(160, 100, TFT_ORANGE);
      }
    }

    // Update Display
    if (currentMillis - lastUpdate >
        100) { // Update every 100ms for smooth animation
      lastUpdate = currentMillis;
      unsigned long elapsed = currentMillis - lastFedTime;

      // Clear animation area by redrawing background strips
      tft.fillRect(225, 0, 50, 120, isRedState ? TFT_RED : TFT_GREEN);

      // Show food flakes when hungry (red), bubbles when not hungry (green)
      if (isRedState) {
        drawFoodFlakes(elapsed);
      } else {
        drawBubbles(elapsed);
      }

      // Update time display every second
      static unsigned long lastTextUpdate = 0;
      if (currentMillis - lastTextUpdate > 1000) {
        lastTextUpdate = currentMillis;
        updateMainDisplay(elapsed);
      }
    }
  }
}
