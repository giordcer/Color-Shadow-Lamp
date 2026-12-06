#include <WiFi.h>
#include <functional>
#include <ESPAsyncWebServer.h>
#include <AsyncTCP.h>
#include <SPIFFS.h>
#include "LEDController.h"
#include "NetConfig.h"
#include <ESPmDNS.h>
#include <ArduinoJson.h>

class WiFiManager
{
private:
    AsyncWebServer server;
    LEDController &ledController;
    NetConfig &netConfig;
    const char *ssid = "Color_Shadow";
    const char *password = "password";
    unsigned long lastUpdate = 0;
    const unsigned long MIN_UPDATE_INTERVAL = 5;
    bool routesReady = false;
    bool serverRunning = false;
    bool apRunning = false;
    bool loggedConnected = false;
    unsigned long lastStaBegin = 0;

    void handleRoot(AsyncWebServerRequest *request)
    {
        Serial.println("Serving index.html");
        request->send(SPIFFS, "/index.html", "text/html");
    }

    void handleIroMin(AsyncWebServerRequest *request)
    {
        Serial.println("Serving iro.min.js");
        AsyncWebServerResponse *response = request->beginResponse(SPIFFS, "/iro.min.js", "text/javascript");
        response->addHeader("Cache-Control", "max-age=31536000");
        response->addHeader("Expires", "Thu, 31 Dec 2037 23:59:59 GMT");
        request->send(response);
    }

    void handleIroScript(AsyncWebServerRequest *request)
    {
        Serial.println("Serving iro_script.js");
        request->send(SPIFFS, "/iro_script.js", "text/javascript");
    }

    void handleLockStatus(AsyncWebServerRequest *request)
    {
        Serial.println("Lock status requested");
        bool isUnlocked = ledController.isUnlocked();
        int percent = ledController.getPowerLimitPercent();
        Serial.printf("Current lock status: %s (%d%%)\n", isUnlocked ? "unlocked" : "locked", percent);
        char response[64];
        snprintf(response, sizeof(response), "{\"unlocked\":%s,\"percent\":%d}",
                 isUnlocked ? "true" : "false", percent);
        request->send(200, "application/json", response);
    }

    void handleUnlock(AsyncWebServerRequest *request)
    {
        Serial.println("Unlock requested");
        ledController.unlock();
        ledController.checkAndUpdatePowerLimit();
        Serial.println("Unlock complete");
        request->send(200, "text/plain", "OK");
    }

    void handleReset(AsyncWebServerRequest *request)
    {
        Serial.println("Reset requested");
        ledController.resetToSafeMode();
        ledController.checkAndUpdatePowerLimit();
        Serial.println("Reset complete");
        request->send(200, "text/plain", "OK");
    }

    void handleNetConfig(AsyncWebServerRequest *request)
    {
        JsonDocument doc;
        doc["ssid"] = netConfig.ssid();
        doc["wifi_password_set"] = netConfig.wifiPasswordSet();
        doc["mqtt_host"] = netConfig.mqttHost();
        doc["mqtt_port"] = netConfig.mqttPort();
        doc["mqtt_user"] = netConfig.mqttUser();
        doc["mqtt_password_set"] = netConfig.mqttPasswordSet();
        bool connected = WiFi.status() == WL_CONNECTED;
        doc["sta"] = connected ? "connected" : "disconnected";
        doc["ip"] = connected ? WiFi.localIP().toString() : "";
        String body;
        serializeJson(doc, body);
        request->send(200, "application/json", body);
    }

