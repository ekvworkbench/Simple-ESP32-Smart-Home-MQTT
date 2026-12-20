#include <WiFi.h>
#include <PubSubClient.h>
#include <Wire.h>
#include <Adafruit_GFX.h>
#include <Adafruit_SSD1306.h>
#include "DHTesp.h"
#include <ESP32Servo.h>

// Pins
#define DHT_PIN 15
#define PIR_PIN 13
#define FAN_LED 18
#define LIGHT_LED 19
#define SERVO_PIN 14

// Wi-Fi & Private MQTT Topics (Matches Tab 1 & Phone Dashboard)
const char* ssid = "Wokwi-GUEST";
const char* password = "";
const char* mqtt_server = "broker.emqx.io";
const char* TOPIC_DOOR_CMD  = "ekv_demo_2026_7741/door/cmd";
const char* TOPIC_LIGHT_CMD = "ekv_demo_2026_7741/light/cmd";
const char* TOPIC_FAN_CMD   = "ekv_demo_2026_7741/fan/cmd";
const char* TOPIC_SENSORS   = "ekv_demo_2026_7741/room/sensors";
const char* TOPIC_ALARM     = "ekv_demo_2026_7741/room/alarm";

WiFiClient espClient;
PubSubClient client(espClient);
Adafruit_SSD1306 display(128, 64, &Wire, -1);
DHTesp dht;
Servo doorServo;

// State & Override Modes ("AUTO", "ON", "OFF")
bool isUnlocked = false;
bool lightState = false;
bool fanState = false;
String lightMode = "AUTO";
String fanMode = "AUTO";

bool intruderActive = false;
bool lastMotionState = false;
float lastValidTemp = 25.0;
float lastPublishedTemp = -999.0;
bool sensorError = false;

unsigned long lastMotionTime = 0;
const unsigned long LIGHT_HOLD_MS = 10000;
unsigned long intruderStartTime = 0;
const unsigned long ALARM_DURATION_MS = 5000;

unsigned long lastDhtRead = 0;
unsigned long lastDisplayUpdate = 0;
unsigned long lastHeartbeat = 0;
unsigned long lastMqttAttempt = 0;
unsigned long lastWifiAttempt = 0;

void setup_wifi() {
  WiFi.mode(WIFI_STA);
  WiFi.begin(ssid, password, 6); // Channel 6 for Wokwi AP

  int attempts = 0;
  while (WiFi.status() != WL_CONNECTED && attempts < 20) {
    delay(250);
    attempts++;
  }
}

void publishStatusNow() {
  if (!client.connected()) return;
  String lightStatus = intruderActive ? "ALERT" : (lightState ? "ON" : "OFF");
  String payload = String(lastValidTemp, 1) + "," + lightStatus + "," + (fanState ? "ON" : "OFF") + "," + (isUnlocked ? "UNLOCKED" : "LOCKED");
  client.publish(TOPIC_SENSORS, payload.c_str(), true);
  lastPublishedTemp = lastValidTemp;
  lastHeartbeat = millis();
}

void applyFanLogic() {
  if (fanMode == "ON") fanState = true;
  else if (fanMode == "OFF") fanState = false;
  else {
    if (lastValidTemp > 30.5) fanState = true;
    else if (lastValidTemp < 29.5) fanState = false;
  }
  digitalWrite(FAN_LED, fanState ? HIGH : LOW);
}

void callback(char* topic, byte* payload, unsigned int length) {
  String msg = "";
  for (int i = 0; i < length; i++) msg += (char)payload[i];
  String t = String(topic);

  if (t == TOPIC_DOOR_CMD) {
    if (msg == "UNLOCK") {
      isUnlocked = true;
      intruderActive = false;
      if (lightMode == "AUTO") {
        lightState = false;
        digitalWrite(LIGHT_LED, LOW);
      }
      doorServo.write(90);
      if (client.connected()) client.publish(TOPIC_ALARM, "CLEAR");
      publishStatusNow();
    } else if (msg == "LOCK") {
      isUnlocked = false;
      intruderActive = false;
      lastMotionTime = 0;
      if (lightMode == "AUTO") {
        lightState = false;
        digitalWrite(LIGHT_LED, LOW);
      }
      doorServo.write(0);
      publishStatusNow();
    }
  } else if (t == TOPIC_LIGHT_CMD) {
    lightMode = msg;
    if (lightMode == "ON") {
      lightState = true;
      digitalWrite(LIGHT_LED, HIGH);
    } else if (lightMode == "OFF") {
      lightState = false;
      lastMotionTime = 0;
      digitalWrite(LIGHT_LED, LOW);
    }
    publishStatusNow();
  } else if (t == TOPIC_FAN_CMD) {
    fanMode = msg;
    applyFanLogic();
    publishStatusNow();
  }
}

