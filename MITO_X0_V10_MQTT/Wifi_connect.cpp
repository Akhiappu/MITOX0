#include "Wifi_connect.h"
#include "config.h"
#include "S3.h"
#include "MQTT_connect.h"
#include "OTA.h"

static bool configLoaded = false;
static unsigned long lastConfigAttempt = 0;
static const unsigned long WIFI_RETRY_DELAY_LOCAL = 5000UL;
static const unsigned long CONFIG_RETRY_DELAY_LOCAL = 30000UL;

const unsigned long wifiAttemptInterval = 10 * 1000UL;
unsigned long lastWiFiCheck = 0;

bool attemptWiFiConnection(bool isOpenNetwork) {
  if (WiFi.status() == WL_CONNECTED) {
    return true;
  }

  WiFi.disconnect(false, false);
  WiFi.setHostname(device_id);
  WiFi.mode(WIFI_STA);

  if (isOpenNetwork) {
    Serial.print("Attempting tablet/default open network: ");
    Serial.println(default_SSID);
    WiFi.begin(default_SSID);
  } else {
    Serial.print("Attempting tablet hotspot: ");
    Serial.println(SSID);
    WiFi.begin(SSID, PASS);
  }

  unsigned long startTime = millis();
  while (millis() - startTime < wifiAttemptInterval) {
    if (WiFi.status() == WL_CONNECTED) {
      Serial.println("Connected to WiFi!");
      Serial.printf("Signal Strength: %d dBm\n", WiFi.RSSI());
      return true;
    }
    vTaskDelay(250 / portTICK_PERIOD_MS);
  }

  return false;
}

void handleWiFiConnection() {
  if (WiFi.status() == WL_CONNECTED) {
    if (!wifiConnected) {
      wifiConnected = true;
      Serial.println("WiFi connection established");
      arduino_ota();
      configLoaded = false;
      lastConfigAttempt = 0;
    }
  } else if (wifiConnected) {
    Serial.println("WiFi disconnected");
    wifiConnected = false;
    mqttDisconnect();
    configLoaded = false;
  }

  if (millis() - lastWiFiAttempt < WIFI_RETRY_DELAY_LOCAL) {
    return;
  }

  lastWiFiAttempt = millis();

  // Prefer the saved tablet hotspot. If no saved SSID exists, use the
  // default/open provisioning network.
  bool openNetwork = (SSID[0] == '\0');
  isOpenNetwork = openNetwork;

  if (attemptWiFiConnection(openNetwork)) {
    wifiConnected = true;
    Serial.println("WiFiTask: Tablet hotspot connected");
  }

  if (wifiConnected && !configLoaded &&
      millis() - lastConfigAttempt >= CONFIG_RETRY_DELAY_LOCAL) {
    lastConfigAttempt = millis();
    Serial.println("Fetching MQTT configuration from S3...");
    config_file_check(false);

    if (mqtt_server.length() > 0) {
      configLoaded = true;
      Serial.println("MQTT configuration loaded");
    }
  }

  if (wifiConnected && configLoaded && ignitionDetected) {
    handleMQTTConnection();
  }
}
