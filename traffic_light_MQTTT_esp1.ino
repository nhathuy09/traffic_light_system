#include <WiFi.h>
#include <PubSubClient.h>
#include <Wire.h>
#include <Adafruit_GFX.h>
#include <Adafruit_SSD1306.h>
#include <ArduinoJson.h>
#include <Preferences.h>


const char *ssid="GDU-Student";
const char *password="";
const char *mqtt_server ="10.11.84.48";
const int port_mqtt = 1883;
const char *esp32_id="esp1";

const char *topic_subscribe = "to-esp1";
const char *topic_publish   = "from-esp1";


#define SCREEN_WIDTH 128
#define SCREEN_HEIGHT 64
#define OLED_RESET -1
#define SCREEN_ADDRESS 0x3C
Adafruit_SSD1306 display(SCREEN_WIDTH, SCREEN_HEIGHT, &Wire, OLED_RESET);

#define LED_RED     27
#define LED_YELLOW  26
#define LED_GREEN   25

Preferences prefs;

 unsigned long RED_INTERVAL = 10000;
 unsigned long GREEN_INTERVAL = 10000;
 unsigned long YELLOW_INTERVAL = 3000;

WiFiClient espClient;
PubSubClient client(espClient);

enum State { RED, GREEN, YELLOW };
State currentState = RED;
State previousState = RED;
State firstState=RED;

bool isEmergency = false;
bool isPaused = false;
unsigned long previousMillis = 0;
unsigned long countdownPreviousMillis = 0;
unsigned long countdownTime = 0;
bool countdownRunning = true;

void setupWiFi();
void reconnectMQTT();
void sendState(String state);
void updateCountdownDisplay();
void showState(String state);
String getStateString(State state);
void setLightState(State state);
void handleCountdown();
void mqttCallback(char* topic, byte* payload, unsigned int length);

void setup() {
  Serial.begin(115200);
  Wire.begin(21, 22);

  display.begin(SSD1306_SWITCHCAPVCC, SCREEN_ADDRESS);
  display.clearDisplay();
  display.setTextColor(SSD1306_WHITE);

  pinMode(LED_RED, OUTPUT);
  pinMode(LED_YELLOW, OUTPUT);
  pinMode(LED_GREEN, OUTPUT);

   prefs.begin("trafficTime", false);
  RED_INTERVAL = prefs.getULong("RED", 10000);
  GREEN_INTERVAL = prefs.getULong("GREEN", 10000);
  YELLOW_INTERVAL = prefs.getULong("YELLOW", 3000);
  prefs.end();

  setupWiFi();
  client.setServer(mqtt_server, port_mqtt);
  client.setCallback(mqttCallback);

  setLightState(RED);
  countdownTime = RED_INTERVAL / 1000;
  countdownPreviousMillis = millis();
  previousMillis = millis();
  showState("RED");
  sendState("RED");
}

void loop() {
  if (!client.connected()) reconnectMQTT();
  client.loop();

  if (isEmergency) {
    static bool yellowOn = false;
    static unsigned long lastBlink = 0;
    if (millis() - lastBlink >= 500) {
      lastBlink = millis();
      yellowOn = !yellowOn;
      digitalWrite(LED_RED, LOW);
      digitalWrite(LED_GREEN, LOW);
      digitalWrite(LED_YELLOW, yellowOn ? HIGH : LOW);
    }
    return;
  }

  if (isPaused) return;

  unsigned long currentMillis = millis();
  handleCountdown();

  switch (currentState) {
    case RED:
      if (currentMillis - previousMillis >= RED_INTERVAL) {
        setLightState(GREEN);
        currentState = GREEN;
        previousMillis = currentMillis;
        countdownTime = GREEN_INTERVAL / 1000;
         countdownRunning = true;
        countdownPreviousMillis = currentMillis;
        showState("GREEN");
        sendState("GREEN");
      }
      break;
    case GREEN:
if (currentMillis - previousMillis >= GREEN_INTERVAL) {
         setLightState(YELLOW);
        currentState = YELLOW;
        previousMillis = currentMillis;
        countdownTime = YELLOW_INTERVAL / 1000;
        countdownRunning = true;
        countdownPreviousMillis = currentMillis;
        showState("YELLOW");
        sendState("YELLOW");
      }
      break;
    case YELLOW:
      if (currentMillis - previousMillis >= YELLOW_INTERVAL) {
         setLightState(RED);
        currentState = RED;
        previousMillis = currentMillis;
        countdownTime = RED_INTERVAL / 1000;
        countdownRunning = true;
        countdownPreviousMillis = currentMillis;
        showState("RED");
        sendState("RED");
      }
      break;
  }
}

void setupWiFi() {
  WiFi.begin(ssid, password);
  Serial.println("Connecting to Wifi...");
  while (WiFi.status() != WL_CONNECTED) {
    delay(500);
    Serial.print(".");
  }
  Serial.println("\nWiFi connected");
  Serial.print("Local IP: ");
  Serial.println(WiFi.localIP());
}

void reconnectMQTT() {
  while (!client.connected()) {
    Serial.print("Connecting MQTT...");
    if (client.connect(esp32_id)) {
      Serial.println("connected");
      client.subscribe(topic_subscribe);
    } else {
      Serial.print(" failed, rc=");
      Serial.println(client.state());
      delay(2000);
    }
  }
}


