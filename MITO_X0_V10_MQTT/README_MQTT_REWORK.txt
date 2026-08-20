MITO X0 MQTT Power Board rework

Flow:
1. Ignition ON
2. USB_POWER ON
3. PWR_BUTTON held for 7 seconds
4. Tablet boots and starts hotspot (expected up to ~40 seconds)
5. X0 connects to the saved tablet hotspot
6. Fetches S3 configuration
7. Connects MQTT
8. MQTT commands/events operate while ignition is ON
9. Ignition OFF
10. Wait 10 seconds
11. Pulse PWR_BUTTON to turn tablet screen OFF
12. Keep USB power ON for configured mitox0_running_time
13. Independent SleepTask monitors elapsed time
14. Force USB_POWER LOW
15. Deep sleep

MQTT dependency:
- PubSubClient

Expected MQTT config keys:
- mqtt_server
- mqtt_port
- mqtt_username
- mqtt_password
- mitox0_firmware
- mitox0_running_time (seconds)

Topics:
mes/MITOX0/<device_id>/command
mes/MITOX0/<device_id>/status
mes/MITOX0/<device_id>/event

Note:
This package contains the reworked source files. Existing device_id.cpp,
SSID_manager.cpp, OTA.cpp/h, cert.h and other unchanged project files
should remain in the original project directory.
