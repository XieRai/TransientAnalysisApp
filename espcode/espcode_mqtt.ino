#include <WiFi.h>
#include <PubSubClient.h>
#include <ArduinoOTA.h>

// Ganti dengan kredensial Wi-Fi Anda
const char* WIFI_SSID = "NAMA_WIFI_ANDA";
const char* WIFI_PASSWORD = "PASSWORD_WIFI_ANDA";

// Konfigurasi MQTT Broker (harus sama dengan backend)
const char* MQTT_BROKER = "broker.hivemq.com";
const int   MQTT_PORT   = 1883;
const char* MQTT_TOPIC  = "transient/rlc-01/samples";

#ifndef LED_BUILTIN
#define LED_BUILTIN 2
#endif

const int   adcPin = 34;
const int   buttonPin = 4;  // Tombol ke GND (INPUT_PULLUP: LOW = ditekan)
const float adcReferenceVoltage = 3.3;
const int   adcMaxValue = 4095;

WiFiClient espClient;
PubSubClient mqttClient(espClient);
uint32_t sequenceNumber = 0;
bool wasPressed = false;
unsigned long releaseTimeMs = 0;
bool hasReleased = false;

void connectWiFi() {
  if (WiFi.status() == WL_CONNECTED) {
    digitalWrite(LED_BUILTIN, HIGH);
    return;
  }
  digitalWrite(LED_BUILTIN, LOW);
  Serial.print("Menghubungkan ke Wi-Fi ");
  Serial.println(WIFI_SSID);
  WiFi.mode(WIFI_STA);
  WiFi.begin(WIFI_SSID, WIFI_PASSWORD);
  while (WiFi.status() != WL_CONNECTED) {
    delay(500);
    Serial.print(".");
  }
  digitalWrite(LED_BUILTIN, HIGH);
  Serial.println("\nWi-Fi terhubung. IP: " + WiFi.localIP().toString());
}

void connectMQTT() {
  while (!mqttClient.connected()) {
    String clientId = "rlc-esp32-" + String((uint32_t)ESP.getEfuseMac(), HEX);
    Serial.print("Menghubungkan ke MQTT broker...");
    if (mqttClient.connect(clientId.c_str())) {
      Serial.println(" terhubung!");
    } else {
      Serial.print(" gagal, rc=");
      Serial.print(mqttClient.state());
      Serial.println(" coba lagi 2 detik...");
      delay(2000);
    }
  }
}

void setup() {
  Serial.begin(115200);
  pinMode(LED_BUILTIN, OUTPUT);
  pinMode(buttonPin, INPUT_PULLUP);
  digitalWrite(LED_BUILTIN, LOW);
  analogReadResolution(12);
  connectWiFi();
  ArduinoOTA.setHostname("rlc-esp32");
  ArduinoOTA.begin();
  mqttClient.setServer(MQTT_BROKER, MQTT_PORT);
}

void loop() {
  if (WiFi.status() != WL_CONNECTED) {
    digitalWrite(LED_BUILTIN, LOW);
    connectWiFi();
  } else {
    digitalWrite(LED_BUILTIN, HIGH);
  }
  ArduinoOTA.handle();
  if (!mqttClient.connected()) {
    connectMQTT();
  }
  mqttClient.loop();

  const int adcValue = analogRead(adcPin);
  const float voltage = adcValue * adcReferenceVoltage / adcMaxValue;
  const bool isPressed = (digitalRead(buttonPin) == LOW);

  if (isPressed && !wasPressed) {
    sequenceNumber = 0;
    hasReleased = false;
  }
  if (!isPressed && wasPressed) {
    releaseTimeMs = millis();
    hasReleased = true;
  }
  wasPressed = isPressed;

  const bool isRecording = isPressed || (hasReleased && (millis() - releaseTimeMs <= 5000));
  if (!isRecording) {
    hasReleased = false;
  }

  char payload[160];
  snprintf(
    payload,
    sizeof(payload),
    "{\"voltage\":%.3f,\"current\":0,\"sequence\":%lu,\"device_id\":\"rlc-01\",\"recording\":%s}",
    voltage,
    (unsigned long)sequenceNumber++,
    isRecording ? "true" : "false"
  );
  mqttClient.publish(MQTT_TOPIC, payload);

  Serial.print("REC: ");
  Serial.print(isRecording ? "ON " : "OFF");
  Serial.print("  ADC: ");
  Serial.print(adcValue);
  Serial.print("  Voltage: ");
  Serial.println(voltage, 3);

  delay(50);
}
