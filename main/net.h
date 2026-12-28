/*
 * Optional Wi-Fi: internet time, and a read-only statistics page for the
 * home network at http://io-screen.local. Stays off until a network is set
 * with tools/box.py wifi.
 */
#pragma once

#include <stdbool.h>
#include <stddef.h>

void net_start(void);
/* Saves the network and connects to it; an empty ssid turns Wi-Fi off. */
void net_set_wifi(const char *ssid, const char *pass);
/* Writes the IP address if connected; returns whether it is. */
bool net_connected(char *ip, size_t n);
bool net_configured(void);
int net_last_error(void);   /* Wi-Fi disconnect reason, 0 = none */
