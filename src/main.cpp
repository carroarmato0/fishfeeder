#define LGFX_AUTODETECT

#include <LovyanGFX.hpp>
#include <rpcWiFi.h>
#include <PubSubClient.h>

LGFX tft;

// ===== WiFi and MQTT Configuration =====
// Edit these values for your network
const bool ENABLE_WIFI = true; // Set to true to enable WiFi/MQTT (requires running MQTT broker)
const char* WIFI_SSID = "";
const char* WIFI_PASSWORD = "";

const char* MQTT_BROKER = "mqtt.lan";
const int MQTT_PORT = 1883;
const char* MQTT_USER = "";
const char* MQTT_PASSWORD = "";

// MQTT Topics
const char* MQTT_TOPIC_ELAPSED = "fishtimer/elapsed";
const char* MQTT_TOPIC_THRESHOLD = "fishtimer/threshold";
const char* MQTT_TOPIC_FEEDING_TIME = "fishtimer/feeding_time";
const char* MQTT_TOPIC_SET_THRESHOLD = "fishtimer/set_threshold";
const char* MQTT_TOPIC_DIAGNOSTICS = "fishtimer/diagnostics";

// Home Assistant MQTT Discovery topics
const char* HA_DISCOVERY_PREFIX = "homeassistant";
const char* HA_DEVICE_ID = "wio_fishtimer";
const char* HA_DEVICE_NAME = "Fish Feeding Timer";

// WiFi and MQTT clients
WiFiClient wifiClient;
PubSubClient mqttClient(wifiClient);

unsigned long lastMqttPublish = 0;
const unsigned long MQTT_PUBLISH_INTERVAL = 10000; // 10 seconds

// WiFi connection state
enum WiFiState {
    WIFI_IDLE,
    WIFI_CONNECTING,
    WIFI_CONNECTED,
    WIFI_FAILED
};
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
// const unsigned long THRESHOLD_MS = 24 * 60 * 60 * 1000UL; // Removed fixed constant

// State
enum AppState {
    STATE_MAIN,
    STATE_MENU,
    STATE_STATUS
};

AppState currentState = STATE_MAIN;
unsigned long lastFedTime = 0;
bool isRedState = false;
int warningDays = 1; // Default 1 day

// Buttons
const int BTN_RESET = WIO_5S_PRESS;
const int BTN_MENU = WIO_KEY_C;
const int BTN_UP = WIO_5S_UP;
const int BTN_DOWN = WIO_5S_DOWN;
const int BTN_TEST = WIO_KEY_A;
const int BTN_STATUS = WIO_KEY_B;

bool isTestMode = false;

// Forward declarations
void mqttCallback(char* topic, byte* payload, unsigned int length);
void connectMQTT();
void publishHomeAssistantDiscovery();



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
    int baseY = 10; // Top of screen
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
    // Calculate time components
    unsigned long seconds = elapsed / 1000;
    unsigned long minutes = seconds / 60;
    unsigned long hours = minutes / 60;
    unsigned long days = hours / 24;
    
    seconds %= 60;
    minutes %= 60;
    hours %= 24;

    String timeStr = "";
    if (days > 0) {
        timeStr = String(days) + " days, " + String(hours) + "h and " + String(minutes) + "m";
    } else if (hours > 0) {
        timeStr = String(hours) + "h, " + String(minutes) + "m and " + String(seconds) + "s";
    } else if (minutes > 0) {
        timeStr = String(minutes) + "m and " + String(seconds) + "s";
    } else {
        timeStr = String(seconds) + "s";
    }
    timeStr += " ago";

    // Center text
    tft.setTextDatum(MC_DATUM);
    tft.setTextPadding(320);
    tft.setTextColor(TFT_BLACK, isRedState ? TFT_RED : TFT_GREEN);
    tft.drawString(timeStr, 160, 180, 4); // Font 4
    tft.setTextPadding(0);
    
    tft.drawString("Since last fed", 160, 210, 2);
}

void drawConnectionIcons() {
    // Disabled for now due to blue background artifact issue
    // TODO: Fix graphics library issue causing blue fill
    return;
}


