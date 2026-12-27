
#include <SPI.h>
#include <WiFiNINA.h>

// Wi-Fi credentials
char ssid[] = "Wifi_Name";
char pass[] = "Wifi_Password";

int status = WL_IDLE_STATUS;

void setup() {
  Serial.begin(115200);

  // Wait briefly for Serial Monitor
  unsigned long start = millis();
  while (!Serial && millis() - start < 3000) {
  }

  Serial.println("Starting WiFi connection...");

  // Check Wi-Fi hardware
  if (WiFi.status() == WL_NO_MODULE) {
    Serial.println("WiFi module not detected!");
    while (true) {
      delay(1000);
    }
  }

  // Connect to Wi-Fi
  while (status != WL_CONNECTED) {
    Serial.print("Connecting to: ");
    Serial.println(ssid);

    status = WiFi.begin(ssid, pass);

    if (status != WL_CONNECTED) {
      Serial.println("Connection failed. Retrying...");
      delay(10000);
    }
  }

  Serial.println("----------------------");
  Serial.println("WiFi CONNECTED!");
  Serial.print("IP Address: ");
  Serial.println(WiFi.localIP());

  Serial.print("Signal strength: ");
  Serial.print(WiFi.RSSI());
  Serial.println(" dBm");

  Serial.println("----------------------");
}

void loop() {
  // Monitor the connection
  if (WiFi.status() == WL_CONNECTED) {
    Serial.println("WiFi connection OK");
  } else {
    Serial.println("WiFi disconnected!");
  }

  delay(5000);
}
