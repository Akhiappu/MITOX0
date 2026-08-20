#include "MQTT_connect.h"
#include "config.h"
#include "cert.h"
#include <WiFiClient.h>
#include <WiFiClientSecure.h>
#include <PubSubClient.h>
#include <ArduinoJson.h>

static WiFiClient mqttPlainClient;
static WiFiClientSecure mqttSecureClient;
static PubSubClient mqttPlain(mqttPlainClient);
static PubSubClient mqttSecure(mqttSecureClient);
static PubSubClient *mqttClient = &mqttPlain;

static bool mqttTls = false;
static bool mqttReady = false;
static String mqttCommandMessage;
static bool mqttCommandPending = false;
static unsigned long lastMQTTConnectionAttempt = 0;

static String commandTopic;
static String statusTopic;
static String eventTopic;
static int MQTT_RETRY_DELAY = 5000;

static void mqttCallback(char *topic, byte *payload, unsigned int length) {
  String message;
  message.reserve(length + 1);

  for (unsigned int i = 0; i < length; i++) {
    message += (char)payload[i];
  }

  Serial.print("MQTT RX [");
  Serial.print(topic);
  Serial.print("]: ");
  Serial.println(message);

  mqttCommandMessage = message;
  mqttCommandPending = true;
}

static void configureTopics() {
  String base = "mes/" + String(device_type) + "/" + String(device_id);
  commandTopic = base + "/command";
  statusTopic  = base + "/status";
  eventTopic   = base + "/event";
}

static bool validMQTTConfig() {
  return mqtt_server.length() > 0 && mqtt_port > 0;
}

static void configureMQTTClient() {
  mqttTls = (mqtt_port == 8883 || mqtt_port == 443);

  if (mqttTls) {
    mqttSecureClient.setCACert(tracknab_ssl_ca_cert);
    mqttSecureClient.setTimeout(3);
    mqttSecure.setServer(mqtt_server.c_str(), mqtt_port);
    mqttSecure.setCallback(mqttCallback);
    mqttSecure.setKeepAlive(30);
    mqttClient = &mqttSecure;
  } else {
    mqttPlainClient.setTimeout(3);
    mqttPlain.setServer(mqtt_server.c_str(), mqtt_port);
    mqttPlain.setCallback(mqttCallback);
    mqttPlain.setKeepAlive(30);
    mqttClient = &mqttPlain;
  }
}

void handleMQTTConnection() {
  if (!wifiConnected || !ignitionDetected) {
    return;
  }

  if (!validMQTTConfig()) {
    return;
  }

  if (mqttClient->connected()) {
    if (!mqttReady) {
      mqttReady = true;
      mqttClient->subscribe(commandTopic.c_str(), 1);
      mqttPublishStatus("online");
      mqttPublishIgnition(ignitionDetected);
      Serial.println("MQTT connected and subscribed");
    }
    return;
  }

  mqttReady = false;

  if (millis() - lastMQTTConnectionAttempt < MQTT_RETRY_DELAY) {
    return;
  }

  lastMQTTConnectionAttempt = millis();

  configureTopics();
  configureMQTTClient();

  String clientId = String(device_id);
  Serial.print("Connecting MQTT as ");
  Serial.println(clientId);

  bool connected = false;

  if (mqtt_username.length() > 0) {
    connected = mqttClient->connect(clientId.c_str(),
                                    mqtt_username.c_str(),
                                    mqtt_password.c_str());
  } else {
    connected = mqttClient->connect(clientId.c_str());
  }

  if (connected) {
    mqttReady = true;
    mqttClient->subscribe(commandTopic.c_str(), 1);
    mqttPublishStatus("online");
    mqttPublishIgnition(ignitionDetected);
    Serial.println("MQTT CONNECTED");
  } else {
    Serial.print("MQTT connection failed, state=");
    Serial.println(mqttClient->state());
  }
}

void mqttLoop() {
  if (!mqttClient->connected()) {
    mqttReady = false;
    return;
  }

  mqttClient->loop();
}

void mqttDisconnect() {
  if (mqttClient->connected()) {
    mqttPublishStatus("offline");
    mqttClient->disconnect();
  }
  mqttReady = false;
}

bool mqttConnected() {
  return mqttClient->connected() && mqttReady;
}

void mqttPublishIgnition(bool ignition) {
  if (!mqttClient->connected()) {
    return;
  }

  StaticJsonDocument<256> doc;
  doc["device_id"] = device_id;
  doc["firmware_ver"] = firmware_version;
  doc["type"] = device_type;
  doc["ignition"] = ignition;

  String payload;
  serializeJson(doc, payload);
  mqttClient->publish(eventTopic.c_str(), payload.c_str(), false);
}

void mqttPublishStatus(const char *status) {
  if (!mqttClient->connected()) {
    return;
  }

  StaticJsonDocument<256> doc;
  doc["device_id"] = device_id;
  doc["firmware_ver"] = firmware_version;
  doc["type"] = device_type;
  doc["status"] = status;
  doc["ignition"] = ignitionDetected;

  String payload;
  serializeJson(doc, payload);
  mqttClient->publish(statusTopic.c_str(), payload.c_str(), false);
}

bool mqttCommandAvailable() {
  return mqttCommandPending;
}

String mqttGetCommand() {
  return mqttCommandMessage;
}

void mqttClearCommand() {
  mqttCommandMessage = "";
  mqttCommandPending = false;
}
