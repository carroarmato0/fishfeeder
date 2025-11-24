#define LGFX_AUTODETECT
#include <LovyanGFX.hpp>

LGFX tft;

// Constants
// Constants
// const unsigned long THRESHOLD_MS = 24 * 60 * 60 * 1000UL; // Removed fixed constant

// State
enum AppState {
    STATE_MAIN,
    STATE_MENU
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

bool isTestMode = false;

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

void setup() {
    Serial.begin(115200);
    
    // Initialize Buttons
    pinMode(BTN_RESET, INPUT_PULLUP);
    pinMode(BTN_MENU, INPUT_PULLUP);
    pinMode(BTN_UP, INPUT_PULLUP);
    pinMode(BTN_DOWN, INPUT_PULLUP);
    pinMode(BTN_TEST, INPUT_PULLUP);

    // Initialize LCD
    tft.init();
    tft.setRotation(1); // Landscape (Flipped)
    tft.fillScreen(TFT_GREEN);
    
    lastFedTime = millis();
    
    // Initial Draw
    drawFish(160, 100, TFT_ORANGE);
    updateMainDisplay(0);
}

unsigned long lastUpdate = 0;

void loop() {
    unsigned long currentMillis = millis();
    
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
