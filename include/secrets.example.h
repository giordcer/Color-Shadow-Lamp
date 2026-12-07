#pragma once

// Copy this file to include/secrets.h and fill in the values.
// include/secrets.h is listed in .gitignore and must not be committed.
//
// The ESP32-C3 radio is 2.4 GHz only. Point MQTT at an address the lamp can
// reach on the LAN (the host running Mosquitto, not a Docker-only address).
// Settings saved from the lamp's web UI override these defaults.

#ifndef SECRET_WIFI_SSID
#define SECRET_WIFI_SSID ""
#endif

#ifndef SECRET_WIFI_PASSWORD
#define SECRET_WIFI_PASSWORD ""
#endif

#ifndef SECRET_MQTT_HOST
#define SECRET_MQTT_HOST ""
#endif

#ifndef SECRET_MQTT_PORT
#define SECRET_MQTT_PORT 1883
#endif

#ifndef SECRET_MQTT_USER
#define SECRET_MQTT_USER ""
#endif

#ifndef SECRET_MQTT_PASSWORD
#define SECRET_MQTT_PASSWORD ""
#endif

#ifndef SECRET_OTA_PASSWORD
#define SECRET_OTA_PASSWORD ""
#endif