    void handleNetSave(AsyncWebServerRequest *request)
    {
        if (!request->hasParam("ssid", true) || !request->hasParam("mqtt_host", true))
        {
            request->send(400, "text/plain", "Missing parameters");
            return;
        }

        String ssidIn = request->getParam("ssid", true)->value();
        String wifiPass = request->hasParam("wifi_password", true) ? request->getParam("wifi_password", true)->value() : "";
        String host = request->getParam("mqtt_host", true)->value();
        int port = 1883;
        if (request->hasParam("mqtt_port", true))
        {
            port = request->getParam("mqtt_port", true)->value().toInt();
        }
        String user = request->hasParam("mqtt_user", true) ? request->getParam("mqtt_user", true)->value() : "";
        String mqttPass = request->hasParam("mqtt_password", true) ? request->getParam("mqtt_password", true)->value() : "";

        netConfig.queueSave(ssidIn.c_str(), wifiPass.c_str(), host.c_str(), port, user.c_str(), mqttPass.c_str());
        request->send(200, "text/plain", "OK");
    }

    void handleRGB(AsyncWebServerRequest *request, uint8_t *data, size_t len, size_t index, size_t total)
    {
        if (request->hasParam("r", true) && request->hasParam("g", true) && request->hasParam("b", true))
        {
            int r = request->getParam("r", true)->value().toInt();
            int g = request->getParam("g", true)->value().toInt();
            int b = request->getParam("b", true)->value().toInt();

            Serial.printf("Received RGB request: r=%d, g=%d, b=%d\n", r, g, b);

            int mappedR = map(constrain(r, 0, 255), 0, 255, 0, 2047);
            int mappedG = map(constrain(g, 0, 255), 0, 255, 0, 2047);
            int mappedB = map(constrain(b, 0, 255), 0, 255, 0, 2047);

            Serial.printf("Mapped RGB values: r=%d, g=%d, b=%d\n", mappedR, mappedG, mappedB);

            ledController.setPWMDirectly(mappedR, mappedG, mappedB);
            request->send(200, "text/plain", "OK");
        }
        else
        {
            Serial.println("Invalid RGB parameters received");
            request->send(400, "text/plain", "Bad Request");
        }
    }

    void registerRoutes()
    {
        if (routesReady)
        {
            return;
        }

        DefaultHeaders::Instance().addHeader("Access-Control-Allow-Origin", "*");
        DefaultHeaders::Instance().addHeader("Access-Control-Allow-Methods", "GET, POST, PUT");
        DefaultHeaders::Instance().addHeader("Access-Control-Allow-Headers", "Content-Type");

        server.on("/", HTTP_GET, std::bind(&WiFiManager::handleRoot, this, std::placeholders::_1));
        server.on("/iro.min.js", HTTP_GET, std::bind(&WiFiManager::handleIroMin, this, std::placeholders::_1));
        server.on("/iro_script.js", HTTP_GET, std::bind(&WiFiManager::handleIroScript, this, std::placeholders::_1));
        server.on("/lockStatus", HTTP_GET, std::bind(&WiFiManager::handleLockStatus, this, std::placeholders::_1));
        server.on("/unlock", HTTP_POST, std::bind(&WiFiManager::handleUnlock, this, std::placeholders::_1));
        server.on("/reset", HTTP_POST, std::bind(&WiFiManager::handleReset, this, std::placeholders::_1));
        server.on("/netConfig", HTTP_GET, std::bind(&WiFiManager::handleNetConfig, this, std::placeholders::_1));
        server.on("/netConfig", HTTP_POST, std::bind(&WiFiManager::handleNetSave, this, std::placeholders::_1));

        server.on("/postRGB", HTTP_POST, [this](AsyncWebServerRequest *request)
                  {
            if(!request->hasParam("r", true) || !request->hasParam("g", true) || !request->hasParam("b", true)) {
                request->send(400, "text/plain", "Missing parameters");
                return;
            }

            int r = request->getParam("r", true)->value().toInt();
            int g = request->getParam("g", true)->value().toInt();
            int b = request->getParam("b", true)->value().toInt();

            r = constrain(r, 0, 255);
            g = constrain(g, 0, 255);
            b = constrain(b, 0, 255);

            int pwm_r = map(r, 0, 255, 0, 2047);
            int pwm_g = map(g, 0, 255, 0, 2047);
            int pwm_b = map(b, 0, 255, 0, 2047);

            Serial.printf("[WiFi] Received RGB: %d,%d,%d -> PWM: %d,%d,%d\n",
                        r, g, b, pwm_r, pwm_g, pwm_b);

            ledController.setPWMDirectly(pwm_r, pwm_g, pwm_b);

        request->send(200, "text/plain", "OK"); });

        server.on("/favicon.ico", HTTP_GET, [](AsyncWebServerRequest *request)
                  { request->send(404); });

        routesReady = true;
    }

public:
    WiFiManager(LEDController &controller, NetConfig &net) : server(80), ledController(controller), netConfig(net) {}

