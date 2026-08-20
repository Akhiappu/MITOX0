#ifndef CONFIG_H
#define CONFIG_H

#include <Arduino.h>
#include <WiFi.h>
#include <Update.h>
#include <ArduinoOTA.h>
#include <Preferences.h>
#include <esp_timer.h>

#define firmware_version  "5.7"
#define device_type       "MITOX0"
#define uS_TO_S_FACTOR    1000000ULL

extern const char *Device_id;
extern char device_id[12];
extern char default_SSID[10];
extern char SSID[15];
extern char PASS[20];

extern String OTA_firmware;
extern String mqtt_server;
extern String mqtt_username;
extern String mqtt_password;
extern uint16_t mqtt_port;

extern uint64_t STANDBY_TIMER;
extern uint64_t OTA_REBOOT_TIMER;
extern uint64_t TRIP_END_TIMER;
extern uint64_t WAITING_TIMER;

extern bool ignitionDetected;
extern bool trip_end;
extern bool trip_start;
extern bool OTA_enable;
extern bool reboot;
extern bool breakdown;
extern bool isOpenNetwork;
extern bool wifiConnected;

extern Preferences preferences;

enum PowerState {
  POWERDOWN,
  TURN_ON,
  RUNNING,
  STANDBY_ON
};
extern PowerState currentState;

extern unsigned long lastWiFiAttempt;
extern unsigned long ignition_long_debounce;

void shutdown();

#endif
