/*
  MITO X0 Power Board - MQTT

  Tablet startup:
    Ignition ON -> USB power ON -> PWR_BUTTON held 7 sec
    -> tablet boots and starts hotspot (up to ~40 sec)
    -> X0 connects WiFi -> fetches S3 config -> connects MQTT

  Tablet shutdown:
    Ignition OFF -> wait 10 sec -> screen OFF
    -> keep USB powered for configured STANDBY_TIMER
    -> SleepTask forces USB OFF -> deep sleep
*/

#include "config.h"
#include "device_id.h"
#include "OTA.h"
#include "Wifi_connect.h"
#include "MQTT_connect.h"
#include "SSID_manager.h"
#include "S3.h"
#include "PowerManager.h"

#define FAN_POWER       3
#define USB_POWER       1
#define PWR_BUTTON      10
#define PAIR_BUTTON     9
#define IGN_DET_PIN     GPIO_NUM_0

void setup() {
  Serial.begin(115200);
  delay(500);

  Serial.print("\nv");
  Serial.println(firmware_version);

  pinMode(FAN_POWER, OUTPUT);
  pinMode(USB_POWER, OUTPUT);
  pinMode(PWR_BUTTON, OUTPUT);
  pinMode(PAIR_BUTTON, INPUT);
  pinMode(IGN_DET_PIN, INPUT_PULLUP);

  digitalWrite(FAN_POWER, LOW);
  digitalWrite(USB_POWER, LOW);
  digitalWrite(PWR_BUTTON, LOW);

  load_dev_id();

  // Default/open provisioning network.
  strcpy(default_SSID, "XD000QA");

  load_SSID();
  if (SSID[0] == '\0') {
    isOpenNetwork = true;
  } else {
    isOpenNetwork = false;
    generatePassword(SSID, PASS);
  }

  check_ignition();
  delay(100);
  check_ignition();

  if (!ignitionDetected) {
    Serial.println("Ignition OFF at boot");
    go_to_sleep(false);
  }

  powerManagerBegin();
  Serial.println("MITO X0 Power Board ready");
}

void loop() {
  powerManagerLoop();
  delay(5);
}
