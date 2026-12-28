#pragma once

#include <stdbool.h>

void ble_scan_start(void);
bool ble_scan_active(void);
/* Starts listening again if it ever stopped; call often. */
void ble_scan_poll(void);
