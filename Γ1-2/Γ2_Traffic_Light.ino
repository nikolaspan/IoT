/*
========================================================
 Γ.2 - ΑΥΤΟΜΑΤΗ ΛΕΙΤΟΥΡΓΙΑ ΦΩΤΕΙΝΟΥ ΣΗΜΑΤΟΔΟΤΗ
 Arduino Nano RP2040 Connect
========================================================


 . Αυτόματη λειτουργία Γ.2:
     Μετά από 10 λεπτά ενεργοποιείται το Field 8 = 1.
     Ο σηματοδότης παραμένει πορτοκαλί για 1 λεπτό.
     Στη συνέχεια γίνεται Field 8 = 0.
     Ο σηματοδότης επιστρέφει στο κόκκινο.

========================================================
*/

// ====================================
// LIBRARIES
// ====================================

#include <Arduino.h>
#include <SPI.h>
#include <WiFiNINA.h>
#include <rtos.h>
#include <ctype.h>
#include <string.h>
#include <stdlib.h>

// ====================================
// WIFI SETTINGS
// ====================================

const char WIFI_SSID[] = "";
const char WIFI_PASSWORD[] = "";

// ====================================
// THINGSPEAK SETTINGS
// ====================================

const unsigned long MY_CHANNEL_ID = 3551637UL;

const char MY_READ_API_KEY[] = "";
const char MY_WRITE_API_KEY[] = "";

const char HOST[] = "api.thingspeak.com";

// ====================================
// A4 - LED SETTINGS
// ====================================

// Sequence: RED -> GREEN -> YELLOW

const int pinsLED[] = {
  10,  // RED
  12,  // GREEN
  11   // YELLOW
};

// ThingSpeak Field 4 values

const int codes[] = {
  1,  // RED
  3,  // GREEN
  2   // YELLOW
};

// Durations in milliseconds

const unsigned long durations[] = {
  30000UL,  // RED - 30 seconds
  30000UL,  // GREEN - 30 seconds
  20000UL   // YELLOW - 20 seconds
};

// ====================================
// THREADS AND SHARED VARIABLES
// ====================================

// Ξεχωριστό νήμα για την επικοινωνία
// με το WiFi και το ThingSpeak.

rtos::Thread networkThread(osPriorityBelowNormal, 8192);

rtos::Mutex lockLED;

// Κατάσταση λειτουργίας σηματοδότη

bool holdOrange = false;

int phase = 0;

unsigned long started = 0;
unsigned long revision = 0;

// ====================================
// A4 - ACTIVATE LIGHT
// ====================================

// Απενεργοποιεί όλα τα LED και ενεργοποιεί
// μόνο το επιλεγμένο LED.

void showLight(int next) {

  for (int i = 0; i < 3; ++i) {
    digitalWrite(pinsLED[i], LOW);
  }

  digitalWrite(pinsLED[next], HIGH);

  phase = next;
  started = millis();

  ++revision;
}

// ====================================
// G2 - AUTOMATIC EMERGENCY SETTINGS
// ====================================

// Αυτόματη ενεργοποίηση κάθε 10 λεπτά

const unsigned long PERIOD_MS = 600000UL;

// Διάρκεια ενεργοποίησης 1 λεπτό

const unsigned long HOLD_MS = 60000UL;

// Ελάχιστο διάστημα μεταξύ εγγραφών

const unsigned long WRITE_GAP = 16000UL;

// Χρόνος έναρξης περιόδου

unsigned long periodBase = 0;

// Αυτόματη ενεργοποίηση Γ.2

bool timedHold = false;

// Εξωτερική ενεργοποίηση Γ.1

bool manualHold = false;

// ====================================
// G1 + G2 - EMERGENCY CONTROL
// ====================================

// Το πορτοκαλί παραμένει ενεργό όταν υπάρχει
// χειροκίνητη ή αυτόματη εντολή.

void applyHoldLocked() {

  const bool active = manualHold || timedHold;

  if (active == holdOrange) {
    return;
  }

  holdOrange = active;

  // Ενεργοποίηση πορτοκαλί ή επιστροφή στο κόκκινο

  showLight(active ? 2 : 0);
}

