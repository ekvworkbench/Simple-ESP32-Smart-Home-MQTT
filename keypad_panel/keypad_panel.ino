#include <WiFi.h>
#include <PubSubClient.h>
#include <Wire.h>
#include <Adafruit_GFX.h>
#include <Adafruit_SSD1306.h>
#include <Keypad.h>

// Pins
#define WARN_LED 19
#define BUZZER_PIN 23

// Wi-Fi & Private MQTT Topics (Matches Tab 2 & Phone Dashboard)
const char* ssid = "Wokwi-GUEST";
const char* password = "";
const char* mqtt_server = "broker.emqx.io";
const char* TOPIC_DOOR_CMD = "ekv_demo_2026_7741/door/cmd";
const char* TOPIC_SENSORS  = "ekv_demo_2026_7741/room/sensors";
const char* TOPIC_ALARM    = "ekv_demo_2026_7741/room/alarm";

WiFiClient espClient;
PubSubClient client(espClient);
Adafruit_SSD1306 display(128, 64, &Wire, -1);

// Keypad
const byte ROWS = 4, COLS = 4;
char keys[ROWS][COLS] = {
  {'1','2','3','A'}, {'4','5','6','B'},
  {'7','8','9','C'}, {'*','0','#','D'}
};
byte rowPins[ROWS] = {32, 33, 25, 26};
byte colPins[COLS] = {27, 12, 4, 2};
Keypad keypad = Keypad(makeKeymap(keys), rowPins, colPins, ROWS, COLS);

// State Variables
const String CORRECT_PIN = "1234";
String enteredPIN = "";
bool isUnlocked = false;
bool alarmActive = false;
unsigned long alarmStartTime = 0;
const unsigned long ALARM_DURATION_MS = 5000;

String roomTemp = "--";
String roomLight = "--";
unsigned long lastDisplayUpdate = 0;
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

void callback(char* topic, byte* payload, unsigned int length) {
  String msg = "";
  for (int i = 0; i < length; i++) msg += (char)payload[i];
  String t = String(topic);

  if (t == TOPIC_DOOR_CMD) {
    if (msg == "UNLOCK") {
      isUnlocked = true;
      alarmActive = false;
      noTone(BUZZER_PIN);
      digitalWrite(WARN_LED, LOW);
    } else if (msg == "LOCK") {
      isUnlocked = false;
      alarmActive = false;
      noTone(BUZZER_PIN);
      digitalWrite(WARN_LED, LOW);
    }
  } else if (t == TOPIC_ALARM) {
    if (msg == "INTRUDER") {
      alarmActive = true;
      alarmStartTime = millis();
    } else if (msg == "CLEAR") {
      alarmActive = false;
      noTone(BUZZER_PIN);
      digitalWrite(WARN_LED, LOW);
    }
  } else if (t == TOPIC_SENSORS) {
    int comma1 = msg.indexOf(',');
    int comma2 = msg.indexOf(',', comma1 + 1);
    if (comma1 > 0) {
      roomTemp = msg.substring(0, comma1);
      roomLight = (comma2 > 0) ? msg.substring(comma1 + 1, comma2) : msg.substring(comma1 + 1);
    }
  }
}

void reconnect() {
  if (millis() - lastMqttAttempt > 2000) {
    lastMqttAttempt = millis();
    String clientId = "ESP32_Panel_" + String(random(1000, 9999));
    if (client.connect(clientId.c_str())) {
      client.subscribe(TOPIC_DOOR_CMD);
      client.subscribe(TOPIC_SENSORS);
      client.subscribe(TOPIC_ALARM);
    }
  }
}

void setup() {
  Serial.begin(115200);
  randomSeed(analogRead(0));
  pinMode(WARN_LED, OUTPUT);
  pinMode(BUZZER_PIN, OUTPUT);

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

  char key = keypad.getKey();
  if (key) {
    if (key == '*') {
      enteredPIN = "";
      noTone(BUZZER_PIN);
      tone(BUZZER_PIN, 2000, 40);
    } else if (key == '#') {
      noTone(BUZZER_PIN);
      if (enteredPIN == CORRECT_PIN) {
        isUnlocked = true;
        alarmActive = false;
        digitalWrite(WARN_LED, LOW);
        if (client.connected()) client.publish(TOPIC_DOOR_CMD, "UNLOCK", true);
        tone(BUZZER_PIN, 1500, 250);
      } else {
        tone(BUZZER_PIN, 300, 500);
      }
      enteredPIN = "";
    } else if (key == 'A') {
      isUnlocked = false;
      enteredPIN = "";
      noTone(BUZZER_PIN);
      if (client.connected()) client.publish(TOPIC_DOOR_CMD, "LOCK", true);
      tone(BUZZER_PIN, 800, 150);
    } else if (enteredPIN.length() < 6) {
      enteredPIN += key;
      if (!alarmActive) tone(BUZZER_PIN, 2000, 40);
    }
  }

  if (alarmActive && !isUnlocked) {
    if (millis() - alarmStartTime >= ALARM_DURATION_MS) {
      alarmActive = false;
      digitalWrite(WARN_LED, LOW);
      noTone(BUZZER_PIN);
    } else {
      bool pulse = (millis() / 250) % 2;
      digitalWrite(WARN_LED, pulse ? HIGH : LOW);
      if (pulse) tone(BUZZER_PIN, 1000);
      else noTone(BUZZER_PIN);
    }
  } else {
    digitalWrite(WARN_LED, LOW);
  }

  if (millis() - lastDisplayUpdate >= 150) {
    lastDisplayUpdate = millis();
    display.clearDisplay();
    display.setTextSize(1);
    display.setCursor(0, 0);
    String netTag = (WiFi.status() != WL_CONNECTED) ? "NO-WIFI" : (client.connected() ? "MQTT" : "..");
    display.printf("== PANEL == [%s]", netTag.c_str());
    
    display.setCursor(0, 14);
    display.printf("Room:%sC  Light:%s", roomTemp.c_str(), roomLight.c_str());

    display.setCursor(0, 28);
    display.print("System: ");
    display.println(isUnlocked ? "DISARMED" : "ARMED");

    display.setCursor(0, 40);
    display.print("Status: ");
    display.println(alarmActive ? "!! INTRUDER !!" : "Secure");

    display.setCursor(0, 54);
    display.print("PIN: ");
    for (int i = 0; i < enteredPIN.length(); i++) display.print("*");
    display.display();
  }
}
