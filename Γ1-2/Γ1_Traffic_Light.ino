/*
  1. Στο Terminal του Mac (zsh) τρέξε την πρώτη γραμμή και πληκτρολόγησε
     το δικό σου Write API Key όταν ζητηθεί. Περίμενε 17 s μετά από
     επιτυχημένη εγγραφή κόκκινου και τρέξε τη δεύτερη γραμμή.

     read -rs "TS_KEY?Write API Key: "; echo
     curl -sS https://api.thingspeak.com/update -H "THINGSPEAKAPIKEY: $TS_KEY" -d 'field8=1'; echo

     Περίμενε το μήνυμα G1 | HOLD YELLOW. Το D11 πρέπει να μείνει
     σταθερά αναμμένο για όσο το Field 8 είναι 1. Έλεγξέ το για 30 s.

  2. Στο ίδιο Terminal επανάφερε το Field 8 στο 0.

     curl -sS https://api.thingspeak.com/update -H "THINGSPEAKAPIKEY: $TS_KEY" -d 'field8=0'; echo

     Περίμενε το μήνυμα G1 | RESUME RED και έλεγξε ότι ανάβει το D10.
     Όταν τελειώσεις, γράψε unset TS_KEY στο Terminal.

  2. Θετικός αριθμός από το curl σημαίνει επιτυχημένη εγγραφή.
     Αν επιστρέψει 0, περίμενε τουλάχιστον 16 s και επανάλαβε το curl.
     Το Arduino ελέγχει το Field 8 περίπου ανά 5 s. Σε σφάλμα ανάγνωσης
     διατηρεί την τελευταία έγκυρη εντολή. Το widget μπορεί να αργήσει.
*/

// Γ.1 | Arduino Nano RP2040 Connect | Arduino Mbed OS Nano Boards 1=κιτρινο 0=κανονικα 
// Βιβλιοθήκες για το Wi-Fi και το ανεξάρτητο νήμα δικτύου.
#include <Arduino.h>
#include <SPI.h>
#include <WiFiNINA.h>
#include <rtos.h>

// Συμπλήρωσε τοπικά τα στοιχεία του δικού σου καναλιού.
const char WIFI_SSID[] = "";
const char WIFI_PASSWORD[] = "";
const unsigned long MY_CHANNEL_ID = 3551637UL;
const char MY_READ_API_KEY[] = "";
const char MY_WRITE_API_KEY[] = "";
const char HOST[] = "api.thingspeak.com";

// Α.4 — Κόκκινο, πράσινο, πορτοκαλί και αντίστοιχες τιμές Field 4.
const int pinsLED[] = {10, 12, 11};
const int codes[] = {1, 3, 2};
const unsigned long durations[] = {30000UL, 30000UL, 20000UL};

// Το νήμα δικτύου μοιράζεται μόνο την εντολή και την ένδειξη με το loop.
rtos::Thread networkThread(osPriorityBelowNormal, 8192);
rtos::Mutex lockLED;
bool holdOrange = false;
int phase = 0;
unsigned long started = 0;
unsigned long revision = 0;

// Ενεργοποίηση ενός LED. Καλείται με κλειδωμένο το lockLED.
void showLight(int next) {
  for (int i = 0; i < 3; ++i) digitalWrite(pinsLED[i], LOW);
  digitalWrite(pinsLED[next], HIGH);
  phase = next;
  started = millis();
  ++revision;
}

// Γ.1 — Μόνο η αλλαγή της εντολής επανεκκινεί τον χρονισμό.
void setHold(bool active) {
  lockLED.lock();
  bool changed = active != holdOrange;
  if (changed) {
    holdOrange = active;
    showLight(active ? 2 : 0);
  }
  lockLED.unlock();
  if (changed) Serial.println(active ? "G1 | HOLD YELLOW" : "G1 | RESUME RED");
}

// Διαβάζουμε με available() όπως στο Α–Β. Κοινό όριο για όλη την απάντηση.
// -1 = η σύνδεση έκλεισε, -2 = έληξε το όριο αναμονής.
int readByteTimed(WiFiSSLClient& socket, unsigned long start) {
  while (millis() - start < 10000UL) {
    if (socket.available()) {
      int ch = socket.read();
      if (ch >= 0) return ch;
    } else if (!socket.connected() && !socket.available()) {
      return -1;
    }
    delay(5);
  }
  return -2;
}

// Μία γραμμή HTTP. Δεχόμαστε CRLF ή LF και περιορίζουμε τη μνήμη.
bool readHttpLine(WiFiSSLClient& socket, unsigned long start, String& line) {
  line = "";
  while (true) {
    int ch = readByteTimed(socket, start);
    if (ch < 0) {
      Serial.println(ch == -2 ? "Timeout waiting for HTTP line" : "Incomplete HTTP line");
      return false;
    }
    if (ch == '\n') return true;
    if (ch != '\r' && line.length() < 192) line += (char)ch;
  }
}

