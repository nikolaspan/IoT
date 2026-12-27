// Circuit test without WiFi
// RED 30 s -> GREEN 30 s -> YELLOW 20 s, then RED again

// ====================================
// LED PINS
// ====================================

const int RED_LED = 10;
const int YELLOW_LED = 11;
const int GREEN_LED = 12;

// Durations in milliseconds
const unsigned long DELAY_RED = 30000UL;
const unsigned long DELAY_GREEN = 30000UL;
const unsigned long DELAY_YELLOW = 20000UL;

// ====================================
// TURN ON ONE LIGHT AND WAIT
// ====================================

void showLight(int pin, const char* colorName, unsigned long duration) {

  digitalWrite(RED_LED, LOW);
  digitalWrite(YELLOW_LED, LOW);
  digitalWrite(GREEN_LED, LOW);

  digitalWrite(pin, HIGH);

  // Compare the printed pin with the LED that is on
  Serial.print("LIGHT: ");
  Serial.print(colorName);

  Serial.print(" | Pin: D");
  Serial.print(pin);

  Serial.print(" | Duration: ");
  Serial.print(duration / 1000);
  Serial.println(" seconds");

  delay(duration);
}

// ====================================
// SETUP
// ====================================

void setup() {

  Serial.begin(115200);

  pinMode(RED_LED, OUTPUT);
  pinMode(YELLOW_LED, OUTPUT);
  pinMode(GREEN_LED, OUTPUT);

  Serial.println("Traffic Light Started!");
}

// ====================================
// LOOP
// ====================================

void loop() {

  showLight(RED_LED, "RED", DELAY_RED);
  showLight(GREEN_LED, "GREEN", DELAY_GREEN);
  showLight(YELLOW_LED, "YELLOW", DELAY_YELLOW);
}
