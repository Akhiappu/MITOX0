#include "S3.h"
#include "config.h"
#include "OTA.h"

#include <ArduinoJson.h>
#include <HTTPClient.h>

const char* config_file = "https://mitox.s3.us-east-1.amazonaws.com/config_file_mitoX.txt";

void config_file_check(bool checkFirmware) {
  if (WiFi.status() != WL_CONNECTED) {
    Serial.println("Cannot fetch config: WiFi is not connected");
    return;
  }

  HTTPClient http;
  http.setTimeout(10000);

  if (!http.begin(config_file)) {
    Serial.println("Failed to initialize HTTP client");
    return;
  }

  int httpCode = http.GET();

  if (httpCode == HTTP_CODE_OK) {
    String payload = http.getString();
    StaticJsonDocument<1024> doc;

    DeserializationError error = deserializeJson(doc, payload);
    if (error) {
      Serial.print("Failed to parse config JSON: ");
      Serial.println(error.f_str());
      http.end();
      return;
    }

    if (doc.containsKey("mitox0_firmware")) {
      OTA_firmware = doc["mitox0_firmware"].as<String>();
    }

    // MQTT configuration. Support both the new names and a few common aliases.
    if (doc.containsKey("mqtt_server")) {
      mqtt_server = doc["mqtt_server"].as<String>();
    } else if (doc.containsKey("mqtt_host")) {
      mqtt_server = doc["mqtt_host"].as<String>();
    }

    if (doc.containsKey("mqtt_port")) {
      mqtt_port = doc["mqtt_port"].as<uint16_t>();
    }

    if (doc.containsKey("mqtt_username")) {
      mqtt_username = doc["mqtt_username"].as<String>();
    } else if (doc.containsKey("mqtt_user")) {
      mqtt_username = doc["mqtt_user"].as<String>();
    }

    if (doc.containsKey("mqtt_password")) {
      mqtt_password = doc["mqtt_password"].as<String>();
    }

    // Timer is in seconds in the config file and stored internally in microseconds.
    // mitox0_running_time is the existing X0 field and represents the period
    // after the screen is turned off before USB power is killed.
    if (doc.containsKey("mitox0_running_time")) {
      uint64_t seconds = doc["mitox0_running_time"].as<uint64_t>();
      STANDBY_TIMER = seconds * 1000000ULL;
    } else if (doc.containsKey("mitox0_shutdown_time")) {
      uint64_t seconds = doc["mitox0_shutdown_time"].as<uint64_t>();
      STANDBY_TIMER = seconds * 1000000ULL;
    } else if (doc.containsKey("shutdown_timeout")) {
      uint64_t seconds = doc["shutdown_timeout"].as<uint64_t>();
      STANDBY_TIMER = seconds * 1000000ULL;
    }

    Serial.print("OTA firmware ver: ");
    Serial.println(OTA_firmware);
    Serial.print("Current firmware ver: ");
    Serial.println(firmware_version);
    Serial.print("MQTT server: ");
    Serial.println(mqtt_server);
    Serial.print("MQTT port: ");
    Serial.println(mqtt_port);
    Serial.print("STANDBY_TIMER: ");
    Serial.print(STANDBY_TIMER / 1000000ULL);
    Serial.println(" sec");

    if (checkFirmware && OTA_firmware.length() > 0) {
      if (compareFirmwareVersions(OTA_firmware, firmware_version) > 0) {
        Serial.println("Firmware upgrade required");
        execOTA();
      } else {
        Serial.println("Firmware is up to date");
      }
    }
  } else {
    Serial.print("Error fetching config file: HTTP ");
    Serial.println(httpCode);
  }

  http.end();
}

int compareFirmwareVersions(String newVersion, const char* currentVersion) {
  int newParts[3] = {0};
  int currentParts[3] = {0};

  sscanf(newVersion.c_str(), "%d.%d.%d", &newParts[0], &newParts[1], &newParts[2]);
  sscanf(currentVersion, "%d.%d.%d", &currentParts[0], &currentParts[1], &currentParts[2]);

  for (int i = 0; i < 3; i++) {
    if (newParts[i] != currentParts[i]) {
      return newParts[i] - currentParts[i];
    }
  }

  return 0;
}

void list_api_get() {
  // Retained for source compatibility. X0 no longer uses a device-list API.
}
