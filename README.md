# Wio Terminal Fish Feeder 🐠

<p align="center">
  <img src="https://raw.githubusercontent.com/carroarmato0/fishfeeder/refs/heads/main/screen-main.jpg" width="500" alt="Fish Feeder Main Screen">
</p>

A smart, connected aquarium timer built for the [Seeed Studio Wio Terminal](https://www.seeedstudio.com/Wio-Terminal-p-4509.html). This project provides a delightful visual interface to track when your fish were last fed, integrated seamlessly with Home Assistant via MQTT.

## ✨ Features

### 📅 Preset Feeding Schedules
- Replaces the simple day-based threshold with intuitive, common feeding schedules:
  - **Twice Daily** (12 hours): For active tropical fish, young goldfish.
  - **Daily** (24 hours): Standard for most fish.
  - **Every Other Day** (48 hours): For mature fish or lower metabolism species.
  - **Twice Weekly** (84 hours / 3-4 days): For certain species that tolerate longer intervals.
  - **Weekly** (168 hours / 7 days): Typical for calico goldfish (default).
  - **Custom** (1-30 days): Flexible option for special needs, adjustable in the menu.
- **Default Preset**: Set to `Weekly` (configurable in `src/main.cpp`).

### 🎨 Visual Interface
- **Calico Goldfish**: A custom-drawn goldfish with animated bubbles and swimming food flakes.
- **Dynamic Status**:
  - **Green Background**: Fish are happy (fed recently).
  - **Red Background**: Fish are hungry (threshold exceeded).
- **Time Display**: Shows exactly how long it's been since the last feeding (Days, Hours, Minutes, Seconds) with adaptive granularity.
- **Status Page**: A dedicated screen (accessible via Button B) showing:
  - **Network Status**: WiFi connection, IP Address, Signal Strength (RSSI).
  - **Service Status**: MQTT Broker connection, NTP Synchronization.
  - **Live Updates**: Real-time refresh of all connection states.

### 🏠 Home Assistant Integration
- **Auto-Discovery**: Automatically appears in Home Assistant as "Fish Feeding Timer".
- **Sensors**:
  - `sensor.fish_feeder_elapsed`: Time elapsed since last feeding (in seconds).
  - `binary_sensor.feeding_required`: Alerts when feeding is due.
- **Controls**:
  - `select.fish_feeder_preset`: Choose from predefined feeding schedules (e.g., "Weekly", "Daily").
  - `number.custom_feeding_threshold`: Adjust the custom warning threshold (1-720 hours) remotely. This is active only when the "Custom" preset is selected via the `select` entity.
- **Diagnostics**:
  - Real-time monitoring of WiFi Signal (RSSI), IP Address, SSID, and System Uptime.

### ⚡ Robust Connectivity
- **Non-Blocking**: The UI remains smooth and responsive even if WiFi or MQTT drops.

## 📸 Screenshots

### Main Screen
<img src="https://raw.githubusercontent.com/carroarmato0/fishfeeder/refs/heads/main/screen-main.jpg" width="400" alt="Main Screen">

*The main interface showing the calico goldfish with animated bubbles when fish are happy (green background).*

### Feeding Time
<img src="https://raw.githubusercontent.com/carroarmato0/fishfeeder/refs/heads/main/screen-feeding.jpg" width="400" alt="Feeding Time">

*Red background indicates it's feeding time, with falling food flake animations.*

### Status Page
<img src="https://raw.githubusercontent.com/carroarmato0/fishfeeder/refs/heads/main/screen-status.jpg" width="400" alt="Status Page">

*System status screen showing network connectivity, MQTT broker status, and NTP synchronization.*

### Settings Menu
<img src="https://raw.githubusercontent.com/carroarmato0/fishfeeder/refs/heads/main/screen-settings.jpg" width="400" alt="Settings Menu">

*Preset feeding schedule selection menu with customizable intervals.*
- **Auto-Reconnect**: Automatically attempts to reconnect to WiFi and MQTT if the connection is lost.

## 🛠️ Hardware Required
- **Wio Terminal**: ATSAMD51-based dev board with Realtek RTL8720DN WiFi/BLE.
- **WiFi/MQTT Configuration** (Optional):
    - WiFi is **always enabled** (configured via `secrets.ini`)
    - MQTT is **enabled by default** but can be disabled
    - The device works perfectly offline if WiFi is unavailable
    - To configure:
      - Create and configure `secrets.ini` (see Configuration below)
      - Upload the code
   
   > **⚠️ Known Limitation**: The PubSubClient library blocks for several minutes when trying to connect to an unavailable MQTT broker. Always ensure your broker is running before enabling WiFi, or the device will freeze ~30 seconds after boot.

## ⚙️ Configuration

Before uploading, you need to configure your network credentials.

Before uploading, you need to configure your network credentials using a `secrets.ini` file. This file is git-ignored to keep your credentials safe.

1.  Create a new file named `secrets.ini` in the root of the project (next to `platformio.ini`).
2.  Add your credentials in the following format:

```ini
[env:seeed_wio_terminal]
build_flags =
    '-DWIFI_SSID="Your_WiFi_SSID"'
    '-DWIFI_PASSWORD="Your_WiFi_Password"'
    '-DMQTT_BROKER="mqtt.lan"'
    '-DMQTT_PORT=1883'
    '-DMQTT_USER="your_mqtt_user"'
    '-DMQTT_PASSWORD="your_mqtt_password"'
    '-DDEVICE_NAME="fishfeeder"' ; Optional: Unique name for this device (default: fishfeeder)
    '-DTIMEZONE_HOURS=1' ; Timezone in hours (e.g., 1 for UTC+1, -5 for EST)
    ; Optional: Disable MQTT by uncommenting the line below
    ; '-DENABLE_MQTT=false'
```

3.  Save the file. PlatformIO will automatically load these values during the build process.

## 🚀 How to Build & Upload

This project uses **PlatformIO**.

### Initial Setup (CLI)

```bash
python3 -m venv .venv
source .venv/bin/activate
pip install platformio
```

Then build and upload:

```bash
pio run -e seeed_wio_terminal -t upload
```

### Using VS Code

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
- **Button C (Left)**: Open/Close the **Settings Menu**. Also exits the Settings Menu without resetting the timer.
- **Button B (Middle)**: Open the **Status Page** to view network and system health.
- **Button A (Right)**: **Test Mode** (Simulates a "Hungry" state to check animations and alerts).
- **Joystick Up/Down**: While in the Settings Menu, cycle through the predefined feeding schedule presets.
- **Joystick Left/Right**: While in the Settings Menu and the "Custom" preset is selected, adjust the number of days for the custom threshold.
- **D-Pad Center Button**: While in the Settings Menu, exits to the main screen without resetting the timer.

## 📊 MQTT Topics

The device publishes to the following topics (where `[DEVICE_NAME]` is the configured device name, default `fishfeeder`):
- `[DEVICE_NAME]/elapsed`: Seconds since last fed.
- `[DEVICE_NAME]/feeding_time`: `true` if hungry, `false` if okay.
- `[DEVICE_NAME]/threshold`: Current threshold setting (in hours).
- `[DEVICE_NAME]/preset`: Current active feeding schedule preset (e.g., "Weekly", "Custom").
- `[DEVICE_NAME]/diagnostics`: JSON payload with system health data.

It subscribes to:
- `[DEVICE_NAME]/set_threshold`: Set the custom threshold (payload: integer hours or days, which are converted to hours).
- `[DEVICE_NAME]/set_preset`: Set the active preset (payload: string name, e.g., "Daily", "Custom").

## 🧩 Dependencies

- `LovyanGFX`: For high-performance graphics.
- `rpcWiFi`: For Wio Terminal WiFi connectivity.
- `PubSubClient`: For MQTT communication.

All dependencies are automatically handled by PlatformIO via `platformio.ini`.
