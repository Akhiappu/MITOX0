#include "PowerManager.h"
#include "config.h"
#include "OTA.h"
#include "Wifi_connect.h"
#include "MQTT_connect.h"
#include "SSID_manager.h"
#include "S3.h"

#include <ArduinoJson.h>
#include <WiFi.h>
#include <ArduinoOTA.h>
#include <esp_timer.h>

// ============================================================
// MITO X0 POWER MANAGER
//
// IGNITION ON
//   -> POWERDOWN
//   -> USB power ON
//   -> PWR_BUTTON held for 7 sec
//   -> TURN_ON
//   -> wait for tablet hotspot / WiFi / MQTT
//   -> RUNNING
//
// IGNITION OFF
//   -> wait 10 sec
//   -> tablet screen OFF
//   -> STANDBY_ON
//   -> keep USB power ON
//   -> SleepTask waits for STANDBY_TIMER
//   -> USB power OFF
//   -> deep sleep
//
// If ignition comes ON again while waiting in STANDBY_ON,
// the tablet is NOT woken with a separate button press.
// USB power is first turned OFF and the normal POWERDOWN
// sequence starts again as a completely fresh boot.
// ============================================================


// -------------------------
// Hardware pins
// -------------------------
#define FAN_POWER       3
#define USB_POWER       1
#define PWR_BUTTON      10
#define PAIR_BUTTON     9
#define IGN_DET_PIN     GPIO_NUM_0


// -------------------------
// Timing
// -------------------------

// Tablet power button must be held for 7 seconds.
static const unsigned long POWER_ON_DELAY = 7 * 1000UL;

// Expected tablet boot + hotspot startup time.
// This is NOT a hard timeout; WiFi keeps retrying after 40 sec.
static const unsigned long TABLET_BOOT_DELAY = 40 * 1000UL;

// Wait 10 seconds after ignition OFF before turning
// the tablet screen OFF.
static const unsigned long SCREEN_OFF_DELAY = 10 * 1000UL;

// Safety timeout if ignition disappears while still in POWERDOWN.
static const unsigned long POWERDOWN_STATE_TO_SLEEP = 10 * 1000UL;

// SleepTask checks the shutdown deadline once per second.
static const unsigned long SLEEP_MONITOR_PERIOD = 1000UL;

// Short power-button pulse used for screen OFF.
static const unsigned long SCREEN_BUTTON_PRESS_TIME = 100UL;


// -------------------------
// Power state variables
// -------------------------
static unsigned long stateStartTime = 0;

// Start of the 10-second screen-off delay.
static unsigned long ignitionOffStartTime = 0;

// True while waiting for the 10-second screen-off delay.
static bool isWaitingForDelay = false;

// Indicates that the tablet screen has been turned OFF.
static bool tabletScreenOff = false;

// Prevent repeated execution of the final USB shutdown.
static bool shutdownStarted = false;


// -------------------------
// FreeRTOS task handles
// -------------------------
static TaskHandle_t sleepTaskHandle = NULL;
static TaskHandle_t WiFiTaskHandle = NULL;


// -------------------------
// Internal functions
// -------------------------
static void SleepTask(void *parameter);
static void WiFiTask(void *parameter);

static void handle_POWERDOWN();
static void handle_TURN_ON();
static void handle_RUNNING();
static void handle_STANDBY_ON();

static void force_usb_shutdown();
static void handleMQTTCommands();


// ============================================================
// Start Power Manager tasks
// ============================================================
void powerManagerBegin()
{
  stateStartTime = millis();

  // SleepTask is independent of WiFi/MQTT and guarantees that
  // USB power will eventually be switched OFF.
  xTaskCreatePinnedToCore(
      SleepTask,
      "SleepTask",
      4096,
      NULL,
      3,
      &sleepTaskHandle,
      0
  );

  // WiFiTask handles the tablet hotspot connection.
  xTaskCreatePinnedToCore(
      WiFiTask,
      "WiFiTask",
      6144,
      NULL,
      2,
      &WiFiTaskHandle,
      0
  );

  Serial.println("PowerManager initialized");
}


