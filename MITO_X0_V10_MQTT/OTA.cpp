#include "OTA.h"
#include "config.h"

// #include <Update.h>
// #include <WiFi.h>

// For HTTP
NetworkClient httpclient;

long contentLength      = 0;
bool isValidContentType = false;

// S3 Bucket Config
String host = "mitox.s3.us-east-1.amazonaws.com";  // Host => bucket-name.s3.region.amazonaws.com
int port    = 80;                                            // Non https. For HTTPS 443. As of today, HTTPS doesn't work.
String bin  = "/mito_x0_display/MITO_X0.ino.bin";                      // bin file name with a slash in front.


// Utility to extract header value from headers 
String getHeaderValue(String header, String headerName) {
  return header.substring(strlen(headerName.c_str()));
}


void execOTA() {
  bool ledState = false;       // LED state for toggling
  unsigned long lastToggleTime = 0; // Timestamp for toggling

  Serial.println("Connecting to: " + String(host));
  // Connect to S3
  if (httpclient.connect(host.c_str(), port)) {
    // Connection Succeed.
    // Fetching the bin
    Serial.println("Fetching Bin: " + String(bin));

    // Get the contents of the bin file
    httpclient.print(String("GET ") + bin + " HTTP/1.1\r\n" + "Host: " + host + "\r\n" + "Cache-Control: no-cache\r\n" + "Connection: close\r\n\r\n");

    // Check what is being sent
    Serial.print(String("GET ") + bin + " HTTP/1.1\r\n" +
                "Host: " + host + "\r\n" +
                "Cache-Control: no-cache\r\n" +
                "Connection: close\r\n\r\n");

    unsigned long timeout = millis();
    while (httpclient.available() == 0) {
      // Flash LED during this waiting period
      // if (millis() - lastToggleTime >= 500) { // Toggle every 500 ms
      //   ledState = !ledState;
      //   digitalWrite(STATUS_LED, ledState);
      //   lastToggleTime = millis();
      // }

      if (millis() - timeout > 5000) {
        Serial.println("Client Timeout !");
        httpclient.stop();
        return;
      }
    }
    // Once the response is available,
    // check stuff

    /*
       Response Structure
        HTTP/1.1 200 OK
        x-amz-id-2: NVKxnU1aIQMmpGKhSwpCBh8y2JPbak18QLIfE+OiUDOos+7UftZKjtCFqrwsGOZRN5Zee0jpTd0=
        x-amz-request-id: 2D56B47560B764EC
        Date: Wed, 14 Jun 2017 03:33:59 GMT
        Last-Modified: Fri, 02 Jun 2017 14:50:11 GMT
        ETag: "d2afebbaaebc38cd669ce36727152af9"
        Accept-Ranges: bytes
        Content-Type: application/octet-stream
        Content-Length: 357280
        Server: AmazonS3

        {{BIN FILE CONTENTS}}

    */
    while (httpclient.available()) {
      // read line till /n
      String line = httpclient.readStringUntil('\n');
      // remove space, to check if the line is end of headers
      line.trim();

      // if the the line is empty,
      // this is end of headers
      // break the while and feed the
      // remaining `client` to the
      // Update.writeStream();
      if (!line.length()) {
        //headers ended
        break;  // and get the OTA started
      }

      // Check if the HTTP Response is 200
      // else break and Exit Update
      if (line.startsWith("HTTP/1.1")) {
        if (line.indexOf("200") < 0) {
          Serial.println("Got a non 200 status code from server. Exiting OTA Update.");
          break;
        }
      }

      // extract headers here
      // Start with content length
      if (line.startsWith("Content-Length: ")) {
        contentLength = atol((getHeaderValue(line, "Content-Length: ")).c_str());
        Serial.println("Got " + String(contentLength) + " bytes from server");
      }

      // Next, the content type
      if (line.startsWith("Content-Type: ")) {
        String contentType = getHeaderValue(line, "Content-Type: ");
        Serial.println("Got " + contentType + " payload.");
        if (contentType == "application/octet-stream") {
          isValidContentType = true;
        }
      }
    }
  } else {
    // Connect to S3 failed
    // May be try?
    // Probably a choppy network?
    Serial.println("Connection to " + String(host) + " failed. Please check your setup");
    // retry??
    // execOTA();
  }

  // Check what is the contentLength and if content type is `application/octet-stream`
  Serial.println("contentLength : " + String(contentLength) + ", isValidContentType : " + String(isValidContentType));

  if (contentLength && isValidContentType) {
    if (Update.begin(contentLength)) {
      Serial.println("Begin OTA. This may take 2 - 5 mins to complete. Things might be quiet for a while.. Patience!");
      size_t written = 0;

      unsigned long startTime = millis();
      // Flash LED and write OTA data in chunks
      while (written < contentLength) {
        if (httpclient.available()) {
          // Write data in chunks
          size_t size = httpclient.available();
          uint8_t buffer[128]; // Adjust buffer size as needed
          size = (size > sizeof(buffer)) ? sizeof(buffer) : size;
          size_t bytesRead = httpclient.read(buffer, size);
          written += Update.write(buffer, bytesRead);
        }

        // Check for timeout (5 min)
        if (millis() - startTime > 300000) {
          Serial.println("Timeout! Exiting OTA update");
          Serial.println("rebooting");
          shutdown();
          delay(100);
          while(1){
            ESP.restart();
            delay(100);
          }
          // break;
        }

        // Toggle LED during OTA update
        // if (millis() - lastToggleTime >= 500) { // Toggle every 500 ms
        //   ledState = !ledState;
        //   digitalWrite(STATUS_LED, ledState);
        //   lastToggleTime = millis();
        // }
      }

      if (Update.end()) {
        Serial.println("OTA done!");
        if (Update.isFinished()) {
          Serial.println("Update successfully completed. Rebooting.");
          // digitalWrite(STATUS_LED, LOW); // Turn off LED before reboot

          // /**** Start the timer for shutdown ****/
          // if (esp_timer_is_active(reboot_timerHandle)) {     
          //   esp_timer_stop(reboot_timerHandle);                // Stop timer if already running
          // }
          // esp_timer_start_once(reboot_timerHandle, OTA_REBOOT_TIMER);
          // reboot_timerrunning_flag = true;
          shutdown();
          delay(100);
          while(1){
            ESP.restart();
            delay(100);
          }
        } else {
          Serial.println("Update not finished? Something went wrong!");
          // digitalWrite(STATUS_LED, LOW);

        }
      } else {
        Serial.println("Error Occurred. Error #: " + String(Update.getError()));
        httpclient.stop(); // Clean up connection on failure
      }
    } else {
      // not enough space to begin OTA
      // Understand the partitions and
      // space availability
      Serial.println("Not enough space to begin OTA");
      // digitalWrite(STATUS_LED, LOW);
      httpclient.clear();
    }
  } else {
    Serial.println("There was no content in the response");
    // digitalWrite(STATUS_LED, LOW);
    httpclient.clear();
  }

  // digitalWrite(STATUS_LED, LOW); // Turn off LED after OTA
}


