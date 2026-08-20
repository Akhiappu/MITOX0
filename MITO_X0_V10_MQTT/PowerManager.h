#ifndef POWER_MANAGER_H
#define POWER_MANAGER_H

void powerManagerBegin();
void powerManagerLoop();
void check_ignition();
void go_to_sleep(bool screen_on);
void shutdown();

#endif