void mqttCallback(char* topic, byte* payload, unsigned int length) {
  String message = "";
  for (unsigned int i = 0; i < length; i++) message += (char)payload[i];
  Serial.println("MQTT Message: " + message);

  if (message.startsWith("{")) {
    DynamicJsonDocument doc(256);
    DeserializationError error = deserializeJson(doc, message);
    if (!error) {
      if (doc.containsKey("RED")) GREEN_INTERVAL = doc["RED"];
      if (doc.containsKey("GREEN")) RED_INTERVAL = doc["GREEN"];
      if (doc.containsKey("YELLOW")) YELLOW_INTERVAL = doc["YELLOW"];

      // Save to Preferences
      prefs.begin("trafficTime", false);
      prefs.putULong("RED", GREEN_INTERVAL);
      prefs.putULong("GREEN", RED_INTERVAL);
      prefs.putULong("YELLOW", YELLOW_INTERVAL);
      prefs.end();

      Serial.printf("RED: %lu, GREEN: %lu, YELLOW: %lu\n", GREEN_INTERVAL, RED_INTERVAL, YELLOW_INTERVAL);
    }
    return;
  }

  if (message == "START") {
    currentState = firstState;
    RED_INTERVAL = 10000;
    GREEN_INTERVAL = 10000;
    YELLOW_INTERVAL = 3000;

    prefs.begin("trafficTime", false);
    prefs.putULong("RED", RED_INTERVAL);
    prefs.putULong("GREEN", GREEN_INTERVAL);
    prefs.putULong("YELLOW", YELLOW_INTERVAL);
    prefs.end();
  } else if (message == "YELLOW_EMERGENCY") {
    isEmergency = true;
    isPaused = false;
    previousState = currentState;
    setLightState(YELLOW);
    showState("EMERGENCY");
    sendState("EMERGENCY");
    countdownRunning = false;
  } else if (message == "RESUME" && isEmergency) {
    isEmergency = false;
    currentState = previousState;
    setLightState(currentState);
    countdownTime = (currentState == RED ? RED_INTERVAL : currentState == GREEN ? GREEN_INTERVAL : YELLOW_INTERVAL) / 1000;
    countdownPreviousMillis = millis();
    previousMillis = millis();
    showState(getStateString(currentState));
    sendState(getStateString(currentState));
  } else if (message == "PAUSE") {
    isPaused = true;
    previousState = currentState;
    currentState = GREEN;
    setLightState(GREEN);
    showState("PAUSE");
    sendState("PAUSE");
  } else if (message == "PAUSEREVERSE") {
    isPaused = true;
    previousState = currentState;
    currentState = RED;
    setLightState(RED);
    showState("PAUSE");
    sendState("PAUSEREVERSE");
  } else if (message == "CONTINUE") {
    isPaused = false;
    currentState = previousState;
    setLightState(currentState);
    countdownTime = (currentState == RED ? RED_INTERVAL : currentState == GREEN ? GREEN_INTERVAL : YELLOW_INTERVAL) / 1000;
    countdownPreviousMillis = millis();
    previousMillis = millis();
    showState(getStateString(currentState));
    sendState(getStateString(currentState));
  } else if (message == "AMBULANCE") {
    isEmergency = false;
    isPaused = false;
    currentState = GREEN;
    setLightState(GREEN);
    countdownTime = GREEN_INTERVAL / 1000;
    countdownPreviousMillis = millis();
    previousMillis = millis();
    showState("PRIORITY");
    sendState("PRIORITY");
  }
  else if (message == "FORCE_RED") {
  isEmergency = false;
  isPaused = false;
  currentState = RED;
  setLightState(RED);
  countdownTime = 10;  
  previousMillis = millis();
  countdownPreviousMillis = millis();
  countdownRunning = true;
  showState("FORCED RED");
  sendState("FORCED RED");
}

}

void sendState(String state) {
  String payload = "{\"id\":\"" + String(esp32_id) + "\",\"state\":\"" + state + "\",\"countdown\":" + String(countdownTime) + "}";
  client.publish(topic_publish, payload.c_str());
}

void setLightState(State state) {
  digitalWrite(LED_RED, state == RED ? HIGH : LOW);
  digitalWrite(LED_YELLOW, (state == YELLOW || isEmergency) ? HIGH : LOW);
  digitalWrite(LED_GREEN, state == GREEN ? HIGH : LOW);
}

void handleCountdown() {
  unsigned long currentMillis = millis();
  if (countdownRunning && currentMillis - countdownPreviousMillis >= 1000) {
    countdownPreviousMillis = currentMillis;
    if (countdownTime > 0) {
      countdownTime--;
    } else {
      countdownRunning = false;
    }
    updateCountdownDisplay();
  }
}

void updateCountdownDisplay() {
  if (!isPaused && !isEmergency) {
    int xCenter = (SCREEN_WIDTH - (countdownTime < 10 ? 24 : 48)) / 2;
    display.setTextSize(4);
    display.setCursor(xCenter, 35);
    display.fillRect(0, 30, SCREEN_WIDTH, 34, SSD1306_BLACK);
    display.print(countdownTime);
    display.display();
  }
}

String getStateString(State state) {
  switch (state) {
    case RED: return "RED";
    case GREEN: return "GREEN";
    case YELLOW: return "YELLOW";
    default: return "UNKNOWN";
  }
}

void showState(String state) {
  display.clearDisplay();
  display.setTextSize(2);
  display.setCursor((SCREEN_WIDTH - state.length() * 12) / 2, 5);
  display.println(state);
  updateCountdownDisplay();
  display.display();
}