void drawStatusScreen() {
    tft.fillScreen(TFT_BLACK);
    
    // Title
    tft.setTextDatum(MC_DATUM);
    tft.setTextColor(TFT_WHITE, TFT_BLACK);
    tft.drawString("Network Status", 160, 30, 4);
    
    // WiFi Status
    tft.setTextDatum(MR_DATUM);
    tft.setTextColor(TFT_WHITE, TFT_BLACK);
    tft.drawString("WiFi: ", 160, 80, 4);
    
    String wifiStatus = "";
    uint32_t wifiColor = tft.color565(0, 0, 255); // Red (BGR swapped)
    if (wifiState == WIFI_CONNECTED) {
        wifiStatus = "Connected";
        wifiColor = TFT_MAGENTA; // MAGENTA displays as green on this display
    } else if (wifiState == WIFI_CONNECTING) {
        wifiStatus = "Connecting...";
        wifiColor = tft.color565(255, 255, 0); // Explicit yellow RGB
    } else {
        wifiStatus = "Disconnected";
    }
    
    tft.setTextDatum(ML_DATUM);
    tft.setTextColor(wifiColor, TFT_BLACK);
    tft.drawString(wifiStatus, 160, 80, 4);
    
    // MQTT Status
    tft.setTextDatum(MR_DATUM);
    tft.setTextColor(TFT_WHITE, TFT_BLACK);
    tft.drawString("MQTT: ", 160, 120, 4);
    
    String mqttStatus = "";
    uint32_t mqttColor = tft.color565(0, 0, 255); // Red (BGR swapped)
    if (mqttConnected) {
        mqttStatus = "Connected";
        mqttColor = TFT_MAGENTA; // MAGENTA displays as green on this display
    } else if (wifiState == WIFI_CONNECTED && !mqttConnected) {
        mqttStatus = "Connecting...";
        mqttColor = tft.color565(255, 255, 0); // Explicit yellow RGB
    } else {
        mqttStatus = "Disconnected";
    }
    
    tft.setTextDatum(ML_DATUM);
    tft.setTextColor(mqttColor, TFT_BLACK);
    tft.drawString(mqttStatus, 160, 120, 4);
    
    // IP Address
    tft.setTextDatum(MC_DATUM);
    tft.setTextColor(TFT_WHITE, TFT_BLACK);
    if (wifiState == WIFI_CONNECTED) {
        tft.drawString("IP: " + WiFi.localIP().toString(), 160, 170, 2);
    } else {
        tft.drawString("IP: ---.---.---.---", 160, 170, 2);
    }
    
    // Broker Address
    tft.drawString("Broker: " + String(MQTT_BROKER), 160, 200, 2);
    
    // Exit instruction
    tft.setTextColor(TFT_DARKGREY, TFT_BLACK);
    tft.drawString("Press any key to exit", 160, 230, 1);
}

