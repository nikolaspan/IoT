// B.2 - Arduino Nano RP2040 Connect
// Arduino Mbed OS Nano Boards
//only B.2 
// B.2: send the current lamp to our Field 4 and initialize Field 8 of the other team's channel to 0.
#include <Arduino.h>
#include <SPI.h>
#include <WiFiNINA.h>
#include <rtos.h>

// ====================================
// WIFI SETTINGS
// ====================================

const char WIFI_SSID[] = "";
const char WIFI_PASSWORD[] = "";

// ====================================
// THINGSPEAK SETTINGS
// ====================================

const char MY_WRITE_API_KEY[] = "";

const char HOST[] = "api.thingspeak.com";

const unsigned long WRITE_GAP = 16000UL;

// ====================================
// LED CONFIGURATION
// ====================================

// RED    = D10
// GREEN  = D12
// YELLOW = D11

const int ledPins[] = {10, 12, 11};

// ThingSpeak Field 4
// RED = 1
// GREEN = 3
// YELLOW = 2

const int fieldValues[] = {1, 3, 2};

const char* const names[] = {
  "RED", "GREEN", "YELLOW"
};

// Durations in milliseconds

const unsigned long durations[] = {
  30000UL,  // RED
  30000UL,  // GREEN
  20000UL   // YELLOW
};

// ====================================
// THREAD AND STATE VARIABLES
// ====================================

rtos::Thread networkThread(osPriorityBelowNormal, 8192);

rtos::Mutex lightLock;

int currentState = 0;

unsigned long stateStart = 0;
unsigned long revision = 0;

// ====================================
// ACTIVATE CURRENT LIGHT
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
// CONTINUOUS TRAFFIC LIGHT
// ====================================

void updateTrafficLight() {

  if (millis() - stateStart >= durations[currentState]) {

    activateLight((currentState + 1) % 3);
  }
}

// ====================================
// CHECK API KEY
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

    if (!body) {

      if (ch != '\n') {

        if (line.length() < 128) {
          line += (char)ch;
        }

        continue;
      }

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
// B.2 - SEND FIELD 4 AND FIELD 8
// ====================================

bool sendState(bool initializeField8,
               unsigned long& sentRevision) {

  WiFiSSLClient socket;

  if (!socket.connect(HOST, 443)) {

    Serial.println("HTTPS connection failed");

    socket.stop();

    return false;
  }

  // Read the latest traffic light state

  lightLock.lock();

  int state = currentState;
  unsigned long version = revision;

  lightLock.unlock();

  // A.4 - Current traffic light

  String data = "field4=";

  data += fieldValues[state];

  // B.2 - Initialize Field 8 to zero

  if (initializeField8) {

    data += "&field8=0";
  }

  Serial.print(names[state]);
  Serial.print(" | ");
  Serial.println(data);

  // HTTPS POST request

  socket.println("POST /update HTTP/1.0");

  socket.print("Host: ");
  socket.println(HOST);

  socket.print("THINGSPEAKAPIKEY: ");
  socket.println(MY_WRITE_API_KEY);

  socket.println(
    "Content-Type: application/x-www-form-urlencoded"
  );

  socket.print("Content-Length: ");
  socket.println(data.length());

  socket.println("Connection: close");
  socket.println();

  socket.print(data);

  // Read ThingSpeak response

  String entry;

  bool ok = readEntryId(socket, entry);

  socket.stop();

  if (!ok) {
    return false;
  }

  sentRevision = version;

  Serial.print("Entry ID = ");
  Serial.println(entry);

  return true;
}

// ====================================
// NETWORK THREAD
// ====================================

void networkTask() {

  delay(1500);

  if (!WIFI_SSID[0] || !usableKey(MY_WRITE_API_KEY)) {

    Serial.println(
      "Check Wi-Fi settings and MY_WRITE_API_KEY"
    );

    return;
  }

  // B.2 - Field 8 initialization

  bool initializeField8 = true;

  unsigned long sentRevision = 0;
  unsigned long lastAttempt = 0;

  bool attempted = false;

  while (true) {

    // ====================================
    // WIFI CONNECTION
    // ====================================

    if (WiFi.status() != WL_CONNECTED) {

      Serial.println("Connecting to Wi-Fi...");

      WiFi.begin(WIFI_SSID, WIFI_PASSWORD);

      if (WiFi.status() != WL_CONNECTED) {

        delay(15000);
        continue;
      }

      Serial.println("Wi-Fi connected");
    }

    // Check whether the LED state changed

    lightLock.lock();

    bool pending = revision != sentRevision;

    lightLock.unlock();

    // ====================================
    // UPDATE THINGSPEAK
    // ====================================

    if (pending &&
        (!attempted ||
         millis() - lastAttempt >= WRITE_GAP)) {

      if (sendState(initializeField8, sentRevision)) {

        if (initializeField8) {

          Serial.println("B2 OK | My Field 8 = 0");

          initializeField8 = false;
        }

      } else {

        Serial.println(
          "Write unconfirmed. Will retry."
        );
      }

      attempted = true;

      lastAttempt = millis();
    }

    delay(250);
  }
}

// ====================================
// SETUP
// ====================================

void setup() {

  Serial.begin(115200);

  for (int i = 0; i < 3; i++) {

    pinMode(ledPins[i], OUTPUT);
  }

  // Start with RED

  activateLight(0);

  // Start network thread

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