#include "device_id.h"
#include "config.h" 

// #include <Preferences.h>


void write_dev_id(){
  // Open NVS in write mode
  if (preferences.begin("trassix", false)) {
    Serial.println("NVS opened successfully");

    // Write the device ID to NVS
    preferences.putString("device_id", Device_id);
    Serial.println("Device ID written to NVS.");
  } else {
    Serial.println("Failed to open NVS!");
  }

  preferences.end();  // Close NVS
}

void load_dev_id(){
  if (preferences.begin("trassix", true)) {  // `true` for read-only
    Serial.println("NVS opened successfully");

    // Read the device ID from NVS
    String storedDeviceID = preferences.getString("device_id", "not-found");

  // Copy the String content to the char array
    storedDeviceID.toCharArray(device_id, sizeof(device_id));
    Serial.print("Stored Device ID: ");
    Serial.println(device_id);
  } else {
    Serial.println("Failed to open NVS!");
  }

  preferences.end();  // Close NVS
}


