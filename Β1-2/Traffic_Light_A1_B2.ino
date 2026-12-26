/*
  IoT | A.1 to B.2
  Arduino Nano RP2040 Connect

  A.1 / A.2: ThingSpeak Lamp Indicators
  A.3: WiFi connection
  A.4: Traffic Light operation
  B.1: Other channel Field 8 = 0
  B.2: My channel Field 8 = 0
*/

#include <Arduino.h>
#include <SPI.h>
#include <WiFiNINA.h>
#include <rtos.h>
#include <string.h>

// ====================================
// WIFI SETTINGS
// ====================================

const char WIFI_SSID[] = "";
const char WIFI_PASSWORD[] = "";

// ====================================
// THINGSPEAK SETTINGS
// ====================================

const char MY_WRITE_API_KEY[] = "";
const char OTHER_WRITE_API_KEY[] = "";

const unsigned long OTHER_CHANNEL_ID = 0UL;

const char HOST[] = "api.thingspeak.com";

// Minimum time between upload attempts
const unsigned long OWN_GAP = 16000UL;
const unsigned long OTHER_GAP = 20000UL;

// ====================================
// A4 - LED SETTINGS
// ====================================

// Sequence: RED -> GREEN -> YELLOW

const int ledPins[] = {
  10,  // RED
  12,  // GREEN
  11   // YELLOW
};

// ThingSpeak Field 4 values

const int fieldValues[] = {
  1,  // RED
  3,  // GREEN
  2   // YELLOW
};

const char* const names[] = {
  "RED",
  "GREEN",
  "YELLOW"
};

// Durations in milliseconds

const unsigned long durations[] = {
  30000UL,  // RED: 30 seconds
  30000UL,  // GREEN: 30 seconds
  20000UL   // YELLOW: 20 seconds
};

// ====================================
// THREADS AND VARIABLES
// ====================================

// Separate network thread
// Traffic light continues during WiFi operations

rtos::Thread networkThread(osPriorityBelowNormal, 8192);
rtos::Mutex lightLock;

int currentState = 0;

unsigned long stateStart = 0;
unsigned long revision = 0;

// ====================================
// A4 - ACTIVATE LIGHT
// ====================================

void activateLight(int next) {

  lightLock.lock();

  // Turn off all LEDs
  for (int i = 0; i < 3; i++) {
    digitalWrite(ledPins[i], LOW);
  }

  // Turn on selected LED
  digitalWrite(ledPins[next], HIGH);

  currentState = next;
  stateStart = millis();

  ++revision;

  lightLock.unlock();
}

// ====================================
// A4 - UPDATE TRAFFIC LIGHT
// ====================================

void updateTrafficLight() {

  if (millis() - stateStart >= durations[currentState]) {

    activateLight((currentState + 1) % 3);
  }
}

// ====================================
// VALIDATE API KEY
// ====================================

bool usableKey(const char* key) {

  if (!key[0]) {
    return false;
  }

  for (; *key; ++key) {

    if (*key <= ' ' || *key > '~') {
      return false;
    }
  }

  return true;
}

// ====================================
// READ THINGSPEAK RESPONSE
// ====================================

bool readEntryId(WiFiSSLClient& socket, String& entry) {

  unsigned long started = millis();

  bool firstLine = true;
  bool body = false;
  bool complete = false;

  String line;

  entry = "";

  while (millis() - started < 8000UL) {

    if (!socket.available()) {

      if (!socket.connected() && !socket.available()) {

        complete = true;
        break;
      }

      delay(5);
      continue;
    }

    int ch = socket.read();

    if (ch < 0 || ch == '\r') {
      continue;
    }

    // Read HTTP headers
    if (!body) {

      if (ch != '\n') {

        if (line.length() < 128) {
          line += (char)ch;
        }

        continue;
      }

      // Check HTTP status
      if (firstLine) {

        firstLine = false;

        Serial.println(line);

        if (!line.startsWith("HTTP/") ||
            line.indexOf(" 200 ") < 0) {

          return false;
        }

      } else if (line.length() == 0) {

        body = true;

      } else {

        line.toLowerCase();

        if (line.startsWith("transfer-encoding:") &&
            line.indexOf("chunked") >= 0) {

          return false;
        }
      }

      line = "";

    } else {

      // Read response body
      if (ch == '\n') {

        complete = true;
        break;
      }

      if (entry.length() >= 32) {
        return false;
      }

      entry += (char)ch;
    }
  }

  entry.trim();

  if (!complete || !body || !entry.length()) {
    return false;
  }

  // ThingSpeak returns a positive Entry ID
  // when the update succeeds.

  bool positive = false;

  for (unsigned int i = 0; i < entry.length(); i++) {

    if (entry[i] < '0' || entry[i] > '9') {
      return false;
    }

    if (entry[i] != '0') {
      positive = true;
    }
  }

  return positive;
}

// ====================================
// THINGSPEAK VARIABLES
// ====================================

unsigned long sentRevision = 0;

bool b1Done = false;
bool b2Done = false;

// ====================================
// A4 + B1 + B2
// SEND DATA TO THINGSPEAK USING HTTPS
// ====================================