// ============================================================
// Main Power Manager loop
//
// This is called continuously from the Arduino loop().
// ============================================================
void powerManagerLoop()
{
  // Update ignition state and detect ON/OFF transitions.
  check_ignition();

  // Keep Arduino OTA responsive while WiFi is connected.
  if (wifiConnected) {
    ArduinoOTA.handle();
  }

  // Keep MQTT alive and process incoming MQTT messages.
  if (mqttConnected()) {
    mqttLoop();
  }

  // Run the current power state.
  switch (currentState) {

    case POWERDOWN:
      handle_POWERDOWN();
      break;

    case TURN_ON:
      handle_TURN_ON();
      break;

    case RUNNING:
      handle_RUNNING();
      break;

    case STANDBY_ON:
      handle_STANDBY_ON();
      break;
  }

  // Process commands received through MQTT.
  handleMQTTCommands();

  // Execute OTA when requested through MQTT.
  if (OTA_enable && wifiConnected) {

    OTA_enable = false;

    Serial.println("MQTT requested OTA update");

    execOTA();
  }

  // Execute reboot when requested through MQTT.
  if (reboot) {

    reboot = false;

    shutdown();

    delay(100);

    ESP.restart();
  }
}


// ============================================================
// WiFi Task
//
// The tablet provides the WiFi hotspot.
//
// This task only handles connectivity. It does NOT control
// the final USB shutdown.
// ============================================================
static void WiFiTask(void *parameter)
{
  (void)parameter;

  Serial.println("WiFiTask started");

  for (;;) {

    if (ignitionDetected &&
        (currentState == POWERDOWN ||
         currentState == TURN_ON ||
         currentState == RUNNING)) {

      // Try to connect to the tablet hotspot.
      handleWiFiConnection();

    }
    else if (!ignitionDetected && wifiConnected) {

      // Vehicle is OFF, so network connections are no longer
      // needed.
      mqttDisconnect();

      WiFi.disconnect(false, false);

      wifiConnected = false;
    }

    vTaskDelay(250 / portTICK_PERIOD_MS);
  }
}


// ============================================================
// SleepTask
//
// This is the independent safety mechanism for USB shutdown.
//
// It does not depend on:
//   - WiFi
//   - MQTT
//   - OTA
//   - Arduino loop()
//
// Total shutdown time from ignition OFF:
//
//   10 sec screen-off delay
//        +
//   STANDBY_TIMER
//
// Example:
//   STANDBY_TIMER = 4 hours
//
// USB power is commanded OFF after approximately:
//   10 seconds + 4 hours
// ============================================================
static void SleepTask(void *parameter)
{
  (void)parameter;

  // Local timer owned only by SleepTask.
  unsigned long localIgnitionOffStart = 0;

  Serial.println(
      "SleepTask started - independent USB shutdown monitor"
  );

  for (;;) {

    if (!ignitionDetected) {

      // Start measuring the ignition-OFF period.
      if (localIgnitionOffStart == 0) {
        localIgnitionOffStart = millis();
      }

      // Convert milliseconds to microseconds so this can be
      // compared directly with STANDBY_TIMER.
      uint64_t elapsedUs =
          (uint64_t)(millis() - localIgnitionOffStart) * 1000ULL;

      ignition_long_debounce =
          (unsigned long)(elapsedUs / 1000000ULL);

      // The first 10 seconds are used for the screen-off delay.
      // STANDBY_TIMER starts after that.
      uint64_t totalTimeoutUs =
          ((uint64_t)SCREEN_OFF_DELAY * 1000ULL) +
          STANDBY_TIMER;

      // Force USB OFF once the complete timeout expires.
      if (STANDBY_TIMER > 0 &&
          elapsedUs >= totalTimeoutUs &&
          !shutdownStarted) {

        shutdownStarted = true;

        Serial.println(
            "SleepTask: configured shutdown timeout reached"
        );

        force_usb_shutdown();
      }

    }
    else {

      // Ignition returned, so cancel the pending shutdown timer.
      localIgnitionOffStart = 0;

      ignition_long_debounce = 0;

      shutdownStarted = false;
    }

    vTaskDelay(
        SLEEP_MONITOR_PERIOD / portTICK_PERIOD_MS
    );
  }
}


