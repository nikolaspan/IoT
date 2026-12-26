
#include <SPI.h>
#include <WiFiNINA.h>

#define TS_ENABLE_SSL
#include <ThingSpeak.h>

// ======================================
// 1. WIFI CONFIGURATION
// ======================================

const char WIFI_SSID[] = "YOUR_WIFI_NAME";
const char WIFI_PASSWORD[] = "YOUR_WIFI_PASSWORD";

// ======================================
// 2. THINGSPEAK CONFIGURATION
// ======================================

const unsigned long CHANNEL_ID = 1234567UL;
const char WRITE_API_KEY[] = "YOUR_WRITE_API_KEY";

WiFiSSLClient client;

// ======================================
// 3. LED PINS
// ======================================

const int RED_LED = 10;
const int YELLOW_LED = 12;
const int GREEN_LED = 11;

// ThingSpeak Field 4:
// RED = 1, YELLOW = 2, GREEN = 3

const int ledPins[3] = {
  RED_LED,
  YELLOW_LED,
  GREEN_LED
};

const int fieldValues[3] = {1, 2, 3};

const char* colorNames[3] = {
  "RED",
  "YELLOW",
  "GREEN"
};

// ======================================
// 4. LIGHT DURATIONS
// ======================================

const unsigned long durations[3] = {
  30000UL,  // RED: 30 seconds
  20000UL,  // YELLOW: 20 seconds
  30000UL   // GREEN: 30 seconds
};

// ======================================
// 5. STATE VARIABLES
// ======================================

int currentState = 0; // Start RED

unsigned long stateStart = 0;
unsigned long lastWiFiAttempt = 0;
unsigned long lastUploadAttempt = 0;

const unsigned long WIFI_RETRY = 15000UL;
const unsigned long UPLOAD_INTERVAL = 20000UL;

bool wifiAttempted = false;
bool uploadAttempted = false;
bool pendingUpload = true;

// ======================================
// 6. ACTIVATE CURRENT LIGHT
// ======================================

void activateLight() {

  // Turn off all LEDs
  digitalWrite(RED_LED, LOW);
  digitalWrite(YELLOW_LED, LOW);
  digitalWrite(GREEN_LED, LOW);

  // Turn on current LED
  digitalWrite(ledPins[currentState], HIGH);

  Serial.print("LIGHT: ");
  Serial.print(colorNames[currentState]);

  Serial.print(" | Field 4 = ");
  Serial.print(fieldValues[currentState]);

  Serial.print(" | Duration: ");
  Serial.print(durations[currentState] / 1000UL);
  Serial.println(" seconds");

  // Mark new state for ThingSpeak
  pendingUpload = true;
}

// ======================================
// 7. CONTINUOUS TRAFFIC LIGHT
// ======================================

void updateTrafficLight() {

  unsigned long now = millis();

  if (now - stateStart >= durations[currentState]) {

    // RED -> YELLOW -> GREEN -> RED
    currentState = (currentState + 1) % 3;

    stateStart = now;

    activateLight();
  }
}

// ======================================
// 8. WIFI CONNECTION
// ======================================

void checkWiFi() {

  if (WiFi.status() == WL_CONNECTED) {
    return;
  }

  unsigned long now = millis();

  if (!wifiAttempted ||
      now - lastWiFiAttempt >= WIFI_RETRY) {

    wifiAttempted = true;
    lastWiFiAttempt = now;

    Serial.println("Connecting to WiFi...");

    WiFi.begin(WIFI_SSID, WIFI_PASSWORD);

    if (WiFi.status() == WL_CONNECTED) {
      Serial.println("WiFi CONNECTED!");
      Serial.print("IP Address: ");
      Serial.println(WiFi.localIP());
    } else {
      Serial.println("WiFi connection failed.");
    }
  }
}

// ======================================
// 9. SEND STATE TO THINGSPEAK
// ======================================

void updateThingSpeak() {

  if (WiFi.status() != WL_CONNECTED) {
    return;
  }

  if (!pendingUpload) {
    return;
  }

  unsigned long now = millis();

  // Respect ThingSpeak rate limits
  if (uploadAttempted &&
      now - lastUploadAttempt < UPLOAD_INTERVAL) {
    return;
  }

  uploadAttempted = true;
  lastUploadAttempt = now;

  int stateToSend = fieldValues[currentState];

  Serial.print("Sending Field 4 = ");
  Serial.println(stateToSend);

  int result = ThingSpeak.writeField(
    CHANNEL_ID,
    4,
    stateToSend,
    WRITE_API_KEY
  );

  if (result == 200) {
    Serial.println("ThingSpeak update successful!");

    // Preserve a new state if it changed
    // while the network request was running.
    if (fieldValues[currentState] == stateToSend) {
      pendingUpload = false;
    }

  } else {
    Serial.print("ThingSpeak error: ");
    Serial.println(result);
  }
}

// ======================================
// 10. SETUP
// ======================================

void setup() {

  Serial.begin(115200);

  pinMode(RED_LED, OUTPUT);
  pinMode(YELLOW_LED, OUTPUT);
  pinMode(GREEN_LED, OUTPUT);

  currentState = 0;
  stateStart = millis();

  ThingSpeak.begin(client);

  activateLight();

  Serial.println("Traffic Light Started!");
}

// ======================================
// 11. MAIN LOOP
// ======================================

void loop() {

  // Update LEDs independently of
  // the ThingSpeak upload interval.
  updateTrafficLight();

  checkWiFi();

  updateTrafficLight();

  updateThingSpeak();

  updateTrafficLight();
}