bool sendUpdate(bool other) {

  WiFiSSLClient socket;

  if (!socket.connect(HOST, 443)) {

    Serial.println("HTTPS connection failed");

    socket.stop();

    return false;
  }

  String data;

  unsigned long version = 0;

  // ==================================
  // B1 - OTHER CHANNEL
  // ==================================

  if (other) {

    data = "field8=0";

    Serial.print("B1 | Other channel ");
    Serial.print(OTHER_CHANNEL_ID);

  } else {

    // ================================
    // A4 - MY CHANNEL FIELD 4
    // ================================

    lightLock.lock();

    int state = currentState;

    version = revision;

    lightLock.unlock();

    data = "field4=";
    data += fieldValues[state];

    // ================================
    // B2 - MY CHANNEL FIELD 8
    // ================================

    if (!b2Done) {
      data += "&field8=0";
    }

    Serial.print("A4 | ");
    Serial.print(names[state]);
  }

  Serial.print(" | ");
  Serial.println(data);

  // ==================================
  // HTTPS POST REQUEST
  // ==================================

  socket.println("POST /update HTTP/1.0");

  socket.print("Host: ");
  socket.println(HOST);

  socket.print("THINGSPEAKAPIKEY: ");

  socket.println(
    other ? OTHER_WRITE_API_KEY : MY_WRITE_API_KEY
  );

  socket.println(
    "Content-Type: application/x-www-form-urlencoded"
  );

  socket.print("Content-Length: ");
  socket.println(data.length());

  socket.println("Connection: close");
  socket.println();

  socket.print(data);

  // ==================================
  // CHECK RESPONSE
  // ==================================

  String entry;

  bool ok = readEntryId(socket, entry);

  socket.stop();

  if (!ok) {
    return false;
  }

  Serial.print("Entry ID = ");
  Serial.println(entry);

  // ==================================
  // B1 SUCCESS
  // ==================================

  if (other) {

    b1Done = true;

    Serial.println("B1 OK | Other Field 8 = 0");

  } else {

    sentRevision = version;

    // ================================
    // B2 SUCCESS
    // ================================

    if (!b2Done) {

      b2Done = true;

      Serial.println("B2 OK | My Field 8 = 0");
    }
  }

  return true;
}

// ====================================
// NETWORK THREAD
// ====================================

void networkTask() {

  delay(1500);

  // Validate settings

  if (!WIFI_SSID[0] || !usableKey(MY_WRITE_API_KEY)) {

    Serial.println("Check WIFI_SSID and MY_WRITE_API_KEY");

    return;
  }

  // Check other channel settings

  bool allowOther =
    OTHER_CHANNEL_ID != 0 &&
    usableKey(OTHER_WRITE_API_KEY) &&
    strcmp(MY_WRITE_API_KEY, OTHER_WRITE_API_KEY) != 0;

  if (!allowOther) {

    Serial.println(
      "B1 disabled | Check other ID and distinct Write API Key"
    );
  }

  unsigned long lastOwn = 0;
  unsigned long lastOther = 0;

  bool ownAttempted = false;

  unsigned int otherAttempts = 0;

  bool reported = false;

  while (true) {

    // ==================================
    // A3 - WIFI CONNECTION
    // ==================================

    if (WiFi.status() != WL_CONNECTED) {

      Serial.println("Connecting to Wi-Fi...");

      WiFi.begin(WIFI_SSID, WIFI_PASSWORD);

      if (WiFi.status() != WL_CONNECTED) {

        delay(15000);
        continue;
      }

      Serial.println("Wi-Fi connected");
    }

    // ==================================
    // CHECK IF LIGHT HAS CHANGED
    // ==================================

    lightLock.lock();

    bool pending = revision != sentRevision;

    lightLock.unlock();

    // ==================================
    // A4 + B2 - UPDATE MY CHANNEL
    // ==================================

    if (pending &&
        (!ownAttempted || millis() - lastOwn >= OWN_GAP)) {

      if (!sendUpdate(false)) {

        Serial.println(
          "Own channel unconfirmed | Will retry"
        );
      }

      ownAttempted = true;

      lastOwn = millis();
    }

    // ==================================
    // B1 - UPDATE OTHER CHANNEL
    // ==================================

    // Maximum 3 attempts per boot

    if (allowOther &&
        !b1Done &&
        otherAttempts < 3 &&
        (otherAttempts == 0 ||
         millis() - lastOther >= OTHER_GAP) &&
        WiFi.status() == WL_CONNECTED) {

      ++otherAttempts;

      if (!sendUpdate(true)) {

        if (otherAttempts == 3) {

          Serial.println(
            "B1 unconfirmed | Check other channel before reset"
          );

        } else {

          Serial.println(
            "B1 unconfirmed | Will retry"
          );
        }
      }

      lastOther = millis();
    }

    // ==================================
    // B1 AND B2 COMPLETED
    // ==================================

    if (b1Done && b2Done && !reported) {

      Serial.println(
        "B1 + B2 OK | Both writes confirmed"
      );

      reported = true;
    }

    delay(250);
  }
}

// ====================================
// SETUP
// ====================================

void setup() {

  Serial.begin(115200);

  // Initialize LED pins

  for (int i = 0; i < 3; i++) {

    pinMode(ledPins[i], OUTPUT);
  }

  // Start with RED

  activateLight(0);

  // Start independent network thread

  if (networkThread.start(networkTask) != osOK) {

    Serial.println(
      "Network thread failed. Local LEDs only."
    );
  }
}

// ====================================
// MAIN LOOP
// ====================================

void loop() {

  updateTrafficLight();

  delay(5);
}