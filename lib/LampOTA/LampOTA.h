#ifndef LAMP_OTA_H
#define LAMP_OTA_H

#include <Arduino.h>
#include <ArduinoOTA.h>
#include <WiFi.h>

#if __has_include("secrets.h")
#include "secrets.h"
#endif

#ifndef SECRET_OTA_PASSWORD
#define SECRET_OTA_PASSWORD ""
#endif

// ArduinoOTA over the station Wi-Fi. Requires SECRET_OTA_PASSWORD.
// Hostname is colorshadow.local (port 3232). Call loop() often; no delay.
class LampOTA {
public:
    void loop()
    {
        if (WiFi.status() != WL_CONNECTED)
        {
            return;
        }
        if (!started)
        {
            beginOnce();
        }
        if (started)
        {
            ArduinoOTA.handle();
        }
    }

private:
    bool started = false;
    bool warnedEmpty = false;

    void beginOnce()
    {
        if (SECRET_OTA_PASSWORD[0] == '\0')
        {
            if (!warnedEmpty)
            {
                Serial.println("OTA disabled: SECRET_OTA_PASSWORD is empty");
                warnedEmpty = true;
            }
            return;
        }

        ArduinoOTA.setHostname("colorshadow");
        ArduinoOTA.setPassword(SECRET_OTA_PASSWORD);
        ArduinoOTA.onStart([]()
                           { Serial.println("OTA start"); });
        ArduinoOTA.onEnd([]()
                         { Serial.println("OTA end"); });
        ArduinoOTA.onError([](ota_error_t error)
                           { Serial.printf("OTA error %u\n", error); });
        ArduinoOTA.begin();
        started = true;
        Serial.print("OTA ready at ");
        Serial.print(WiFi.localIP());
        Serial.println(" (colorshadow.local:3232)");
    }
};

#endif
