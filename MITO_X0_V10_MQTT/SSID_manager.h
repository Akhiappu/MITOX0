#ifndef SSID_MANAGER_H
#define SSID_MANAGER_H

#include <Preferences.h>

extern Preferences preferences;


void write_SSID();
void load_SSID();
void generatePassword(const char*, char*);

#endif