void arduino_ota(){
  ArduinoOTA
    .onStart([]() {
      String type;
      if (ArduinoOTA.getCommand() == U_FLASH) {
        type = "sketch";
      } else {  // U_SPIFFS
        type = "filesystem";
      }

      // NOTE: if updating SPIFFS this would be the place to unmount SPIFFS using SPIFFS.end()
      Serial.println("Start updating " + type);
    })
    .onEnd([]() {
      Serial.println("\nEnd");
    })
    .onProgress([](unsigned int progress, unsigned int total) {
      Serial.printf("Progress: %u%%\r", (progress / (total / 100)));
    })
    .onError([](ota_error_t error) {
      Serial.printf("Error[%u]: ", error);
      if (error == OTA_AUTH_ERROR) {
        Serial.println("Auth Failed");
      } else if (error == OTA_BEGIN_ERROR) {
        Serial.println("Begin Failed");
      } else if (error == OTA_CONNECT_ERROR) {
        Serial.println("Connect Failed");
      } else if (error == OTA_RECEIVE_ERROR) {
        Serial.println("Receive Failed");
      } else if (error == OTA_END_ERROR) {
        Serial.println("End Failed");
      }
    });

  ArduinoOTA.begin();

  Serial.println("Arduino OTA Ready");
  Serial.print("IP address: ");
  Serial.println(WiFi.localIP());
}