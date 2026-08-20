#ifndef S3_H
#define S3_H

#include <Arduino.h>

void config_file_check(bool checkFirmware);
int compareFirmwareVersions(String, const char*);
void list_api_get();

#endif
