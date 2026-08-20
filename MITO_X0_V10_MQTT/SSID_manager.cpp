#include "SSID_manager.h"
#include "config.h"

// #include <Arduino.h>
// #include <Update.h>     // For MD5 library


void write_SSID(){
  // Open NVS in write mode
  if (preferences.begin("trassix", false)) {
    Serial.println("NVS opened successfully");

    // Write the device ID to NVS
    preferences.putString("ssid", SSID);
    Serial.println("SSID written to NVS.");
  } else {
    Serial.println("Failed to open NVS!");
  }

  preferences.end();  // Close NVS

  Serial.println("SSID successfully updated. Rebooting.");
  shutdown();
  delay(100);
  while(1){
    ESP.restart();
    delay(100);
  }
}

void load_SSID(){
  if (preferences.begin("trassix", true)) {  // `true` for read-only
    Serial.println("NVS opened successfully");

    // Read the device ID from NVS
    String stored_SSID = preferences.getString("ssid", "");

  // Copy the String content to the char array
    stored_SSID.toCharArray(SSID, sizeof(SSID));
    Serial.print("Stored SSID: ");
    Serial.println(SSID);
  } else {
    Serial.println("Failed to open NVS!");
  }

  preferences.end();  // Close NVS
}

void generatePassword(const char* ssid, char* password){
  MD5Builder md5;
  md5.begin();
  md5.add(ssid);
  md5.calculate();

  String hash = md5.toString().substring(0, 12); // Take the first 12 characters
  hash.toUpperCase();

  strncpy(password, hash.c_str(), 12);
  password[12] = '\0'; // Null-terminate the string
}