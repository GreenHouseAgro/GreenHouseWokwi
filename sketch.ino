#include <Arduino.h>
#include <Wire.h>
#include <Adafruit_BME280.h>
#include <WiFi.h>
#include <PubSubClient.h>
#include <IRremoteESP8266.h>
#include <ir_Samsung.h>

#define CO2_PIN       34
#define LIGHT_PIN     35
#define PRESENCE_PIN  27
#define RELAY_PIN     26
#define LED_PIN       18
#define BUZZER_PIN    19
#define IR_PIN        25

const char* MQTT_BROKER = "broker.hivemq.com";
const uint16_t MQTT_PORT = 1883;

const char* TOPIC_TELEMETRY = "greenhouse_demo_oussema/smartac/telemetry";
const char* TOPIC_COMMAND   = "greenhouse_demo_oussema/smartac/command";
const char* TOPIC_STATUS    = "greenhouse_demo_oussema/smartac/status";

Adafruit_BME280 bme;
IRSamsungAc samsungAC(IR_PIN);
WiFiClient wifiClient;
PubSubClient mqttClient(wifiClient);

float temperature = 0.0f;
float humidity = 0.0f;
float lightLux = 0.0f;
int co2ppm = 400;

bool presence = false;
bool ventilationOn = false;
bool alertActive = false;
bool manualControl = false;

String acMode = "OFF";
String requestedMode = "OFF";

unsigned long lastPresenceTime = 0;
unsigned long lastSensorRead = 0;
unsigned long lastTelemetryPublish = 0;
unsigned long lastWiFiAttempt = 0;
unsigned long lastMQTTAttempt = 0;

const unsigned long SENSOR_INTERVAL = 5000UL;
const unsigned long MQTT_INTERVAL = 5000UL;
const unsigned long ABSENCE_DELAY = 30UL * 1000UL;

void setAlert(bool enabled) {
  if (enabled == alertActive) return;

  alertActive = enabled;
  digitalWrite(LED_PIN, alertActive ? HIGH : LOW);

  if (alertActive) {
    tone(BUZZER_PIN, 2000);
  } else {
    noTone(BUZZER_PIN);
  }
}

void readSensors() {
  // BME280 is the Wokwi equivalent of the SHT31.
  temperature = bme.readTemperature();
  humidity = bme.readHumidity();

  // Potentiometer is the Wokwi equivalent of SCD41 CO2.
  co2ppm = map(analogRead(CO2_PIN), 0, 4095, 400, 2000);

  // Photoresistor is the Wokwi equivalent of VEML7700 light.
  lightLux = map(analogRead(LIGHT_PIN), 0, 4095, 0, 1000);
}

void readPresence() {
  // PIR is the Wokwi equivalent of LD2410 presence OUT.
  presence = digitalRead(PRESENCE_PIN) == HIGH;

  if (presence) {
    lastPresenceTime = millis();
  }
}

bool occupiedRecently() {
  return presence ||
         (lastPresenceTime != 0 &&
          millis() - lastPresenceTime < ABSENCE_DELAY);
}

void setACMode(const String& newMode) {
  if (newMode == acMode) return;

  if (newMode == "OFF") {
    samsungAC.off();
    samsungAC.sendOff();
  } else {
    uint8_t samsungMode = kSamsungAcCool;
    uint8_t targetTemperature = 24;
    bool ecoMode = false;

    if (newMode == "DRY") {
      samsungMode = kSamsungAcDry;
    } else if (newMode == "ECO") {
      targetTemperature = 26;
      ecoMode = true;
    }

    samsungAC.on();
    samsungAC.setMode(samsungMode);
    samsungAC.setTemp(targetTemperature);
    samsungAC.setFan(kSamsungAcFanAuto);
    samsungAC.setSwing(false);
    samsungAC.setEcono(ecoMode);
    samsungAC.sendOn();
  }

  acMode = newMode;
  Serial.print("[AC] Mode: ");
  Serial.println(acMode);
}

void makeAutomaticDecision() {
  if (!occupiedRecently()) {
    setACMode("OFF");
    return;
  }

  if (manualControl) {
    setACMode(requestedMode);
    return;
  }

  if (temperature >= 28.0f) {
    setACMode("COOL");
  } else if (humidity >= 70.0f && temperature >= 24.0f) {
    setACMode("DRY");
  } else if (temperature >= 25.0f) {
    setACMode("ECO");
  } else {
    setACMode("OFF");
  }
}

