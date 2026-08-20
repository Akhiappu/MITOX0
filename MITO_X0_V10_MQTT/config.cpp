#include "config.h"

const char *Device_id = nullptr;

char device_id[12] = {0};
char default_SSID[10] = {0};
char SSID[15] = {0};
char PASS[20] = {0};

String OTA_firmware = "";
String mqtt_server = "";
String mqtt_username = "";
String mqtt_password = "";
uint16_t mqtt_port = 1883;

uint64_t STANDBY_TIMER    = 1ULL * 60ULL * 60ULL * 1000000ULL;
uint64_t OTA_REBOOT_TIMER = 2ULL * 60ULL * 1000000ULL;
uint64_t TRIP_END_TIMER   = 0;
uint64_t WAITING_TIMER    = 0;

bool ignitionDetected = false;
bool trip_end = false;
bool trip_start = false;
bool OTA_enable = false;
bool reboot = false;
bool breakdown = false;
bool isOpenNetwork = false;
bool wifiConnected = false;

Preferences preferences;
PowerState currentState = POWERDOWN;

unsigned long lastWiFiAttempt = 0;
unsigned long ignition_long_debounce = 0;