// ====================================
// G1 - MANUAL EMERGENCY STOP
// ====================================

// Διαχείριση εξωτερικής εντολής από το ThingSpeak.

void setManual(bool active) {

  lockLED.lock();

  bool changed = active != manualHold;

  manualHold = active;

  applyHoldLocked();

  lockLED.unlock();

  if (changed) {

    Serial.println(
      active
      ? "G1 | HOLD YELLOW"
      : "G1 | MANUAL HOLD CLEARED"
    );
  }
}

// ====================================
// A4 + G2 - TRAFFIC LIGHT TIMER
// ====================================

// Η συνάρτηση εκτελείται ανεξάρτητα
// από τη σύνδεση στο Internet.

void tickLights() {

  lockLED.lock();

  const unsigned long now = millis();

  const bool previous = timedHold;

  // ==================================
  // G2 - START AFTER 10 MINUTES
  // ==================================

  if (now - periodBase >= PERIOD_MS) {

    periodBase += PERIOD_MS;

    timedHold = true;
  }

  // ==================================
  // G2 - STOP AFTER 1 MINUTE
  // ==================================

  if (timedHold &&
      now - periodBase >= HOLD_MS) {

    timedHold = false;
  }

  // Έλεγχος αυτόματης και χειροκίνητης εντολής

  applyHoldLocked();

  // ==================================
  // A4 - NORMAL TRAFFIC LIGHT
  // ==================================

  if (!holdOrange &&
      millis() - started >= durations[phase]) {

    showLight((phase + 1) % 3);
  }

  const bool current = timedHold;
  const bool external = manualHold;

  lockLED.unlock();

  // ==================================
  // G2 - SERIAL MONITOR MESSAGES
  // ==================================

  if (!previous && current) {

    Serial.println("G2 | START | YELLOW 60 s");
  }

  if (previous && !current) {

    Serial.println(
      external
      ? "G2 | END | MANUAL HOLD"
      : "G2 | END | RESUME RED"
    );
  }
}

// ====================================
// READ BYTE WITH TIMEOUT
// ====================================

// Ανάγνωση δεδομένων από τον HTTPS server.
//
// -1 = η σύνδεση έκλεισε
// -2 = timeout

int readByteTimed(
  WiFiSSLClient& socket,
  unsigned long start
) {

  while (millis() - start < 10000UL) {

    if (socket.available()) {

      int ch = socket.read();

      if (ch >= 0) {
        return ch;
      }

    } else if (!socket.connected() &&
               !socket.available()) {

      return -1;
    }

    delay(5);
  }

  return -2;
}

// ====================================
// READ HTTP LINE
// ====================================

// Ανάγνωση μιας γραμμής HTTP.

bool readHttpLine(
  WiFiSSLClient& socket,
  unsigned long start,
  String& line
) {

  line = "";

  while (true) {

    int ch = readByteTimed(socket, start);

    if (ch < 0) {

      Serial.println(
        ch == -2
        ? "Timeout waiting for HTTP line"
        : "Incomplete HTTP line"
      );

      return false;
    }

    if (ch == '\n') {
      return true;
    }

    if (ch != '\r' && line.length() < 192) {

      line += (char)ch;
    }
  }
}

// ====================================
// READ HTTP RESPONSE BODY
// ====================================

// Ανάγνωση της απάντησης του ThingSpeak.

