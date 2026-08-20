#ifndef OTA_H
#define OTA_H

#include <Arduino.h>
// #include <ESPmDNS.h>


String getHeaderValue(String, String);
extern void execOTA();
void arduino_ota();

#endif