// ============================================================
// Ignition detection
//
// Ignition input is active LOW.
//
// A 50 ms debounce prevents electrical noise from creating
// false ON/OFF transitions.
// ============================================================
void check_ignition()
{
  static bool previousIgnitionState = false;
  static unsigned long lastDebounceTime = 0;
  static bool first_boot = true;

  const unsigned long debounceDelay = 50;

  bool currentIgnitionState =
      (digitalRead(IGN_DET_PIN) == LOW);

  // Start debounce when the input changes.
  if (currentIgnitionState != previousIgnitionState) {
    lastDebounceTime = millis();
  }

  // Accept the new state after it remains stable for 50 ms.
  if ((millis() - lastDebounceTime >= debounceDelay) &&
      currentIgnitionState != ignitionDetected) {

    ignitionDetected = currentIgnitionState;


    // --------------------------------------------------------
    // IGNITION ON
    // --------------------------------------------------------
    if (ignitionDetected) {

      Serial.println("Ignition ON detected");

      // Cancel any pending shutdown.
      shutdownStarted = false;

      ignitionOffStartTime = 0;
      isWaitingForDelay = false;

      // Every new ignition ON is treated as a fresh boot.
      //
      // If this is not the first boot, force USB power OFF
      // first so POWERDOWN starts from a known state.
      if (!first_boot) {

        Serial.println(
            "Starting fresh tablet boot sequence"
        );

        digitalWrite(PWR_BUTTON, LOW);
        digitalWrite(USB_POWER, LOW);

        delay(100);
      }

      // Always enter POWERDOWN.
      //
      // POWERDOWN will turn USB ON and hold the tablet
      // power button for 7 seconds.
      currentState = POWERDOWN;
      stateStartTime = millis();

      tabletScreenOff = false;

      first_boot = false;

      mqttPublishIgnition(true);
    }


    // --------------------------------------------------------
    // IGNITION OFF
    // --------------------------------------------------------
    else {

      Serial.println("Ignition OFF detected");

      // Start the screen-off delay.
      ignitionOffStartTime = millis();

      isWaitingForDelay = false;

      // Allow SleepTask to start its independent shutdown timer.
      shutdownStarted = false;

      // Keep the state machine alive long enough to perform
      // the 10-second screen-off action.
      if (currentState == POWERDOWN ||
          currentState == TURN_ON ||
          currentState == RUNNING) {

        currentState = RUNNING;
      }

      mqttPublishIgnition(false);
    }
  }

  previousIgnitionState = currentIgnitionState;
}


// ============================================================
// POWERDOWN
//
// Fresh tablet boot:
//
//   USB_POWER ON
//       |
//   PWR_BUTTON ON
//       |
//     7 sec
//       |
//   PWR_BUTTON OFF
//       |
//   TURN_ON
// ============================================================
static void handle_POWERDOWN()
{
  static bool bootSequenceStarted = false;

  // If ignition disappears before boot completes, don't leave
  // USB power ON indefinitely.
  if (!ignitionDetected) {

    if (millis() - stateStartTime >=
        POWERDOWN_STATE_TO_SLEEP) {

      force_usb_shutdown();
    }

    return;
  }

  // Start the fresh tablet boot sequence.
  if (!bootSequenceStarted) {

    bootSequenceStarted = true;

    stateStartTime = millis();

    // Turn tablet USB power ON.
    digitalWrite(USB_POWER, HIGH);

    // Press and hold tablet power button.
    digitalWrite(PWR_BUTTON, HIGH);

    Serial.println(
        "USB power ON - tablet power button pressed"
    );
  }

  // Release tablet power button after 7 seconds.
  if (millis() - stateStartTime >= POWER_ON_DELAY) {

    digitalWrite(PWR_BUTTON, LOW);

    stateStartTime = millis();

    currentState = TURN_ON;

    bootSequenceStarted = false;

    Serial.println(
        "Tablet power button released after 7 seconds"
    );

    Serial.println(
        "Waiting for tablet hotspot "
        "(up to 40 seconds expected)"
    );
  }
}


