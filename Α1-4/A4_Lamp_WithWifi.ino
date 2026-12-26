
#include <SPI.h>
#include <WiFiNINA.h>

// ====================================
// WIFI SETTINGS
// ====================================

const char WIFI_SSID[] = "nameWIfi";
const char WIFI_PASSWORD[] = "code1234";

// ====================================
// THINGSPEAK SETTINGS
// ====================================

const char WRITE_API_KEY[] = "key1234";

const char SERVER[] = "api.thingspeak.com";
const int HTTPS_PORT = 443;

WiFiSSLClient client;

// ====================================
// LED PINS
// ====================================

const int RED_LED = 10;
const int YELLOW_LED = 11;
const int GREEN_LED = 12;

// Sequence: RED -> GREEN -> YELLOW

const int ledPins[3] = {
  RED_LED, GREEN_LED, YELLOW_LED
};

// ThingSpeak Field 4
// RED = 1
// YELLOW = 2
// GREEN = 3

const int fieldValues[3] = {1, 3, 2};

const char* colorNames[3] = {
  "RED", "GREEN", "YELLOW"
};

// Durations in milliseconds
const unsigned long durations[3] = {
  30000UL,  // RED
  30000UL,  // GREEN
  20000UL   // YELLOW
};
// ====================================
// VARIABLES
// ====================================

int currentState = 0;

unsigned long stateStart = 0;
unsigned long lastWiFiAttempt = 0;
unsigned long lastUploadAttempt = 0;

bool wifiAttempted = false;
bool uploadAttempted = false;
bool pendingUpload = true;

const unsigned long WIFI_RETRY = 15000UL;
const unsigned long UPLOAD_INTERVAL = 20000UL;

// ====================================
// TURN ON CURRENT LIGHT
// ====================================

void activateLight() {

  digitalWrite(RED_LED, LOW);
  digitalWrite(YELLOW_LED, LOW);
  digitalWrite(GREEN_LED, LOW);

  digitalWrite(ledPins[currentState], HIGH);

  Serial.print("LIGHT: ");
  Serial.print(colorNames[currentState]);

  Serial.print(" | Field 4 = ");
  Serial.print(fieldValues[currentState]);

  Serial.print(" | Duration: ");
  Serial.print(durations[currentState] / 1000);
  Serial.println(" seconds");

  pendingUpload = true;
}

// ====================================
// UPDATE TRAFFIC LIGHT
// ====================================

void updateTrafficLight() {

  unsigned long now = millis();

  if (now - stateStart >= durations[currentState]) {

    currentState = (currentState + 1) % 3;
    stateStart = now;

    activateLight();
  }
}

// ====================================
// CONNECT TO WIFI
// ====================================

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
    }
  }
}

// ====================================
// SEND DATA USING HTTPS
// ====================================

bool sendToThingSpeak(int fieldValue) {

  Serial.println("Connecting to ThingSpeak...");

  client.stop();

  if (!client.connect(SERVER, HTTPS_PORT)) {

    Serial.println("HTTPS connection failed!");
    return false;
  }

  client.setTimeout(3000);

  // HTTPS GET request
  client.print("GET /update?field4=");
  client.print(fieldValue);
  client.println(" HTTP/1.1");

  client.println("Host: api.thingspeak.com");

  client.print("THINGSPEAKAPIKEY: ");
  client.println(WRITE_API_KEY);

  client.println("Connection: close");
  client.println();

  // Wait for response
  unsigned long start = millis();

  while (!client.available() &&
         millis() - start < 5000UL) {
    delay(10);
  }

  if (!client.available()) {

    Serial.println("ThingSpeak response timeout");
    client.stop();
    return false;
  }

  // Read HTTP status
  String statusLine = client.readStringUntil('\n');
  statusLine.trim();

  Serial.println(statusLine);

  bool httpOK = statusLine.indexOf(" 200 ") >= 0;

  // Read HTTP headers
  while (client.available() || client.connected()) {

    String line = client.readStringUntil('\n');
    line.trim();

    if (line.length() == 0) {
      break;
    }
  }

  // Read response body
  String response = "";
  unsigned long lastData = millis();

  while (millis() - lastData < 3000UL) {

    while (client.available()) {
      response += (char)client.read();
      lastData = millis();
    }

    if (!client.connected()) {
      break;
    }

    delay(10);
  }

  client.stop();

  response.trim();

  Serial.print("ThingSpeak response: ");
  Serial.println(response);

  // ThingSpeak returns an entry ID > 0
  // when the update succeeds.
  if (httpOK && response.toInt() > 0) {

    Serial.println("ThingSpeak updated!");
    return true;
  }

  Serial.println("ThingSpeak update failed!");
  return false;
}

// ====================================
// UPDATE THINGSPEAK
// ====================================

void updateThingSpeak() {

  if (WiFi.status() != WL_CONNECTED) {
    return;
  }

  if (!pendingUpload) {
    return;
  }

  unsigned long now = millis();

  if (uploadAttempted &&
      now - lastUploadAttempt < UPLOAD_INTERVAL) {
    return;
  }

  uploadAttempted = true;
  lastUploadAttempt = now;

  int stateToSend = fieldValues[currentState];

  Serial.print("Sending Field 4 = ");
  Serial.println(stateToSend);

  bool success = sendToThingSpeak(stateToSend);

  if (success) {
    pendingUpload = false;
  }
}

// ====================================
// SETUP
// ====================================

void setup() {

  Serial.begin(115200);

  pinMode(RED_LED, OUTPUT);
  pinMode(YELLOW_LED, OUTPUT);
  pinMode(GREEN_LED, OUTPUT);

  currentState = 0;
  stateStart = millis();

  activateLight();

  Serial.println("Traffic Light Started!");
}

// ====================================
// LOOP
// ====================================

void loop() {

  updateTrafficLight();

  checkWiFi();

  updateTrafficLight();

  updateThingSpeak();

  updateTrafficLight();
}