// Αν υπάρχει Content-Length σταματάμε στο τελευταίο byte.
// Οι απαντήσεις που περιμένουμε περιέχουν μία τιμή ή έναν αριθμό εγγραφής.
bool readBody(WiFiSSLClient& socket, String& body) {
  const unsigned long start = millis();
  String line;
  body = "";

  // Εμφανίζουμε μόνο τον κωδικό HTTP, ποτέ κλειδιά ή διευθύνσεις αιτημάτων.
  if (!readHttpLine(socket, start, line)) return false;
  const char* p = strchr(line.c_str(), ' ');
  if (!line.startsWith("HTTP/") || !p) {
    Serial.println("Missing HTTP status");
    return false;
  }
  int status = atoi(p + 1);
  Serial.print("HTTP ");
  Serial.println(status);
  if (status != 200) return false;

  // Εξετάζουμε τις επικεφαλίδες πριν διαβάσουμε την τιμή.
  long length = -1;
  bool chunked = false;
  while (true) {
    if (!readHttpLine(socket, start, line)) return false;
    if (line.length() == 0) break;
    line.toLowerCase();
    if (line.startsWith("content-length:")) {
      char* end = nullptr;
      const char* value = line.c_str() + 15;
      length = strtol(value, &end, 10);
      if (end == value || *end || length < 0) return false;
    }
    if (line.startsWith("transfer-encoding:") && line.indexOf("chunked") >= 0)
      chunked = true;
  }

  // Διαδοχικά τμήματα, καθορισμένο μήκος ή κλείσιμο σύνδεσης.
  do {
    if (chunked) {
      if (!readHttpLine(socket, start, line)) return false;
      char* end = nullptr;
      length = strtol(line.c_str(), &end, 16);
      if (end == line.c_str() || (*end && *end != ';') || length < 0) return false;
      if (length == 0) break;
    }
    if (length > 512) {
      Serial.println("Unexpected response size");
      return false;
    }
    for (long i = 0; length < 0 || i < length; ++i) {
      int ch = readByteTimed(socket, start);
      if (length < 0 && (ch == -1 || ch == '\n')) break;
      if (ch < 0 || body.length() >= 512) {
        Serial.println(ch == -2 ? "Body timeout" : "Invalid body length");
        return false;
      }
      body += (char)ch;
    }
    if (chunked && (!readHttpLine(socket, start, line) || line.length())) return false;
  } while (chunked);

  body.trim();
  return true;
}

// Αποκλείουμε κενά ή ειδικούς χαρακτήρες από τα κλειδιά.
bool usableKey(const char* key) {
  if (!key[0]) return false;
  for (; *key; ++key) {
    if (!isalnum((unsigned char)*key)) return false;
  }
  return true;
}

// Γ.1 — Ανάγνωση της τελευταίας τιμής του Field 8 χωριστά από το Field 4.
int readCommand() {
  WiFiSSLClient client;
  Serial.print("READ F8 | ");
  if (!client.connect(HOST, 443)) {
    Serial.println("HTTPS connection failed");
    client.stop();
    return -1;
  }
  client.print("GET /channels/");
  client.print(MY_CHANNEL_ID);
  client.print("/fields/8/last.txt");
  if (MY_READ_API_KEY[0]) {
    client.print("?api_key=");
    client.print(MY_READ_API_KEY);
  }
  client.println(" HTTP/1.0");
  client.println("Host: api.thingspeak.com");
  client.println("Connection: close");
  client.println();

  // Σφάλμα ή κενή τιμή δεν ισοδυναμεί με εντολή επαναφοράς.
  String body;
  bool ok = readBody(client, body);
  client.stop();
  if (!ok) return -1;
  if (body == "1" || body == "0") {
    Serial.print("G1 | Field 8 = ");
    Serial.println(body);
    return body == "1" ? 1 : 0;
  }
  if (!body.length()) {
    Serial.println("READ | Empty Field 8");
    return -2;
  }
  if (body == "-1") Serial.println("READ | -1. Check channel ID and Read API Key");
  else Serial.println("READ | Expected 0 or 1. Keeping state.");
  return -1;
}

