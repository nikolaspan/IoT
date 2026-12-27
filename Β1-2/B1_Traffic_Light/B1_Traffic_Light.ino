/*
  IoT | B.1 | Arduino Nano RP2040 Connect (Arduino Mbed OS Nano Boards)
  A.4: send the current lamp to our Field 4.
  B.1: initialize Field 8 of the other team's channel to 0.
  Requires WiFiNINA. No ThingSpeak.h. Keep a blank copy for submission.

  Other team / channel name for the report: ____________________________
  Use only a channel you have permission to update.
*/

#include <Arduino.h>
#include <SPI.h>
#include <WiFiNINA.h>
#include <rtos.h>
#include <string.h>

// Fill these in locally.
// Remove secrets before sharing or committing.

const char WIFI_SSID[]           = "";
const char WIFI_PASSWORD[]       = "";

const char MY_WRITE_API_KEY[]    = "";
const char OTHER_WRITE_API_KEY[] = "";//TEAM B's Write API Key

const unsigned long OTHER_CHANNEL_ID = 0UL; //TEAM B's channel ID

// The Write API Key determines the actual
// destination of each POST.

const char HOST[] = "api.thingspeak.com";

const unsigned long RETRY_MS = 20000UL;
const unsigned int MAX_B1_ATTEMPTS = 3;

// ====================================
// A.4 - LED CONFIGURATION
// ====================================

const int RED_LED = 10;
const int GREEN_LED = 12;
const int YELLOW_LED = 11;

// Sequence: RED -> GREEN -> YELLOW

const int ledPins[] = {
  RED_LED, GREEN_LED, YELLOW_LED
};

// ThingSpeak Field 4
// RED = 1
// GREEN = 3
// YELLOW = 2

const int fieldValues[] = {1, 3, 2};

const char* const colorNames[] = {
  "RED", "GREEN", "YELLOW"
};

const unsigned long durations[] = {
  30000UL,  // RED: 30 seconds
  30000UL,  // GREEN: 30 seconds
  20000UL   // YELLOW: 20 seconds
};

// ====================================
// THREAD AND STATE VARIABLES
// ====================================

// Only the network thread touches WiFiNINA.
// The LEDs keep running even while Wi-Fi,
// DNS or TLS is waiting for a response.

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
  for (int i = 0; i < 3; ++i) {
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

// Reject empty keys, spaces and
// control characters in the HTTP header.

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

// /update returns a plain decimal entry ID.
// HTTP/1.0 requests a close-delimited response.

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

  for (unsigned int i = 0; i < entry.length(); ++i) {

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
// SEND DATA TO THINGSPEAK USING HTTPS
// ====================================

// Each call writes exactly one field,
// with the key for that channel.

bool writeFieldHTTPS(const char* key, int field, int value) {

  WiFiSSLClient socket;

  if (!socket.connect(HOST, 443)) {

    Serial.println("HTTPS connection failed");

    socket.stop();

    return false;
  }

  String data = "field";

  data += field;
  data += '=';
  data += value;

  // HTTPS POST request

  socket.println("POST /update HTTP/1.0");

  socket.print("Host: ");
  socket.println(HOST);

  socket.print("THINGSPEAKAPIKEY: ");
  socket.println(key);

  socket.println(
    "Content-Type: application/x-www-form-urlencoded"
  );

  socket.print("Content-Length: ");
  socket.println(data.length());

  socket.println("Connection: close");
  socket.println();

  socket.print(data);

  String entry;

  bool accepted = readEntryId(socket, entry);

  socket.stop();

  if (accepted) {

    Serial.print("Entry ID = ");
    Serial.println(entry);

  } else {

    Serial.println(
      "No positive entry ID. Check key, Wi-Fi and write interval."
    );
  }

  return accepted;
}

// ====================================
// NETWORK THREAD
// ====================================

void networkTask() {

  // Allow Serial Monitor to open.
  // LEDs are already running.

  delay(1500);

  if (!WIFI_SSID[0] || !usableKey(MY_WRITE_API_KEY)) {

    Serial.println(
      "Set WIFI_SSID, WIFI_PASSWORD and MY_WRITE_API_KEY."
    );

    return;
  }

  // Check configuration of the other channel

  bool b1Pending =
    OTHER_CHANNEL_ID != 0 &&
    usableKey(OTHER_WRITE_API_KEY) &&
    strcmp(MY_WRITE_API_KEY, OTHER_WRITE_API_KEY) != 0;

  if (!b1Pending) {

    Serial.println(
      "B1 disabled: set OTHER_CHANNEL_ID and a different OTHER_WRITE_API_KEY."
    );
  }

  unsigned long sentRevision = 0;

  unsigned long lastOwn = 0;
  unsigned long lastOther = 0;

  bool ownAttempted = false;

  unsigned int otherAttempts = 0;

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

    // Read current traffic light state

    lightLock.lock();

    const int state = currentState;
    const unsigned long version = revision;

    lightLock.unlock();

    // ====================================
    // A.4 - UPDATE MY CHANNEL FIELD 4
    // ====================================

    if (version != sentRevision &&
        (!ownAttempted ||
         millis() - lastOwn >= RETRY_MS)) {

      ownAttempted = true;

      lastOwn = millis();

      Serial.print("A4 | ");
      Serial.print(colorNames[state]);

      Serial.print(" | Field 4 = ");
      Serial.println(fieldValues[state]);

      if (writeFieldHTTPS(
            MY_WRITE_API_KEY,
            4,
            fieldValues[state])) {

        sentRevision = version;
      }
    }

    // ====================================
    // B.1 - UPDATE OTHER CHANNEL FIELD 8
    // ====================================

    // Initialize the other channel once
    // per boot without continuously resetting
    // the other team's later commands.

    if (b1Pending &&
        WiFi.status() == WL_CONNECTED &&
        (otherAttempts == 0 ||
         millis() - lastOther >= RETRY_MS)) {

      ++otherAttempts;

      Serial.print("B1 | Target channel ID = ");
      Serial.println(OTHER_CHANNEL_ID);

      // Send value 0 to Field 8

      if (writeFieldHTTPS(
            OTHER_WRITE_API_KEY,
            8,
            0)) {

        b1Pending = false;

        Serial.println("B1 OK | Other Field 8 = 0");

      } else if (otherAttempts >= MAX_B1_ATTEMPTS) {

        b1Pending = false;

        Serial.println(
          "B1 unconfirmed after 3 attempts. Check other channel before reset."
        );

      } else {

        Serial.println(
          "B1 unconfirmed. Retrying in 20 s or later."
        );
      }

      lastOther = millis();
    }

    delay(250);
  }
}

// ====================================
// SETUP
// ====================================

void setup() {

  Serial.begin(115200);

  for (int i = 0; i < 3; ++i) {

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