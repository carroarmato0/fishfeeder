# Wio Terminal Fish Feeder Timer 🐠

A smart, connected aquarium timer built for the [Seeed Studio Wio Terminal](https://www.seeedstudio.com/Wio-Terminal-p-4509.html). This project provides a delightful visual interface to track when your fish were last fed, integrated seamlessly with Home Assistant via MQTT.

## ✨ Features

### 🎨 Visual Interface
- **Calico Goldfish**: A custom-drawn goldfish with animated bubbles and swimming food flakes.
- **Dynamic Status**:
  - **Green Background**: Fish are happy (fed recently).
  - **Red Background**: Fish are hungry (threshold exceeded).
- **Time Display**: Shows exactly how long it's been since the last feeding (Days, Hours, Minutes).

### 🏠 Home Assistant Integration
- **Auto-Discovery**: Automatically appears in Home Assistant as "Fish Feeding Timer".
- **Sensors**:
  - `sensor.fish_timer_elapsed`: Time elapsed since last feeding.
  - `binary_sensor.feeding_required`: Alerts when feeding is due.
- **Controls**:
  - `number.fish_feeding_threshold`: Adjust the warning threshold (1-30 days) remotely.
- **Diagnostics**:
  - Real-time monitoring of WiFi Signal (RSSI), IP Address, SSID, and System Uptime.

### ⚡ Robust Connectivity
- **Non-Blocking**: The UI remains smooth and responsive even if WiFi or MQTT drops.
- **Auto-Reconnect**: Automatically attempts to reconnect to WiFi and MQTT if the connection is lost.

## 🛠️ Hardware Required
- **Wio Terminal**: ATSAMD51-based dev board with Realtek RTL8720DN WiFi/BLE.
- **WiFi/MQTT Configuration** (Optional):
   - WiFi and MQTT are **disabled by default** (`ENABLE_WIFI = false` in `src/main.cpp`)
   - The device works perfectly offline as a standalone timer
   - To enable WiFi/MQTT integration:
     - **IMPORTANT**: Start your MQTT broker BEFORE enabling WiFi
     - Change `ENABLE_WIFI` to `true` in `src/main.cpp` (line 11)
     - Configure your WiFi credentials and MQTT broker address
     - Upload the code
   
   > **⚠️ Known Limitation**: The PubSubClient library blocks for several minutes when trying to connect to an unavailable MQTT broker. Always ensure your broker is running before enabling WiFi, or the device will freeze ~30 seconds after boot.

## ⚙️ Configuration

Before uploading, you need to configure your network credentials.

1. Open `src/main.cpp`.
2. Locate the **Configuration** section at the top of the file:

```cpp
// ===== WiFi and MQTT Configuration =====
const bool ENABLE_WIFI = true; // Set to false to disable WiFi/MQTT
const char* WIFI_SSID = "Your_WiFi_SSID";
const char* WIFI_PASSWORD = "Your_WiFi_Password";

const char* MQTT_BROKER = "mqtt.lan"; // IP or Hostname of your MQTT Broker
const int MQTT_PORT = 1883;
const char* MQTT_USER = "your_mqtt_user";
const char* MQTT_PASSWORD = "your_mqtt_password";
```

3. Update these values to match your environment.

## 🚀 How to Build & Upload

This project uses **PlatformIO**.

1. Clone this repository.
2. Open the folder in VS Code with the PlatformIO extension installed.
3. Connect your Wio Terminal via USB.
4. Click **Upload** (Right arrow icon in the bottom toolbar).

## ⚠️ Known Limitations

### Buzzer Hardware Conflict
The Wio Terminal's built-in buzzer (`WIO_BUZZER` pin) was initially implemented to provide audio alerts when feeding was overdue. However, testing revealed a critical hardware/library conflict:

- **Issue**: The Arduino `tone()` function (used for buzzer control) causes the display to go completely black and renders the device unresponsive
- **Root Cause**: PWM signals from the buzzer interfere with the LovyanGFX display library, likely due to shared hardware timers or resources
- **Attempted Solutions**: 
  - Moved buzzer calls after display updates
  - Removed blocking `delay()` calls
  - Used non-blocking tone duration parameter
- **Result**: All approaches resulted in display failure when buzzer was activated
- **Resolution**: Buzzer functionality was completely removed from the codebase

If audio alerts are required, consider using an external piezo buzzer connected to a different GPIO pin, though this may require testing to ensure it doesn't conflict with display operation.

## 🎮 Controls

- **Reset Button (Top Left)**: Press to reset the timer after feeding the fish.
- **Button C (Left)**: Open/Close the **Settings Menu**.
- **Button A (Right)**: **Test Mode** (Simulates a "Hungry" state to check animations and alerts).
- **Joystick Up/Down**: Adjust the feeding threshold (in Days) while in the Settings Menu.

## 📊 MQTT Topics

The device publishes to the following topics:
- `fishtimer/elapsed`: Seconds since last fed.
- `fishtimer/feeding_time`: `true` if hungry, `false` if okay.
- `fishtimer/threshold`: Current threshold setting.
- `fishtimer/diagnostics`: JSON payload with system health data.

It subscribes to:
- `fishtimer/set_threshold`: Set the threshold (payload: integer days).

## 🧩 Dependencies

- `LovyanGFX`: For high-performance graphics.
- `rpcWiFi`: For Wio Terminal WiFi connectivity.
- `PubSubClient`: For MQTT communication.

All dependencies are automatically handled by PlatformIO via `platformio.ini`.