bool readBody(
  WiFiSSLClient& socket,
  String& body
) {

  const unsigned long start = millis();

  String line;

  body = "";

  // ==================================
  // CHECK HTTP STATUS
  // ==================================

  if (!readHttpLine(socket, start, line)) {
    return false;
  }

  const char* p = strchr(line.c_str(), ' ');

  if (!line.startsWith("HTTP/") || !p) {

    Serial.println("Missing HTTP status");

    return false;
  }

  int status = atoi(p + 1);

  Serial.print("HTTP ");
  Serial.println(status);

  if (status != 200) {
    return false;
  }

  // ==================================
  // READ HTTP HEADERS
  // ==================================

  long length = -1;

  bool chunked = false;

  while (true) {

    if (!readHttpLine(socket, start, line)) {
      return false;
    }

    if (line.length() == 0) {
      break;
    }

    line.toLowerCase();

    // Έλεγχος μεγέθους απάντησης

    if (line.startsWith("content-length:")) {

      char* end = nullptr;

      const char* value = line.c_str() + 15;

      length = strtol(value, &end, 10);

      if (end == value || *end || length < 0) {
        return false;
      }
    }

    // Έλεγχος τμηματικής μεταφοράς δεδομένων

    if (line.startsWith("transfer-encoding:") &&
        line.indexOf("chunked") >= 0) {

      chunked = true;
    }
  }

  // ==================================
  // READ RESPONSE DATA
  // ==================================

  do {

    if (chunked) {

      if (!readHttpLine(socket, start, line)) {
        return false;
      }

      char* end = nullptr;

      length = strtol(line.c_str(), &end, 16);

      if (end == line.c_str() ||
          (*end && *end != ';') ||
          length < 0) {

        return false;
      }

      if (length == 0) {
        break;
      }
    }

    // Περιορισμός μεγέθους απάντησης

    if (length > 512) {

      Serial.println("Unexpected response size");

      return false;
    }

    for (long i = 0; length < 0 || i < length; ++i) {

      int ch = readByteTimed(socket, start);

      if (length < 0 && (ch == -1 || ch == '\n')) {
        break;
      }

      if (ch < 0 || body.length() >= 512) {

        Serial.println(
          ch == -2
          ? "Body timeout"
          : "Invalid body length"
        );

        return false;
      }

      body += (char)ch;
    }

    if (chunked &&
        (!readHttpLine(socket, start, line) ||
         line.length())) {

      return false;
    }

  } while (chunked);

  body.trim();

  return true;
}

// ====================================
// VALIDATE API KEY
// ====================================

// Έλεγχος για κενά ή μη έγκυρους χαρακτήρες.

bool usableKey(const char* key) {

  if (!key[0]) {
    return false;
  }

  for (; *key; ++key) {

    if (!isalnum((unsigned char)*key)) {
      return false;
    }
  }

  return true;
}

// ====================================
// G2 - READ JSON VALUES
// ====================================

// Εντοπισμός συγκεκριμένου πεδίου
// στην απάντηση JSON του ThingSpeak.

const char* jsonValue(
  const char* json,
  const char* name
) {

  const char* p = strstr(json, name);

  if (!p) {
    return nullptr;
  }

  p += strlen(name);

  while (isspace((unsigned char)*p)) {
    ++p;
  }

  if (*p != ':') {
    return nullptr;
  }

  ++p;

  while (isspace((unsigned char)*p)) {
    ++p;
  }

  return p;
}

// ====================================
// CHECK JSON VALUE
// ====================================

// Έλεγχος ολοκλήρωσης αριθμητικής τιμής.

bool endOfValue(const char* p) {

  while (isspace((unsigned char)*p)) {
    ++p;
  }

  return *p == ',' || *p == '}';
}

// ====================================
// G1 + G2 - PARSE FIELD 8
// ====================================

// Ανάγνωση της τιμής Field 8 και του Entry ID.
//
// Το Entry ID χρησιμοποιείται για να διακρίνουμε
// την αυτόματη εγγραφή από εξωτερική εντολή.

int parseField8(
  const String& body,
  unsigned long& entry
) {

  entry = 0;

  if (!body.length() ||
      body == "{}" ||
      body == "null") {

    return -2;
  }

  if (body[0] != '{' ||
      body[body.length() - 1] != '}') {

    return -1;
  }

  // Εντοπισμός Entry ID και Field 8

  const char* id =
    jsonValue(body.c_str(), "\"entry_id\"");

  const char* val =
    jsonValue(body.c_str(), "\"field8\"");

  if (!id || !val ||
      !isdigit((unsigned char)*id)) {

    return -1;
  }

  char* end = nullptr;

  unsigned long n = strtoul(id, &end, 10);

  if (!n || !endOfValue(end)) {
    return -1;
  }

  // Έλεγχος τιμής 0 ή 1

  const bool quoted = *val == '"';

  if (quoted) {
    ++val;
  }

  if (*val != '0' && *val != '1') {
    return -1;
  }

  int cmd = *val++ - '0';

  if (quoted && *val++ != '"') {
    return -1;
  }

  if (!endOfValue(val)) {
    return -1;
  }

  entry = n;

  return cmd;
}

