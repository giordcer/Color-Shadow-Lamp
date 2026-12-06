#ifndef NET_CONFIG_H
#define NET_CONFIG_H

#include <Arduino.h>
#include <Preferences.h>
#include <string.h>

// Compile-time defaults. include/secrets.h is gitignored; copy it from
// include/secrets.example.h. Values saved from the web UI override these.
#if __has_include("secrets.h")
#include "secrets.h"
#endif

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

// Station and MQTT settings. The web server queues a save from another task;
// the main loop applies it so NVS writes and the live buffers stay on one task.
class NetConfig {
public:
    void begin() {
        portMUX_INITIALIZE(&mux);
        load();
    }

    // Called from the async web handler. Empty passwords keep the current ones.
    // An empty SSID or host clears that saved override and falls back to secrets.h.
    void queueSave(const char *ssid, const char *wifiPass, const char *host,
                   int port, const char *user, const char *mqttPass) {
        portENTER_CRITICAL(&mux);
        copyTrunc(queuedSsid, sizeof(queuedSsid), ssid);
        copyTrunc(queuedWifiPass, sizeof(queuedWifiPass), wifiPass);
        copyTrunc(queuedHost, sizeof(queuedHost), host);
        copyTrunc(queuedUser, sizeof(queuedUser), user);
        copyTrunc(queuedMqttPass, sizeof(queuedMqttPass), mqttPass);
        if (port < 1 || port > 65535) {
            port = 1883;
        }
        queuedPort = static_cast<uint16_t>(port);
        queued = true;
        portEXIT_CRITICAL(&mux);
    }

    // Apply a queued web save. Returns true when the live settings changed.
    bool applyQueued() {
        if (!queued) {
            return false;
        }

        char ssid[33];
        char wifiPass[65];
        char host[65];
        char user[33];
        char mqttPass[65];
        uint16_t port;

        portENTER_CRITICAL(&mux);
        memcpy(ssid, queuedSsid, sizeof(ssid));
        memcpy(wifiPass, queuedWifiPass, sizeof(wifiPass));
        memcpy(host, queuedHost, sizeof(host));
        memcpy(user, queuedUser, sizeof(user));
        memcpy(mqttPass, queuedMqttPass, sizeof(mqttPass));
        port = queuedPort;
        queued = false;
        portEXIT_CRITICAL(&mux);

        if (wifiPass[0] == '\0') {
            copyTrunc(wifiPass, sizeof(wifiPass), wifiPass_);
        }
        if (mqttPass[0] == '\0') {
            copyTrunc(mqttPass, sizeof(mqttPass), mqttPass_);
        }

        Preferences preferences;
        preferences.begin("net", false);
        if (ssid[0] == '\0') {
            preferences.remove("ssid");
            preferences.remove("wpass");
        } else {
            preferences.putString("ssid", ssid);
            preferences.putString("wpass", wifiPass);
        }
        if (host[0] == '\0') {
            preferences.remove("host");
            preferences.remove("port");
            preferences.remove("user");
            preferences.remove("mpass");
        } else {
            preferences.putString("host", host);
            preferences.putUShort("port", port);
            preferences.putString("user", user);
            preferences.putString("mpass", mqttPass);
        }
        preferences.end();

        load();
        Serial.printf("Network settings saved (ssid %s, mqtt %s:%u)\n",
                      ssid_[0] ? ssid_ : "(none)",
                      mqttHost_[0] ? mqttHost_ : "(none)",
                      mqttPort_);
        return true;
    }

    const char *ssid() const { return ssid_; }
    const char *wifiPassword() const { return wifiPass_; }
    const char *mqttHost() const { return mqttHost_; }
    uint16_t mqttPort() const { return mqttPort_; }
    const char *mqttUser() const { return mqttUser_; }
    const char *mqttPassword() const { return mqttPass_; }
    bool hasStation() const { return ssid_[0] != '\0'; }
    bool hasMqtt() const { return mqttHost_[0] != '\0'; }
    bool wifiPasswordSet() const { return wifiPass_[0] != '\0'; }
    bool mqttPasswordSet() const { return mqttPass_[0] != '\0'; }

private:
    static void copyTrunc(char *dest, size_t len, const char *src) {
        if (src == nullptr) {
            src = "";
        }
        strncpy(dest, src, len - 1);
        dest[len - 1] = '\0';
    }

    void load() {
        memset(ssid_, 0, sizeof(ssid_));
        memset(wifiPass_, 0, sizeof(wifiPass_));
        memset(mqttHost_, 0, sizeof(mqttHost_));
        memset(mqttUser_, 0, sizeof(mqttUser_));
        memset(mqttPass_, 0, sizeof(mqttPass_));
        mqttPort_ = 1883;

        Preferences preferences;
        preferences.begin("net", true);
        String ssid = preferences.getString("ssid", "");
        if (ssid.length() > 0) {
            copyTrunc(ssid_, sizeof(ssid_), ssid.c_str());
            String pass = preferences.getString("wpass", "");
            copyTrunc(wifiPass_, sizeof(wifiPass_), pass.c_str());
        }
        String host = preferences.getString("host", "");
        if (host.length() > 0) {
            copyTrunc(mqttHost_, sizeof(mqttHost_), host.c_str());
            copyTrunc(mqttUser_, sizeof(mqttUser_), preferences.getString("user", "").c_str());
            copyTrunc(mqttPass_, sizeof(mqttPass_), preferences.getString("mpass", "").c_str());
            mqttPort_ = preferences.getUShort("port", 1883);
            if (mqttPort_ == 0) {
                mqttPort_ = 1883;
            }
        }
        preferences.end();

        if (ssid_[0] == '\0' && SECRET_WIFI_SSID[0] != '\0') {
            copyTrunc(ssid_, sizeof(ssid_), SECRET_WIFI_SSID);
            copyTrunc(wifiPass_, sizeof(wifiPass_), SECRET_WIFI_PASSWORD);
        }
        if (mqttHost_[0] == '\0' && SECRET_MQTT_HOST[0] != '\0') {
            copyTrunc(mqttHost_, sizeof(mqttHost_), SECRET_MQTT_HOST);
            copyTrunc(mqttUser_, sizeof(mqttUser_), SECRET_MQTT_USER);
            copyTrunc(mqttPass_, sizeof(mqttPass_), SECRET_MQTT_PASSWORD);
            mqttPort_ = SECRET_MQTT_PORT;
            if (mqttPort_ == 0) {
                mqttPort_ = 1883;
            }
        }
    }

    char ssid_[33] = {};
    char wifiPass_[65] = {};
    char mqttHost_[65] = {};
    char mqttUser_[33] = {};
    char mqttPass_[65] = {};
    uint16_t mqttPort_ = 1883;

    portMUX_TYPE mux = {};
    volatile bool queued = false;
    char queuedSsid[33] = {};
    char queuedWifiPass[65] = {};
    char queuedHost[65] = {};
    char queuedUser[33] = {};
    char queuedMqttPass[65] = {};
    uint16_t queuedPort = 1883;
};

#endif
