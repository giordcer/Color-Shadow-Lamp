#ifndef MQTT_LAMP_H
#define MQTT_LAMP_H

#include <Arduino.h>
#include <WiFi.h>
#include <PubSubClient.h>
#include <ArduinoJson.h>
#include "LEDController.h"
#include "State.h"
#include "NetConfig.h"

class MqttLamp {
public:
    MqttLamp(LEDController &controller, StateHandler &state, NetConfig &net);

    void begin();
    void loop();
    void reconfigure();
    void applyRemoteOutput();

private:
    static MqttLamp *instance;
    static void callbackThunk(char *topic, byte *payload, unsigned int length);
    static void dnsTaskThunk(void *arg);

    void handleMessage(char *topic, byte *payload, unsigned int length);
    void dnsTask();
    bool ensureResolved();
    bool connectBroker();
    void publishDiscovery();
    void publishReports();
    void fillDevice(JsonObject device);
    const char *effectFor(OperationMode mode) const;
    bool physicalEffect(const char *effect, OperationMode &mode) const;
    void seedFromLamp(bool keepBrightness);

    LEDController &led;
    StateHandler &state;
    NetConfig &net;
    WiFiClient wifiClient;
    PubSubClient client;

    char deviceId[13] = {};
    char macColon[18] = {};
    char clientId[20] = {};
    char topicAvail[64] = {};
    char topicLightState[64] = {};
    char topicLightCmd[64] = {};
    char topicPowerState[72] = {};
    char topicPowerCmd[72] = {};
    char topicKickState[72] = {};
    char topicKickCmd[72] = {};
    char topicDiscLight[80] = {};
    char topicDiscPower[96] = {};
    char topicDiscKick[96] = {};
    char uniqueLight[40] = {};
    char uniquePower[40] = {};
    char uniqueKick[40] = {};
    char objectLight[40] = {};

    uint8_t haR = 255;
    uint8_t haG = 255;
    uint8_t haB = 255;
    uint8_t haBrightness = 255;
    bool pendingApply = false;
    bool dirty = true;
    bool powerDirty = true;
    bool kickDirty = true;

    IPAddress resolvedIp;
    volatile bool ipReady = false;
    volatile bool dnsBusy = false;
    char dnsHost[65] = {};
    char resolvedHost[65] = {};
    TaskHandle_t dnsTaskHandle = nullptr;
    unsigned long lastDnsAttempt = 0;

    unsigned long lastAttempt = 0;
    unsigned long backoffMs = 0;
    unsigned long lastPublish = 0;
    unsigned long lastCheck = 0;
    int lastPower = -1;
    int lastKick = -1;
    char lastState[384] = {};
};

#endif