    // Join the home network without waiting. Safe to call more than once.
    void startStation(bool force)
    {
        if (!netConfig.hasStation())
        {
            return;
        }
        unsigned long now = millis();
        if (!force && lastStaBegin != 0 && now - lastStaBegin < 15000)
        {
            return;
        }
        if (!force && WiFi.status() == WL_CONNECTED)
        {
            return;
        }

        lastStaBegin = now;
        WiFi.setSleep(false);
        WiFi.setTxPower(WIFI_POWER_19_5dBm);
        WiFi.setHostname("colorshadow");
        WiFi.setAutoReconnect(true);
        WiFi.mode(apRunning ? WIFI_AP_STA : WIFI_STA);
        WiFi.begin(netConfig.ssid(), netConfig.wifiPassword());
        Serial.printf("STA connecting to %s\n", netConfig.ssid());
    }

    void loop()
    {
        if (!netConfig.hasStation())
        {
            return;
        }
        if (WiFi.status() == WL_CONNECTED)
        {
            if (!loggedConnected)
            {
                Serial.print("STA connected ");
                Serial.println(WiFi.localIP());
                loggedConnected = true;
            }
            return;
        }
        if (loggedConnected)
        {
            Serial.println("STA disconnected");
            loggedConnected = false;
        }
        startStation(false);
    }

    void begin()
    {
        if (!SPIFFS.begin(true))
        {
            Serial.println("SPIFFS Mount Failed");
            return;
        }

        static bool eventHooked = false;
        if (!eventHooked)
        {
            WiFi.onEvent([](WiFiEvent_t event, WiFiEventInfo_t info)
                         { Serial.printf("[WiFi] Event: %d\n", event); });
            eventHooked = true;
        }

        WiFi.setSleep(false);
        WiFi.setTxPower(WIFI_POWER_19_5dBm);
        WiFi.mode(netConfig.hasStation() ? WIFI_AP_STA : WIFI_AP);

        if (!WiFi.softAP(ssid, password))
        {
            Serial.println("AP Failed - Rebooting");
            delay(100);
            ESP.restart();
        }
        delay(500); // AP stabilization

        IPAddress apIP = WiFi.softAPIP();
        if (apIP == IPAddress(0, 0, 0, 0))
        {
            Serial.println("AP Failed - Rebooting");
            ESP.restart();
        }
        Serial.print("AP IP ");
        Serial.println(apIP);
        apRunning = true;

        if (netConfig.hasStation() && WiFi.status() != WL_CONNECTED)
        {
            startStation(true);
        }

        if (MDNS.begin("colorshadow")) {
            Serial.println("MDNS responder started");
            MDNS.addService("http", "tcp", 80);
        }

        registerRoutes();

        if (!serverRunning)
        {
            try
            {
                server.begin();
                serverRunning = true;
                Serial.println("Async HTTP server started successfully");
            }
            catch (...)
            {
                Serial.println("Failed to start server - attempting restart");
                delay(1000);
                ESP.restart();
            }
        }
    }

    void update()
    {
        // Not needed with AsyncWebServer
    }

    void stop()
    {
        if (serverRunning)
        {
            server.end();
            serverRunning = false;
        }
        delay(100);
        // Drops the AP. If station mode is also on, the station stays up.
        WiFi.softAPdisconnect(true);
        apRunning = false;
        delay(100);
        Serial.println("WiFi AP and server stopped");
        if (netConfig.hasStation() && WiFi.status() != WL_CONNECTED)
        {
            startStation(true);
        }
    }
};