// ====================================
// G1 - READ FIELD 8 FROM THINGSPEAK
// ====================================

// Αποστολή HTTPS GET request για την ανάγνωση
// της τελευταίας εγγραφής του Field 8.

int readCommand(unsigned long& entry) {

  WiFiSSLClient client;

  Serial.print("READ F8 | ");

  if (!client.connect(HOST, 443)) {

    Serial.println("HTTPS connection failed");

    client.stop();

    return -1;
  }

  // Δημιουργία GET request

  client.print("GET /channels/");
  client.print(MY_CHANNEL_ID);
  client.print("/fields/8/last.json");

  if (MY_READ_API_KEY[0]) {

    client.print("?api_key=");
    client.print(MY_READ_API_KEY);
  }

  client.println(" HTTP/1.0");
  client.println("Host: api.thingspeak.com");
  client.println("Connection: close");
  client.println();

  // Ανάγνωση απάντησης

  String body;

  bool ok = readBody(client, body);

  client.stop();

  if (!ok) {
    return -1;
  }

  int command = parseField8(body, entry);

  // Εμφάνιση αποτελέσματος

  if (command >= 0) {

    Serial.print("G1 | Field 8 = ");
    Serial.print(command);

    Serial.print(" | Entry ID = ");
    Serial.println(entry);

  } else {

    Serial.println(
      "READ | Empty or invalid sample. Keeping state."
    );
  }

  return command;
}

// ====================================
// A4 + B2 + G2 - WRITE TO THINGSPEAK
// ====================================

// Αποστολή της κατάστασης του σηματοδότη
// και της εντολής Field 8 όταν απαιτείται.

bool writeState(
  int code,
  int command,
  unsigned long& written
) {

  String data = "field4=";

  data += code;

  // Προσθήκη Field 8 μόνο όταν απαιτείται

  if (command >= 0) {

    data += "&field8=";
    data += command;
  }

  WiFiSSLClient client;

  Serial.print("WRITE | ");
  Serial.print(data);
  Serial.print(" | ");

  // Σύνδεση με το ThingSpeak

  if (!client.connect(HOST, 443)) {

    Serial.println("HTTPS connection failed");

    client.stop();

    return false;
  }

  // Δημιουργία HTTPS POST request

  client.println("POST /update HTTP/1.0");

  client.println("Host: api.thingspeak.com");

  client.print("THINGSPEAKAPIKEY: ");
  client.println(MY_WRITE_API_KEY);

  client.println(
    "Content-Type: application/x-www-form-urlencoded"
  );

  client.print("Content-Length: ");
  client.println(data.length());

  client.println("Connection: close");
  client.println();

  client.print(data);

  // Έλεγχος απάντησης

  String body;

  bool ok = readBody(client, body);

  client.stop();

  if (!ok) {
    return false;
  }

  // Το ThingSpeak επιστρέφει 0 όταν
  // η εγγραφή αποτυγχάνει.

  if (body == "0") {

    Serial.println(
      "WRITE | 0 = rejected. Check write interval and Write API Key"
    );

    return false;
  }

  // Έλεγχος θετικού Entry ID

  bool positive = false;

  for (unsigned i = 0; i < body.length(); ++i) {

    if (body[i] < '0' || body[i] > '9') {

      Serial.println("WRITE | Invalid entry ID");

      return false;
    }

    if (body[i] != '0') {
      positive = true;
    }
  }

  if (!positive) {

    Serial.println("WRITE | No positive entry ID");

    return false;
  }

  // Αποθήκευση Entry ID επιτυχημένης εγγραφής

  written = strtoul(body.c_str(), nullptr, 10);

  Serial.print("Entry ID = ");
  Serial.println(body);

  Serial.print("OK | ");
  Serial.println(data);

  return true;
}

// ====================================
// NETWORK THREAD
// ====================================