// ============================================================
// TURN_ON
//
// Tablet is booting and starting its hotspot.
//
// There is NO blocking 40-second delay here.
// WiFiTask keeps retrying in parallel.
//
// If WiFi/MQTT become available earlier, continue immediately.
// If the tablet takes longer than 40 seconds, keep retrying.
// ============================================================
static void handle_TURN_ON()
{
  if (wifiConnected && mqttConnected()) {

    currentState = RUNNING;

    stateStartTime = millis();

    Serial.println(
        "Tablet hotspot + WiFi + MQTT ready"
    );

    return;
  }

  // 40 seconds is only an expected boot time.
  // It is not a failure condition.
  if (millis() - stateStartTime >= TABLET_BOOT_DELAY) {

    static bool reported = false;

    if (!reported) {

      Serial.println(
          "40 seconds elapsed; continuing WiFi retries"
      );

      reported = true;
    }
  }
}


// ============================================================
// RUNNING
//
// Normal operating state.
//
// When ignition goes OFF:
//
//   wait 10 seconds
//        |
//   press PWR_BUTTON for 100 ms
//        |
//   screen OFF
//        |
//   STANDBY_ON
//
// USB power remains ON.
// SleepTask handles the final shutdown.
// ============================================================
static void handle_RUNNING()
{
  // This timer is ONLY for the 10-second screen-off delay.
  static unsigned long ignitionLowStartTime = 0;

  if (!ignitionDetected) {

    // Start the 10-second delay once.
    if (!isWaitingForDelay) {

      ignitionLowStartTime = millis();

      isWaitingForDelay = true;

      Serial.println(
          "Ignition OFF - waiting 10 seconds "
          "before screen OFF..."
      );
    }

    // Turn the tablet screen OFF after 10 seconds.
    if (millis() - ignitionLowStartTime >=
        SCREEN_OFF_DELAY) {

      digitalWrite(PWR_BUTTON, HIGH);

      delay(SCREEN_BUTTON_PRESS_TIME);

      digitalWrite(PWR_BUTTON, LOW);

      Serial.println(
          "Tablet screen OFF"
      );

      tabletScreenOff = true;

      // USB remains ON.
      currentState = STANDBY_ON;

      stateStartTime = millis();

      isWaitingForDelay = false;

      ignitionOffStartTime = millis();
    }

  }
  else {

    // Ignition returned before the 10-second delay finished.
    // check_ignition() has already moved the state to POWERDOWN.
    isWaitingForDelay = false;
  }
}


// ============================================================
// STANDBY_ON
//
// Tablet screen is OFF.
// USB power is still ON.
//
// SleepTask independently monitors STANDBY_TIMER.
// ============================================================
static void handle_STANDBY_ON()
{
  // No shutdown logic here.
  //
  // SleepTask owns the final USB shutdown.
  //
  // If ignition returns, check_ignition() forces:
  //
  //   USB OFF
  //   -> POWERDOWN
  //   -> fresh 7-second boot
}