void reconnect() {
  if (millis() - lastMqttAttempt > 2000) {
    lastMqttAttempt = millis();
    String clientId = "ESP32_Room_" + String(random(1000, 9999));
    if (client.connect(clientId.c_str())) {
      client.subscribe(TOPIC_DOOR_CMD);
      client.subscribe(TOPIC_LIGHT_CMD);
      client.subscribe(TOPIC_FAN_CMD);
      publishStatusNow();
    }
  }
}

void setup() {
  Serial.begin(115200);
  randomSeed(analogRead(0));
  pinMode(PIR_PIN, INPUT);
  pinMode(FAN_LED, OUTPUT);
  pinMode(LIGHT_LED, OUTPUT);

  dht.setup(DHT_PIN, DHTesp::DHT22);
  doorServo.attach(SERVO_PIN);
  doorServo.write(0);

  display.begin(SSD1306_SWITCHCAPVCC, 0x3C);
  display.clearDisplay();
  display.setTextColor(WHITE);
  display.setCursor(10, 25);
  display.println("Connecting WiFi...");
  display.display();

  setup_wifi();
  client.setServer(mqtt_server, 1883);
  client.setCallback(callback);
}

void loop() {
  // Retry Wi-Fi every 15s without interrupting an active DHCP handshake
  if (WiFi.status() != WL_CONNECTED) {
    if (millis() - lastWifiAttempt > 15000) {
      lastWifiAttempt = millis();
      WiFi.disconnect();
      WiFi.begin(ssid, password, 6);
    }
  } else if (!client.connected()) {
    reconnect();
  } else {
    client.loop();
  }

  int motion = digitalRead(PIR_PIN);

  // 1. Motion Detection
  if (motion == HIGH) {
    if (isUnlocked) {
      lastMotionTime = millis();
    } else if (!lastMotionState) {
      if (!intruderActive) {
        intruderActive = true;
        intruderStartTime = millis();
        if (client.connected()) client.publish(TOPIC_ALARM, "INTRUDER");
        publishStatusNow();
      }
    }
  }
  lastMotionState = (motion == HIGH);

  // 2. Light Control
  if (intruderActive && !isUnlocked) {
    bool blinkState = (millis() / 250) % 2;
    digitalWrite(LIGHT_LED, blinkState ? HIGH : LOW);

    if (millis() - intruderStartTime >= ALARM_DURATION_MS) {
      intruderActive = false;
      digitalWrite(LIGHT_LED, lightState ? HIGH : LOW);
      if (client.connected()) client.publish(TOPIC_ALARM, "CLEAR");
      publishStatusNow();
    }
  } else if (lightMode == "AUTO") {
    bool newLightState = (isUnlocked && lastMotionTime != 0 && (millis() - lastMotionTime < LIGHT_HOLD_MS));
    if (newLightState != lightState) {
      lightState = newLightState;
      digitalWrite(LIGHT_LED, lightState ? HIGH : LOW);
      publishStatusNow();
    }
  }

  // 3. Temperature & Fan Control
  if (millis() - lastDhtRead >= 2000) {
    lastDhtRead = millis();
    TempAndHumidity data = dht.getTempAndHumidity();
    if (isnan(data.temperature)) {
      sensorError = true;
    } else {
      sensorError = false;
      lastValidTemp = data.temperature;
    }

    bool prevFan = fanState;
    applyFanLogic();

    if (abs(lastValidTemp - lastPublishedTemp) >= 0.1 || prevFan != fanState || (millis() - lastHeartbeat >= 3000)) {
      publishStatusNow();
    }
  }

  // 4. Local OLED Refresh
  if (millis() - lastDisplayUpdate >= 200) {
    lastDisplayUpdate = millis();
    display.clearDisplay();
    display.setTextSize(1);
    display.setCursor(0, 0);
    String netTag = (WiFi.status() != WL_CONNECTED) ? "NO-WIFI" : (client.connected() ? "MQTT" : "..");
    display.printf("= ROOM = [%s]", netTag.c_str());

    display.setCursor(0, 14);
    if (sensorError) display.println("Temp: DHT ERROR!");
    else display.printf("Temp: %.1f C\n", lastValidTemp);

    display.setCursor(0, 26);
    display.printf("Fan:%s | Light:%s\n", fanState ? "ON" : "OFF", intruderActive ? "BLINK" : (lightState ? "ON" : "OFF"));

    display.setCursor(0, 38);
    display.print("Door: ");
    display.println(isUnlocked ? "UNLOCKED" : "LOCKED");

    display.setCursor(0, 50);
    display.print("Motion: ");
    display.println(motion ? "DETECTED" : "Clear");
    display.display();
  }
}