// Ανεξάρτητη διαχείριση WiFi,
// ανάγνωσης και εγγραφής ThingSpeak.

void networkTask() {

  delay(1500);

  Serial.println(
    "=== G2 | Nano RP2040 Connect ==="
  );

  // ==================================
  // VALIDATE SETTINGS
  // ==================================

  if (!WIFI_SSID[0]) {

    Serial.println(
      "CONFIG | Missing WIFI_SSID. Local LEDs only."
    );

    return;
  }

  const bool canRead =
    MY_CHANNEL_ID != 0 &&
    (!MY_READ_API_KEY[0] ||
     usableKey(MY_READ_API_KEY));

  const bool canWrite =
    usableKey(MY_WRITE_API_KEY);

  if (!canRead) {

    Serial.println(
      "CONFIG | Check MY_CHANNEL_ID and MY_READ_API_KEY"
    );
  }

  if (!canWrite) {

    Serial.println(
      "CONFIG | Check MY_WRITE_API_KEY"
    );
  }

  if (!canRead && !canWrite) {
    return;
  }

  if (canRead && !MY_READ_API_KEY[0]) {

    Serial.println("READ | Public channel mode");
  }

  if (canWrite &&
      strcmp(MY_READ_API_KEY, MY_WRITE_API_KEY) == 0) {

    Serial.println(
      "CONFIG | Read and Write API Keys should differ"
    );
  }

  // ==================================
  // NETWORK VARIABLES
  // ==================================

  bool firstRead = true;
  bool firstWrite = true;
  bool init8 = true;

  unsigned long lastRead = 0;
  unsigned long lastWrite = 0;
  unsigned long sent = 0;

  int cmd = -1;

  // ==================================
  // G2 - AUTOMATIC ENTRY VARIABLES
  // ==================================

  unsigned long autoEntry = 0;
  unsigned long lastEntry = 0;

  bool seenTimer = false;
  bool autoSuppressed = false;

  unsigned long lastWindow = 0;

  // ==================================
  // MAIN NETWORK LOOP
  // ==================================

  while (true) {

    // ==================================
    // A3 - WIFI CONNECTION
    // ==================================

    if (WiFi.status() != WL_CONNECTED) {

      Serial.println("WiFi | Connecting");

      WiFi.begin(WIFI_SSID, WIFI_PASSWORD);

      firstRead = true;

      if (WiFi.status() != WL_CONNECTED) {

        delay(10000);

        continue;
      }
    }

    // ==================================
    // G2 - CHECK TIMER STATE
    // ==================================

    lockLED.lock();

    bool window = timedHold;

    unsigned long base = periodBase;

    lockLED.unlock();

    // Έναρξη νέας περιόδου

    if (base != lastWindow) {

      autoSuppressed = false;

      lastWindow = base;
    }

    bool boundary = window != seenTimer;

    seenTimer = window;

    // Έλεγχος επιτρεπόμενου χρόνου εγγραφής

    bool due =
      firstWrite ||
      millis() - lastWrite >= WRITE_GAP;

    bool checkChange =
      due &&
      ((window && !autoEntry && !autoSuppressed) ||
       (!window && autoEntry) ||
       init8);

    bool fresh = false;

    // ==================================
    // G1 - READ FIELD 8
    // ==================================

    if (canRead &&
        (firstRead ||
         boundary ||
         millis() - lastRead >= 5000UL ||
         (checkChange &&
          millis() - lastRead >= 1500UL))) {

      cmd = readCommand(lastEntry);

      lastRead = millis();

      firstRead = false;

      fresh = true;

      // Έλεγχος έγκυρης εντολής

      if (cmd == 0 || cmd == 1) {

        if (cmd == 1) {
          init8 = false;
        }

        // Αγνόηση παλαιότερης εγγραφής

        if (autoEntry &&
            lastEntry < autoEntry) {

          cmd = -1;

        } else if (autoEntry &&
                   lastEntry == autoEntry &&
                   cmd == 1) {

          // Πρόκειται για τη δική μας αυτόματη
          // ενεργοποίηση του Γ.2.
          // Δεν ενεργοποιούμε μόνιμο manualHold.

        } else {

          // Νεότερη εξωτερική εντολή

          if (window &&
              (autoEntry || cmd == 1)) {

            autoSuppressed = true;
          }

          autoEntry = 0;

          setManual(cmd == 1);
        }
      }
    }

    // ==================================
    // READ CURRENT TRAFFIC LIGHT STATE
    // ==================================

    lockLED.lock();

    unsigned long version = revision;

    int code = codes[phase];

    bool changed =
      timedHold != window ||
      periodBase != base;

    unsigned long elapsed =
      millis() - periodBase;

    bool manual = manualHold;

    lockLED.unlock();

    if (changed) {
      continue;
    }

    // ==================================
    // B2 + G2 - FIELD 8 CONTROL
    // ==================================

    // -1 σημαίνει ότι δεν αλλάζουμε το Field 8.

    int command = -1;

    if (fresh && !manual && due) {

      // ==================================
      // G2 - ENABLE EMERGENCY STOP
      // ==================================

      if (window &&
          !autoSuppressed &&
          !autoEntry &&
          cmd == 0 &&
          elapsed + WRITE_GAP < HOLD_MS) {

        command = 1;

      // ==================================
      // G2 - DISABLE EMERGENCY STOP
      // ==================================

      } else if (!window &&
                 autoEntry &&
                 cmd == 1 &&
                 lastEntry == autoEntry) {

        command = 0;

      // ==================================
      // B2 - INITIALIZE FIELD 8
      // ==================================

      } else if (!window &&
                 init8 &&
                 (cmd == 0 || cmd == -2)) {

        command = 0;
      }
    }

    // ==================================
    // THINGSPEAK WRITE RATE CONTROL
    // ==================================

    // Αποφεύγουμε εγγραφή του Field 4 λίγο πριν
    // την έναρξη της αυτόματης ειδοποίησης,
    // ώστε να υπάρχει διαθέσιμη εγγραφή για το Γ.2.

    bool reserve =
      !manual &&
      canRead &&
      !window &&
      elapsed + WRITE_GAP + 1500UL >= PERIOD_MS;

    bool waiting =
      canRead &&
      !manual &&
      !autoSuppressed &&
      ((window &&
        !autoEntry &&
        cmd == 0 &&
        elapsed + WRITE_GAP < HOLD_MS) ||
       (!window && autoEntry != 0));

    // ==================================
    // SEND CURRENT STATE TO THINGSPEAK
    // ==================================

    if (canWrite &&
        due &&
        (command >= 0 ||
         (version != sent &&
          !reserve &&
          !waiting))) {

      unsigned long written = 0;

      if (writeState(code, command, written)) {

        sent = version;

        // Αποθήκευση του Entry ID της
        // αυτόματης ενεργοποίησης.

        if (command >= 0) {

          init8 = false;

          autoEntry =
            command == 1 ? written : 0;

          firstRead = true;
        }

      } else {

        // Αποτυχία εγγραφής.
        // Νέα προσπάθεια μετά από νέα ανάγνωση.

        Serial.println(
          "WRITE | Unconfirmed. Will retry after a fresh read."
        );

        firstRead = true;
      }

      lastWrite = millis();

      firstWrite = false;
    }

    delay(100);
  }
}

// ====================================
// SETUP
// ====================================

// Αρχικοποίηση Arduino και εκκίνηση
// του σηματοδότη με κόκκινη ένδειξη.

void setup() {

  Serial.begin(115200);

  // Initialize LED pins

  for (int i = 0; i < 3; ++i) {

    pinMode(pinsLED[i], OUTPUT);
  }

  lockLED.lock();

  // Έναρξη χρονομέτρησης του Γ.2

  periodBase = millis();

  // Αρχική κατάσταση RED

  showLight(0);

  lockLED.unlock();

  // Εκκίνηση ανεξάρτητου νήματος δικτύου

  if (networkThread.start(networkTask) != osOK) {

    Serial.println("Network thread failed");
  }
}

// ====================================
// MAIN LOOP
// ====================================

// Συνεχής λειτουργία σηματοδότη.
// Ο χρονισμός πραγματοποιείται με millis().

void loop() {

  tickLights();

  delay(5);
}