// ============================================================
// Force final USB shutdown
//
// Called by SleepTask when the configured timeout expires.
//
// There is no physical feedback for USB power, so the firmware
// can only guarantee that USB_POWER is commanded LOW.
// ============================================================
static void force_usb_shutdown()
{
  // Never shut down if ignition has already returned.
  if (ignitionDetected) {

    shutdownStarted = false;

    Serial.println(
        "USB shutdown cancelled - ignition is ON"
    );

    return;
  }

  Serial.println(
      "FORCING USB POWER OFF"
  );

  // Make sure tablet power button is not being pressed.
  digitalWrite(PWR_BUTTON, LOW);

  // Remove power from the tablet.
  digitalWrite(USB_POWER, LOW);

  delay(100);

  // Explicitly drive LOW again.
  digitalWrite(USB_POWER, LOW);

  // Network is no longer required.
  WiFi.disconnect(false, false);

  wifiConnected = false;

  Serial.println(
      "USB POWER OFF commanded"
  );

  // Put X0 itself into deep sleep.
  go_to_sleep(false);
}


// ============================================================
// General shutdown
//
// Used for a software reboot command.
// ============================================================
void shutdown()
{
  digitalWrite(PWR_BUTTON, LOW);

  digitalWrite(USB_POWER, LOW);

  delay(100);

  digitalWrite(USB_POWER, LOW);

  mqttDisconnect();

  WiFi.disconnect(true, true);
}


// ============================================================
// Enter ESP32 deep sleep
//
// USB power is explicitly OFF before sleeping.
//
// Ignition input is the wake-up source.
// ============================================================
void go_to_sleep(bool screen_on)
{
  (void)screen_on;

  digitalWrite(PWR_BUTTON, LOW);

  digitalWrite(USB_POWER, LOW);

  delay(100);

  digitalWrite(USB_POWER, LOW);

  Serial.println(
      "ENTERING DEEP SLEEP"
  );

  // Wake when ignition becomes LOW.
  esp_deep_sleep_enable_gpio_wakeup(
      1ULL << IGN_DET_PIN,
      ESP_GPIO_WAKEUP_GPIO_LOW
  );

  gpio_set_direction(
      IGN_DET_PIN,
      GPIO_MODE_INPUT
  );

  delay(50);

  esp_deep_sleep_start();
}


// ============================================================
// MQTT command handler
//
// Existing command names are retained so no other source file
// needs to change.
// ============================================================
static void handleMQTTCommands()
{
  if (!mqttCommandAvailable()) {
    return;
  }

  String message = mqttGetCommand();

  StaticJsonDocument<512> doc;

  DeserializationError error =
      deserializeJson(doc, message);

  if (error) {

    Serial.print(
        "Failed to parse MQTT command: "
    );

    Serial.println(error.f_str());

    mqttClearCommand();

    return;
  }


  // ----------------------------------------------------------
  // WiFi SSID update
  // ----------------------------------------------------------
  if (doc.containsKey("SSID")) {

    const char *newSSID =
        doc["SSID"];

    if (newSSID &&
        strlen(newSSID) > 0 &&
        strcmp(SSID, newSSID) != 0) {

      strncpy(
          SSID,
          newSSID,
          sizeof(SSID) - 1
      );

      SSID[sizeof(SSID) - 1] = '\0';

      write_SSID();

      generatePassword(
          SSID,
          PASS
      );

      Serial.println(
          "MQTT: WiFi SSID updated"
      );
    }
  }


  // ----------------------------------------------------------
  // OTA command
  // ----------------------------------------------------------
  if (doc.containsKey("OTA_enable")) {

    OTA_enable =
        doc["OTA_enable"].as<bool>();
  }


  // ----------------------------------------------------------
  // Reboot command
  // ----------------------------------------------------------
  if (doc.containsKey("reboot")) {

    reboot =
        doc["reboot"].as<bool>();
  }


  // ----------------------------------------------------------
  // Existing application flags
  // ----------------------------------------------------------
  if (doc.containsKey("trip_start")) {
    trip_start =
        doc["trip_start"].as<bool>();
  }

  if (doc.containsKey("trip_end")) {
    trip_end =
        doc["trip_end"].as<bool>();
  }

  if (doc.containsKey("breakdown")) {
    breakdown =
        doc["breakdown"].as<bool>();
  }


  // Command has been consumed.
  mqttClearCommand();
}
