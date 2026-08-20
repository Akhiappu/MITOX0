#ifndef MQTT_CONNECT_H
#define MQTT_CONNECT_H

#include <Arduino.h>

void handleMQTTConnection();
void mqttLoop();
void mqttDisconnect();
bool mqttConnected();
void mqttPublishIgnition(bool ignition);
void mqttPublishStatus(const char *status);
bool mqttCommandAvailable();
String mqttGetCommand();
void mqttClearCommand();

#endif