// Α.4 και Β.2 — Εγγραφή στο δικό μας κανάλι με HTTPS.
bool writeState(int code, int command) {
  String data = "field4=";
  data += code;
  if (command >= 0) {
    data += "&field8=";
    data += command;
  }

  // Το κλειδί εγγραφής μεταδίδεται μόνο στην επικεφαλίδα HTTPS.
  WiFiSSLClient client;
  Serial.print("WRITE | ");
  Serial.print(data);
  Serial.print(" | ");
  if (!client.connect(HOST, 443)) {
    Serial.println("HTTPS connection failed");
    client.stop();
    return false;
  }
  client.println("POST /update HTTP/1.0");
  client.println("Host: api.thingspeak.com");
  client.print("THINGSPEAKAPIKEY: ");
  client.println(MY_WRITE_API_KEY);
  client.println("Content-Type: application/x-www-form-urlencoded");
  client.print("Content-Length: ");
  client.println(data.length());
  client.println("Connection: close");
  client.println();
  client.print(data);

  // Επιτυχία μόνο με θετικό αριθμό εγγραφής.
  String body;
  bool ok = readBody(client, body);
  client.stop();
  if (!ok) return false;
  if (body == "0") {
    Serial.println("WRITE | 0 = rejected. Check write interval and Write API Key");
    return false;
  }
  bool positive = false;
  for (unsigned i = 0; i < body.length(); ++i) {
    if (body[i] < '0' || body[i] > '9') {
      Serial.println("WRITE | Invalid entry ID");
      return false;
    }
    if (body[i] != '0') positive = true;
  }
  if (!positive) {
    Serial.println("WRITE | No positive entry ID");
    return false;
  }
  Serial.print("Entry ID = ");
  Serial.println(body);
  Serial.print("OK | ");
  Serial.println(data);
  return true;
}

// Α.3 — Η σύνδεση και οι επαναλήψεις γίνονται εκτός του loop.
void networkTask() {
  delay(1500);
  Serial.println("=== G1 v2 | Nano RP2040 Connect ===");
  if (!WIFI_SSID[0]) {
    Serial.println("CONFIG | Missing WIFI_SSID. Local LEDs only.");
    return;
  }
  // Ένα σφάλμα στο κλειδί ανάγνωσης δεν απενεργοποιεί την εγγραφή.
  const bool canRead = MY_CHANNEL_ID != 0 &&
                       (!MY_READ_API_KEY[0] || usableKey(MY_READ_API_KEY));
  const bool canWrite = usableKey(MY_WRITE_API_KEY);
  if (!canRead) Serial.println("CONFIG | Check MY_CHANNEL_ID and MY_READ_API_KEY");
  if (!canWrite) Serial.println("CONFIG | Check MY_WRITE_API_KEY");
  if (!canRead && !canWrite) return;
  if (canRead && !MY_READ_API_KEY[0]) Serial.println("READ | Public channel mode");
  if (canWrite && strcmp(MY_READ_API_KEY, MY_WRITE_API_KEY) == 0)
    Serial.println("CONFIG | Read and Write API Keys should differ");

  // Ανεξάρτητοι χρόνοι ανάγνωσης και εγγραφής.
  bool firstRead = true, firstWrite = true, init8 = true;
  unsigned long lastRead = 0, lastWrite = 0, sent = 0;
  int cmd = -1;

  while (true) {
    // Επανασύνδεση χωρίς διακοπή του τοπικού κύκλου.
    if (WiFi.status() != WL_CONNECTED) {
      Serial.println("WiFi | Connecting");
      WiFi.begin(WIFI_SSID, WIFI_PASSWORD);
      firstRead = true;
      if (WiFi.status() != WL_CONNECTED) {
        Serial.println("WiFi | Failed, retry in 10 s");
        delay(10000);
        continue;
      }
    }

    // Γ.1 — Έλεγχος περίπου ανά 5 s. Σε σφάλμα κρατάμε την κατάσταση.
    if (canRead && (firstRead || millis() - lastRead >= 5000UL)) {
      cmd = readCommand();
      lastRead = millis();
      firstRead = false;
      if (cmd == 0 || cmd == 1) {
        if (cmd == 1) init8 = false;
        setHold(cmd == 1);
      }
    }

    // Β.2 — Αρχικοποίηση μία φορά, χωρίς να ακυρωθεί υπάρχον 1.
    int command = (init8 && (cmd == 0 || cmd == -2)) ? 0 : -1;

    // Αποθηκεύουμε στιγμιότυπο πριν από την αποστολή.
    lockLED.lock();
    unsigned long version = revision;
    int code = codes[phase];
    lockLED.unlock();

    // Μετά την αρχικοποίηση στέλνουμε μόνο τις αλλαγές του Field 4.
    if (canWrite && (version != sent || command >= 0) &&
        (firstWrite || millis() - lastWrite >= 16000UL)) {
      if (writeState(code, command)) {
        sent = version;
        if (command == 0) init8 = false;
      } else {
        Serial.println("Write failed. Will retry.");
      }
      lastWrite = millis();
      firstWrite = false;
    }
    delay(100);
  }
}

// Εκκίνηση με κόκκινο χωρίς αναμονή για Wi-Fi ή Serial Monitor.
void setup() {
  Serial.begin(115200);
  for (int i = 0; i < 3; ++i) pinMode(pinsLED[i], OUTPUT);
  lockLED.lock();
  showLight(0);
  lockLED.unlock();
  if (networkThread.start(networkTask) != osOK)
    Serial.println("Network thread failed");
}

// Κανονικός κύκλος μόνο εφόσον δεν υπάρχει εντολή για πορτοκαλί.
void loop() {
  lockLED.lock();
  if (!holdOrange && millis() - started >= durations[phase])
    showLight((phase + 1) % 3);
  lockLED.unlock();
  delay(5);
}