void drawMenu() {
    tft.fillScreen(TFT_BLACK);
    tft.setTextColor(TFT_WHITE, TFT_BLACK);
    tft.setTextDatum(MC_DATUM);
    
    tft.drawString("Settings", 160, 40, 4);
    
    tft.drawString("Warning Threshold:", 160, 100, 2);
    
    tft.setTextSize(2);
    tft.drawString(String(warningDays) + " Days", 160, 140, 4);
    tft.setTextSize(1);
    
    tft.drawString("Use Joystick UP/DOWN", 160, 200, 2);
    tft.drawString("Press Left Button to Exit", 160, 220, 2);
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
            wifiClient.setTimeout(2000); // 2 second timeout to prevent blocking
            mqttClient.setServer(MQTT_BROKER, MQTT_PORT);
            mqttClient.setCallback(mqttCallback);
            // Don't call connectMQTT() here - it will be called from main loop's MQTT handling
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

void mqttCallback(char* topic, byte* payload, unsigned int length) {
    // Handle incoming MQTT messages
    String message = "";
    for (unsigned int i = 0; i < length; i++) {
        message += (char)payload[i];
    }
    
    Serial.print("MQTT message received on ");
    Serial.print(topic);
    Serial.print(": ");
    Serial.println(message);
    
    // Handle threshold configuration
    if (String(topic) == MQTT_TOPIC_SET_THRESHOLD) {
        int newThreshold = message.toInt();
        if (newThreshold > 0 && newThreshold <= 365) {
            warningDays = newThreshold;
            Serial.print("Threshold updated to: ");
            Serial.println(warningDays);
        }
    }
}

void connectMQTT() {
    // Reset retry count periodically (every 5 minutes) to allow reconnection
    static unsigned long lastRetryReset = 0;
    if (millis() - lastRetryReset > 300000) { // 5 minutes
        if (mqttRetryCount >= MAX_MQTT_RETRIES) {
            Serial.println("Resetting MQTT retry count to allow reconnection attempts");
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
        if (mqttClient.connect("WioFishTimer", MQTT_USER, MQTT_PASSWORD)) {
            Serial.println("connected!");
            mqttConnected = true;
            mqttRetryCount = 0; // Reset retry count on success
            
            // Subscribe to configuration topic
            mqttClient.subscribe(MQTT_TOPIC_SET_THRESHOLD);
            Serial.print("Subscribed to: ");
            Serial.println(MQTT_TOPIC_SET_THRESHOLD);
            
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
    if (!mqttClient.connected()) return;
    
    // Publish elapsed time (in seconds)
    unsigned long elapsedSeconds = elapsed / 1000;
    mqttClient.publish(MQTT_TOPIC_ELAPSED, String(elapsedSeconds).c_str());
    
    // Publish threshold
    mqttClient.publish(MQTT_TOPIC_THRESHOLD, String(warningDays).c_str());
    
    // Publish feeding time status
    mqttClient.publish(MQTT_TOPIC_FEEDING_TIME, isRedState ? "true" : "false");

    // Publish diagnostics
    String diagJson = String("{") +
        "\"rssi\":" + String(WiFi.RSSI()) + "," +
        "\"ip\":\"" + WiFi.localIP().toString() + "\"," +
        "\"ssid\":\"" + String(WiFi.SSID()) + "\"," +
        "\"uptime\":" + String(millis() / 1000) +
    "}";
    mqttClient.publish(MQTT_TOPIC_DIAGNOSTICS, diagJson.c_str());
    
    Serial.println("MQTT status published");
}


void publishHomeAssistantDiscovery() {
    if (!mqttClient.connected()) return;
    
    Serial.println("Publishing Home Assistant discovery messages...");
    
    // Availability topic
    const char* HA_AVAILABILITY_TOPIC = "fishtimer/status";
    // Publish online status (retain)
    mqttClient.publish(HA_AVAILABILITY_TOPIC, "online", true);
    
    // Discovery message for elapsed time sensor
    String elapsedConfig = String("{") +
        "\"name\":\"Fish Timer Elapsed\"," +
        "\"unique_id\":\"" + HA_DEVICE_ID + "_elapsed\"," +
        "\"state_topic\":\"" + MQTT_TOPIC_ELAPSED + "\"," +
        "\"unit_of_measurement\":\"s\"," +
        "\"device_class\":\"duration\"," +
        "\"icon\":\"mdi:timer-outline\"," +
        "\"availability_topic\":\"" + HA_AVAILABILITY_TOPIC + "\"," +
        "\"payload_available\":\"online\"," +
        "\"payload_not_available\":\"offline\"," +
        "\"device\":{\"identifiers\":[\"" + HA_DEVICE_ID + "\"],\"name\":\"" + HA_DEVICE_NAME + "\",\"model\":\"Wio Terminal\",\"manufacturer\":\"Seeed Studio\"}" +
    "}";
    mqttClient.publish((String(HA_DISCOVERY_PREFIX) + "/sensor/" + HA_DEVICE_ID + "/elapsed/config").c_str(),
                       elapsedConfig.c_str(), true);
    
    // Discovery message for feeding time binary sensor
    String feedingConfig = String("{") +
        "\"name\":\"Feeding Required\"," +
        "\"unique_id\":\"" + HA_DEVICE_ID + "_feeding_required\"," +
        "\"state_topic\":\"" + MQTT_TOPIC_FEEDING_TIME + "\"," +
        "\"payload_on\":\"true\"," +
        "\"payload_off\":\"false\"," +
        "\"device_class\":\"problem\"," +
        "\"icon\":\"mdi:fishbowl\"," +
        "\"availability_topic\":\"" + HA_AVAILABILITY_TOPIC + "\"," +
        "\"payload_available\":\"online\"," +
        "\"payload_not_available\":\"offline\"," +
        "\"device\":{\"identifiers\":[\"" + HA_DEVICE_ID + "\"]}" +
    "}";
    mqttClient.publish((String(HA_DISCOVERY_PREFIX) + "/binary_sensor/" + HA_DEVICE_ID + "/feeding/config").c_str(),
                       feedingConfig.c_str(), true);
    
    // Discovery message for threshold number control
    String thresholdConfig = String("{") +
        "\"name\":\"Fish Feeding Threshold\"," +
        "\"unique_id\":\"" + HA_DEVICE_ID + "_threshold\"," +
        "\"state_topic\":\"" + MQTT_TOPIC_THRESHOLD + "\"," +
        "\"command_topic\":\"" + MQTT_TOPIC_SET_THRESHOLD + "\"," +
        "\"unit_of_measurement\":\"days\"," +
        "\"min\":1," +
        "\"max\":30," +
        "\"step\":1," +
        "\"mode\":\"box\"," +
        "\"icon\":\"mdi:calendar-clock\"," +
        "\"device\":{" +
            "\"identifiers\":[\"" + HA_DEVICE_ID + "\"]" +
        "}" +
    "}";
    mqttClient.publish((String(HA_DISCOVERY_PREFIX) + "/number/" + HA_DEVICE_ID + "/threshold/config").c_str(),
                       thresholdConfig.c_str(), true);

    // === Diagnostic Sensors ===
    
    // RSSI Sensor
    String rssiConfig = String("{") +
        "\"name\":\"WiFi Signal\"," +
        "\"unique_id\":\"" + HA_DEVICE_ID + "_rssi\"," +
        "\"state_topic\":\"" + MQTT_TOPIC_DIAGNOSTICS + "\"," +
        "\"value_template\":\"{{ value_json.rssi }}\"," +
        "\"unit_of_measurement\":\"dBm\"," +
        "\"device_class\":\"signal_strength\"," +
        "\"entity_category\":\"diagnostic\"," +
        "\"device\":{\"identifiers\":[\"" + HA_DEVICE_ID + "\"]}" +
    "}";
    mqttClient.publish((String(HA_DISCOVERY_PREFIX) + "/sensor/" + HA_DEVICE_ID + "/rssi/config").c_str(),
                       rssiConfig.c_str(), true);

    // IP Address Sensor
    String ipConfig = String("{") +
        "\"name\":\"IP Address\"," +
        "\"unique_id\":\"" + HA_DEVICE_ID + "_ip\"," +
        "\"state_topic\":\"" + MQTT_TOPIC_DIAGNOSTICS + "\"," +
        "\"value_template\":\"{{ value_json.ip }}\"," +
        "\"icon\":\"mdi:ip-network\"," +
        "\"entity_category\":\"diagnostic\"," +
        "\"device\":{\"identifiers\":[\"" + HA_DEVICE_ID + "\"]}" +
    "}";
    mqttClient.publish((String(HA_DISCOVERY_PREFIX) + "/sensor/" + HA_DEVICE_ID + "/ip/config").c_str(),
                       ipConfig.c_str(), true);

    // SSID Sensor
    String ssidConfig = String("{") +
        "\"name\":\"WiFi SSID\"," +
        "\"unique_id\":\"" + HA_DEVICE_ID + "_ssid\"," +
        "\"state_topic\":\"" + MQTT_TOPIC_DIAGNOSTICS + "\"," +
        "\"value_template\":\"{{ value_json.ssid }}\"," +
        "\"icon\":\"mdi:wifi\"," +
        "\"entity_category\":\"diagnostic\"," +
        "\"device\":{\"identifiers\":[\"" + HA_DEVICE_ID + "\"]}" +
    "}";
    mqttClient.publish((String(HA_DISCOVERY_PREFIX) + "/sensor/" + HA_DEVICE_ID + "/ssid/config").c_str(),
                       ssidConfig.c_str(), true);

    // Uptime Sensor
    String uptimeConfig = String("{") +
        "\"name\":\"Uptime\"," +
        "\"unique_id\":\"" + HA_DEVICE_ID + "_uptime\"," +
        "\"state_topic\":\"" + MQTT_TOPIC_DIAGNOSTICS + "\"," +
        "\"value_template\":\"{{ value_json.uptime }}\"," +
        "\"unit_of_measurement\":\"s\"," +
        "\"device_class\":\"duration\"," +
        "\"entity_category\":\"diagnostic\"," +
        "\"device\":{\"identifiers\":[\"" + HA_DEVICE_ID + "\"]}" +
    "}";
    mqttClient.publish((String(HA_DISCOVERY_PREFIX) + "/sensor/" + HA_DEVICE_ID + "/uptime/config").c_str(),
                       uptimeConfig.c_str(), true);
    
    Serial.println("Home Assistant discovery published!");
}



void setup() {
    Serial.begin(115200);
    delay(1000); // Give serial time to initialize
    
    Serial.println("\n=== Wio Fish Timer Starting ===");

    if (ENABLE_WIFI) {
        // Increase MQTT buffer size to handle Home Assistant discovery JSON
        // Default is 256 bytes, which is too small for our config payloads
        mqttClient.setBufferSize(1024);
    }
    
    // Initialize Buttons
    pinMode(BTN_RESET, INPUT_PULLUP);
    pinMode(BTN_MENU, INPUT_PULLUP);
    pinMode(BTN_UP, INPUT_PULLUP);
    pinMode(BTN_DOWN, INPUT_PULLUP);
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
    
    if (ENABLE_WIFI) {
        drawConnectionIcons(); // Show initial connection status
        // Start WiFi connection (non-blocking - will complete in loop())
        startWiFiConnection();
    }
    
    Serial.println("Setup complete!");
}

unsigned long lastUpdate = 0;

void loop() {
    unsigned long currentMillis = millis();
    
    // Check WiFi connection status (non-blocking)
    WiFiState previousState = wifiState;
    
    // Handle WiFi Connection (Non-blocking)
    if (ENABLE_WIFI) {
        checkWiFiConnection();
        
        // Update connection icons if state changed
        if (wifiState != previousState || mqttClient.connected() != mqttConnected) {
            drawConnectionIcons();
            mqttConnected = mqttClient.connected();
        }
        
        // Handle MQTT (only if WiFi is connected)
        if (wifiState == WIFI_CONNECTED && mqttRetryCount < MAX_MQTT_RETRIES) {
            if (!mqttClient.connected()) {
                connectMQTT();
            } else {
                mqttClient.loop(); // Process incoming messages only if connected
            }
            
            // Publish status periodically (only if MQTT is connected)
            if (mqttClient.connected() && currentMillis - lastMqttPublish > MQTT_PUBLISH_INTERVAL) {
                unsigned long elapsed = currentMillis - lastFedTime;
                publishMQTTStatus(elapsed);
                lastMqttPublish = currentMillis;
            }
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
            tft.fillScreen(TFT_GREEN); // Default background, will be corrected in loop
            drawFish(160, 100, TFT_ORANGE);
        }
        while(digitalRead(BTN_MENU) == LOW); // Wait for release
    }

    // Handle Status Screen Toggle
    static unsigned long statusScreenStart = 0;
    if (digitalRead(BTN_STATUS) == LOW && currentState == STATE_MAIN) {
        delay(200); // Debounce
        currentState = STATE_STATUS;
        statusScreenStart = millis();
        drawStatusScreen();
        while(digitalRead(BTN_STATUS) == LOW); // Wait for release
    }

    if (currentState == STATE_MENU) {
        if (digitalRead(BTN_UP) == LOW) {
            delay(150);
            warningDays++;
            drawMenu();
            while(digitalRead(BTN_UP) == LOW);
        }
        if (digitalRead(BTN_DOWN) == LOW) {
            delay(150);
            if (warningDays > 1) warningDays--;
            drawMenu();
            while(digitalRead(BTN_DOWN) == LOW);
        }
    } else if (currentState == STATE_STATUS) {
        // Check for timeout (5 seconds) or any button press
        if (millis() - statusScreenStart > 5000 || 
            digitalRead(BTN_MENU) == LOW || 
            digitalRead(BTN_RESET) == LOW || 
            digitalRead(BTN_TEST) == LOW || 
            digitalRead(BTN_UP) == LOW || 
            digitalRead(BTN_DOWN) == LOW ||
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
            unsigned long thresholdMs = (unsigned long)warningDays * 24 * 60 * 60 * 1000UL;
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
            
            while(digitalRead(BTN_TEST) == LOW);
        }

        // Check Reset Button
        if (digitalRead(BTN_RESET) == LOW) {
            delay(50);
            if (digitalRead(BTN_RESET) == LOW) {
                lastFedTime = currentMillis;
                isRedState = false;
                tft.fillScreen(TFT_GREEN);
                drawFish(160, 100, TFT_ORANGE);
                updateMainDisplay(0);
                while(digitalRead(BTN_RESET) == LOW);
            }
        }

        // Check Threshold
        unsigned long thresholdMs = (unsigned long)warningDays * 24 * 60 * 60 * 1000UL;
        unsigned long elapsed = currentMillis - lastFedTime;
        
        if (!isTestMode) {
            if (!isRedState && elapsed >= thresholdMs) {
                isRedState = true;
                tft.fillScreen(TFT_RED);
                drawFish(160, 100, TFT_ORANGE);
            } else if (isRedState && elapsed < thresholdMs) {
                 // Recovery from settings change
                 isRedState = false;
                 tft.fillScreen(TFT_GREEN);
                 drawFish(160, 100, TFT_ORANGE);
            }
        }
        
        // Update Display
        if (currentMillis - lastUpdate > 100) { // Update every 100ms for smooth animation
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
