#include <WiFi.h>
#include <PubSubClient.h>
#include <ArduinoOTA.h>
#include <Wire.h>
#include <Adafruit_INA219.h>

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
const float adcReferenceVoltage = 3.3;
const int   adcMaxValue = 4095;
const float triggerVoltage = 0.05;  // Ambang tegangan untuk auto-record

WiFiClient espClient;
PubSubClient mqttClient(espClient);
Adafruit_INA219 ina219;
bool inaReady = false;
uint32_t sequenceNumber = 0;
bool wasActive = false;
unsigned long inactiveTimeMs = 0;
bool hasBecomeInactive = false;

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
  digitalWrite(LED_BUILTIN, LOW);
  analogReadResolution(12);
  Wire.begin(21, 22);
  inaReady = ina219.begin();
  if (!inaReady) {
    Serial.println("INA219 tidak terdeteksi, lanjut dengan ADC pin 34 saja.");
  }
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
  const float voltageAdc = adcValue * adcReferenceVoltage / adcMaxValue;
  const float voltageIna = inaReady ? ina219.getBusVoltage_V() : voltageAdc;
  const float currentIna = inaReady ? (ina219.getCurrent_mA() / 1000.0f) : 0.0f;
  const bool isActive = (voltageAdc > triggerVoltage) || (voltageIna > triggerVoltage);

  if (isActive && !wasActive) {
    sequenceNumber = 0;
    hasBecomeInactive = false;
  }
  if (!isActive && wasActive) {
    inactiveTimeMs = millis();
    hasBecomeInactive = true;
  }
  wasActive = isActive;

  const bool isRecording = isActive || (hasBecomeInactive && (millis() - inactiveTimeMs <= 5000));
  if (!isRecording) {
    hasBecomeInactive = false;
  }

  char payload[192];
  snprintf(
    payload,
    sizeof(payload),
    "{\"voltage\":%.3f,\"voltage_adc\":%.3f,\"current\":%.4f,\"sequence\":%lu,\"device_id\":\"rlc-01\",\"recording\":%s}",
    voltageIna,
    voltageAdc,
    currentIna,
    (unsigned long)sequenceNumber++,
    isRecording ? "true" : "false"
  );
  mqttClient.publish(MQTT_TOPIC, payload);

  Serial.print("REC: ");
  Serial.print(isRecording ? "ON " : "OFF");
  Serial.print("  ADC_V: ");
  Serial.print(voltageAdc, 3);
  Serial.print("  INA_V: ");
  Serial.print(voltageIna, 3);
  Serial.print("  INA_I(A): ");
  Serial.println(currentIna, 4);

  delay(50);
}
