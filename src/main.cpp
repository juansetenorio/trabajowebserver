#include <Arduino.h>
#include <WiFi.h>
#include <WebServer.h>
#include <stdlib.h>
#include <ClosedCube_HDC1080.h>
#include "data.h"
#include "Settings.h"
#include <Wire.h>
#include "UbidotsEsp32Mqtt.h"

#define BUTTON_LEFT 0        // btn activo en bajo
#define LONG_PRESS_TIME 3000 // 3000 milis = 3s

WebServer server(80);

Settings settings;
int lastState = LOW;
int currentState;
unsigned long pressedTime = 0;
unsigned long releasedTime = 0;

const char *UBIDOTS_TOKEN = "BBUS-UkzwtuzBxN30Phv4rvmweu6rghq4nU";
const char *DEVICE_LABEL = "esp32";
const char *VARIABLE_LABEL_TEMP = "temperatura";
const char *VARIABLE_LABEL_HUM = "humedad";

const int PUBLISH_FREQUENCY = 5000; // 5 segundos

unsigned long timer;
Ubidots ubidots(UBIDOTS_TOKEN);

// ---- Sensor HDC1080 ----
ClosedCube_HDC1080 hdc1080;

void load404();
void loadIndex();
void loadFunctionsJS();
void restartESP();
void saveSettings();
bool is_STA_mode();
void AP_mode_onRst();
void STA_mode_onRst();
void detect_long_press();
void callback(char *topic, byte *payload, unsigned int length);

void startAP()
{
  WiFi.disconnect();
  delay(19);
  Serial.println("Starting WiFi Access Point (AP)");
  WiFi.softAP("fabio_AP", "facil123");
  IPAddress IP = WiFi.softAPIP();
  Serial.print("AP IP address: ");
  Serial.println(IP);
}

void start_STA_client()
{
  WiFi.softAPdisconnect(true);
  WiFi.disconnect();
  delay(100);
  Serial.println("Starting WiFi Station Mode");
  WiFi.begin((const char *)settings.ssid.c_str(), (const char *)settings.password.c_str());
  WiFi.mode(WIFI_STA);

  int cnt = 0;
  while (WiFi.status() != WL_CONNECTED)
  {
    delay(500);
    if (cnt == 100)
      AP_mode_onRst();
    cnt++;
    Serial.println("attempt # " + (String)cnt);
  }

  WiFi.setAutoReconnect(true);
  Serial.println(F("WiFi connected"));
  Serial.println(F("IP address: "));
  Serial.println(WiFi.localIP());
  pressedTime = millis();

  ubidots.setCallback(callback);
  ubidots.setup();
  ubidots.reconnect();

  timer = millis();
}

void setup()
{
  Serial.begin(115200);
  delay(2000);

  EEPROM.begin(4096);
  pinMode(BUTTON_LEFT, INPUT_PULLUP);

  settings.load();
  settings.info();

  // ---- Inicializar I²C en pines 21 (SDA) y 22 (SCL) ----
  Wire.begin(21, 22);

  // ---- Inicializar sensor HDC1080 ----
  hdc1080.begin(0x40); // Dirección I²C por defecto

  Serial.println("HDC1080 iniciado en SDA=21, SCL=22");

  if (is_STA_mode())
  {
    start_STA_client();
  }
  else
  {
    startAP();
    server.onNotFound(load404);
    server.on("/", loadIndex);
    server.on("/index.html", loadIndex);
    server.on("/functions.js", loadFunctionsJS);
    server.on("/settingsSave.json", saveSettings);
    server.on("/restartESP.json", restartESP);
    server.begin();
    Serial.println("HTTP server started");
  }
}

void loop()
{
  if (is_STA_mode())
  {
    if (!ubidots.connected())
    {
      ubidots.reconnect();
    }
    if (labs((long)(millis() - timer)) > PUBLISH_FREQUENCY)
    {
      float temp = hdc1080.readTemperature();
      float hum = hdc1080.readHumidity();

      Serial.printf("Temp: %.2f °C  Hum: %.2f %%\n", temp, hum);

      ubidots.add(VARIABLE_LABEL_TEMP, temp);
      ubidots.add(VARIABLE_LABEL_HUM, hum);
      ubidots.publish(DEVICE_LABEL);

      timer = millis();
    }
    ubidots.loop();
  }
  else
    server.handleClient();

  delay(10);
  detect_long_press();
}

void load404()
{
  server.send(200, "text/html", data_get404());
}

void loadIndex()
{
  server.send(200, "text/html", data_getIndexHTML());
}

void loadFunctionsJS()
{
  server.send(200, "text/javascript", data_getFunctionsJS());
}

void restartESP()
{
  server.send(200, "text/json", "true");
  ESP.restart();
}

void saveSettings()
{
  if (server.hasArg("ssid"))
    settings.ssid = server.arg("ssid");
  if (server.hasArg("password"))
    settings.password = server.arg("password");

  settings.save();
  server.send(200, "text/json", "true");
  STA_mode_onRst();
}

bool is_STA_mode()
{
  if (EEPROM.read(flagAdr))
    return true;
  else
    return false;
}

void AP_mode_onRst()
{
  EEPROM.write(flagAdr, 0);
  EEPROM.commit();
  delay(100);
  ESP.restart();
}

void STA_mode_onRst()
{
  EEPROM.write(flagAdr, 1);
  EEPROM.commit();
  delay(100);
  ESP.restart();
}

void detect_long_press()
{
  currentState = digitalRead(BUTTON_LEFT);

  if (lastState == HIGH && currentState == LOW)
    pressedTime = millis();
  else if (lastState == LOW && currentState == HIGH)
  {
    releasedTime = millis();
    long pressDuration = releasedTime - pressedTime;
    if (pressDuration > LONG_PRESS_TIME)
    {
      Serial.println("(Hard reset) returning to AP mode");
      delay(500);
      AP_mode_onRst();
    }
  }
  lastState = currentState;
}

void callback(char *topic, byte *payload, unsigned int length)
{
  Serial.print("Message arrived [");
  Serial.print(topic);
  Serial.print("] ");
  for (int i = 0; i < length; i++)
  {
    Serial.print((char)payload[i]);
  }
  Serial.println();
}