void mqttCallback(char* topic, byte* payload, unsigned int length) {
  String command;

  for (unsigned int i = 0; i < length; i++) {
    command += static_cast<char>(payload[i]);
  }

  command.trim();
  command.toUpperCase();

  if (command == "AUTO") {
    manualControl = false;
  } else if (command == "OFF" ||
             command == "COOL" ||
             command == "ECO" ||
             command == "DRY") {
    manualControl = true;
    requestedMode = command;
  } else {
    Serial.print("[MQTT] Unknown command: ");
    Serial.println(command);
    return;
  }

  Serial.print("[MQTT] Command: ");
  Serial.println(command);
}

void maintainWiFi() {
  if (WiFi.status() == WL_CONNECTED) return;
  if (millis() - lastWiFiAttempt < 10000UL) return;

  lastWiFiAttempt = millis();
  Serial.println("[WiFi] Connecting...");
  WiFi.begin("Wokwi-GUEST", "", 6);
}

void maintainMQTT() {
  if (WiFi.status() != WL_CONNECTED) return;

  if (mqttClient.connected()) {
    mqttClient.loop();
    return;
  }

  if (millis() - lastMQTTAttempt < 5000UL) return;
  lastMQTTAttempt = millis();

  String clientId = "GreenHouse-Wokwi-" +
                   String(static_cast<uint32_t>(ESP.getEfuseMac()), HEX);

  Serial.println("[MQTT] Connecting...");

  if (mqttClient.connect(clientId.c_str(), TOPIC_STATUS, 0, true, "offline")) {
    mqttClient.publish(TOPIC_STATUS, "online", true);
    mqttClient.subscribe(TOPIC_COMMAND);
    Serial.println("[MQTT] Connected");
  } else {
    Serial.print("[MQTT] Connection failed, state=");
    Serial.println(mqttClient.state());
  }
}

void publishTelemetry() {
  if (!mqttClient.connected()) return;

  char payload[320];

  snprintf(
    payload,
    sizeof(payload),
    "{\"temperature\":%.2f,\"humidity\":%.2f,\"light_lux\":%.0f,\"co2_ppm\":%d,\"presence\":%s,\"ac_mode\":\"%s\",\"ventilation\":%s,\"alert\":%s,\"manual_control\":%s}",
    temperature,
    humidity,
    lightLux,
    co2ppm,
    presence ? "true" : "false",
    acMode.c_str(),
    ventilationOn ? "true" : "false",
    alertActive ? "true" : "false",
    manualControl ? "true" : "false"
  );

  if (mqttClient.publish(TOPIC_TELEMETRY, payload)) {
    Serial.println("[MQTT] Telemetry published");
    Serial.println(payload);
  } else {
    Serial.println("[MQTT] Telemetry publish failed");
  }
}

void setup() {
  Serial.begin(115200);
  delay(500);

  pinMode(RELAY_PIN, OUTPUT);
  pinMode(LED_PIN, OUTPUT);
  pinMode(BUZZER_PIN, OUTPUT);
  pinMode(PRESENCE_PIN, INPUT);

  digitalWrite(RELAY_PIN, LOW);
  digitalWrite(LED_PIN, LOW);
  noTone(BUZZER_PIN);

  Wire.begin(21, 22);

  if (!bme.begin(0x76)) {
    Serial.println("[SENSOR] BME280 not found");
  } else {
    Serial.println("[SENSOR] BME280 ready");
  }

  samsungAC.begin();

  mqttClient.setServer(MQTT_BROKER, MQTT_PORT);
  mqttClient.setCallback(mqttCallback);
  mqttClient.setBufferSize(512);

  WiFi.mode(WIFI_STA);
}

void loop() {
  readPresence();
  maintainWiFi();
  maintainMQTT();

  if (millis() - lastSensorRead >= SENSOR_INTERVAL) {
    lastSensorRead = millis();

    readSensors();
    makeAutomaticDecision();

    ventilationOn = co2ppm >= 1000 ? true :
                    co2ppm <= 800 ? false :
                    ventilationOn;
    digitalWrite(RELAY_PIN, ventilationOn ? HIGH : LOW);

    setAlert(co2ppm >= 1500 || humidity >= 70.0f);

    Serial.printf(
      "Temperature: %.1f C | Humidity: %.1f %% | CO2: %d ppm | Light: %.0f lux | Presence: %s | AC: %s\n",
      temperature,
      humidity,
      co2ppm,
      lightLux,
      presence ? "YES" : "NO",
      acMode.c_str()
    );
  }

  if (millis() - lastTelemetryPublish >= MQTT_INTERVAL) {
    lastTelemetryPublish = millis();
    publishTelemetry();
  }
}
