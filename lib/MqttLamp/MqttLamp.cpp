#include "MqttLamp.h"
#include <freertos/FreeRTOS.h>
#include <freertos/task.h>

namespace {
constexpr const char *EFFECT_RGB = "Direct knobs";
constexpr const char *EFFECT_LTT = "Mixed (tint/temp/lum)";
constexpr const char *EFFECT_HA = "Home Assistant";
constexpr const char *EFFECT_WIFI = "WiFi (web UI)";
constexpr const char *EFFECT_OFF = "Off";
constexpr unsigned long DNS_RETRY_MS = 5000;
}

MqttLamp *MqttLamp::instance = nullptr;

MqttLamp::MqttLamp(LEDController &controller, StateHandler &stateHandler, NetConfig &netConfig)
    : led(controller), state(stateHandler), net(netConfig), client(wifiClient) {}

void MqttLamp::callbackThunk(char *topic, byte *payload, unsigned int length) {
    if (instance != nullptr) {
        instance->handleMessage(topic, payload, length);
    }
}

void MqttLamp::dnsTaskThunk(void *arg) {
    static_cast<MqttLamp *>(arg)->dnsTask();
}

void MqttLamp::begin() {
    instance = this;

    uint64_t mac = ESP.getEfuseMac();
    uint8_t b[6];
    for (int i = 0; i < 6; i++) {
        b[i] = static_cast<uint8_t>((mac >> (8 * i)) & 0xff);
    }
    snprintf(deviceId, sizeof(deviceId), "%02x%02x%02x%02x%02x%02x",
             b[0], b[1], b[2], b[3], b[4], b[5]);
    snprintf(macColon, sizeof(macColon), "%02x:%02x:%02x:%02x:%02x:%02x",
             b[0], b[1], b[2], b[3], b[4], b[5]);
    snprintf(clientId, sizeof(clientId), "cs-%s", deviceId);
    snprintf(topicAvail, sizeof(topicAvail), "color-shadow/%s/availability", deviceId);
    snprintf(topicLightState, sizeof(topicLightState), "color-shadow/%s/light/state", deviceId);
    snprintf(topicLightCmd, sizeof(topicLightCmd), "color-shadow/%s/light/set", deviceId);
    snprintf(topicPowerState, sizeof(topicPowerState), "color-shadow/%s/power/state", deviceId);
    snprintf(topicPowerCmd, sizeof(topicPowerCmd), "color-shadow/%s/power/set", deviceId);
    snprintf(topicKickState, sizeof(topicKickState), "color-shadow/%s/kick/state", deviceId);
    snprintf(topicKickCmd, sizeof(topicKickCmd), "color-shadow/%s/kick/set", deviceId);
    snprintf(topicDiscLight, sizeof(topicDiscLight), "homeassistant/light/color_shadow_%s/config", deviceId);
    snprintf(topicDiscPower, sizeof(topicDiscPower), "homeassistant/number/color_shadow_%s_power/config", deviceId);
    snprintf(topicDiscKick, sizeof(topicDiscKick), "homeassistant/number/color_shadow_%s_kick/config", deviceId);
    snprintf(uniqueLight, sizeof(uniqueLight), "color_shadow_%s_light", deviceId);
    snprintf(uniquePower, sizeof(uniquePower), "color_shadow_%s_power", deviceId);
    snprintf(uniqueKick, sizeof(uniqueKick), "color_shadow_%s_kick", deviceId);
    snprintf(topicCalStrengthState, sizeof(topicCalStrengthState), "color-shadow/%s/cal/strength/state", deviceId);
    snprintf(topicCalStrengthCmd, sizeof(topicCalStrengthCmd), "color-shadow/%s/cal/strength/set", deviceId);
    snprintf(topicCalResetCmd, sizeof(topicCalResetCmd), "color-shadow/%s/cal/reset/set", deviceId);
    snprintf(topicDiscCalStrength, sizeof(topicDiscCalStrength), "homeassistant/number/color_shadow_%s_cal_strength/config", deviceId);
    snprintf(topicDiscCalReset, sizeof(topicDiscCalReset), "homeassistant/button/color_shadow_%s_cal_reset/config", deviceId);
    {
        const char *ch[3] = {"r", "g", "b"};
        const int knots[3] = {10, 20, 30};
        for (int c = 0; c < 3; c++) {
            for (int k = 0; k < 3; k++) {
                int i = c * 3 + k;
                snprintf(topicCalState[i], sizeof(topicCalState[i]), "color-shadow/%s/cal/%s%d/state", deviceId, ch[c], knots[k]);
                snprintf(topicCalCmd[i], sizeof(topicCalCmd[i]), "color-shadow/%s/cal/%s%d/set", deviceId, ch[c], knots[k]);
                snprintf(topicDiscCal[i], sizeof(topicDiscCal[i]), "homeassistant/number/color_shadow_%s_cal_%s%d/config", deviceId, ch[c], knots[k]);
            }
        }
    }
    snprintf(objectLight, sizeof(objectLight), "color_shadow_%s", deviceId);

    wifiClient.setTimeout(1);
    client.setBufferSize(1600);
    client.setSocketTimeout(1);
    client.setKeepAlive(30);
    client.setCallback(callbackThunk);

    if (dnsTaskHandle == nullptr) {
        xTaskCreate(dnsTaskThunk, "mqtt-dns", 8192, this, 1, &dnsTaskHandle);
    }

    Serial.printf("MQTT device %s\n", deviceId);
    Serial.printf("  state %s\n", topicLightState);
    Serial.printf("  command %s\n", topicLightCmd);
    Serial.printf("  availability %s\n", topicAvail);
}

void MqttLamp::reconfigure() {
    if (client.connected()) {
        client.disconnect();
    }
    wifiClient.stop();
    ipReady = false;
    resolvedHost[0] = '\0';
    lastAttempt = 0;
    backoffMs = 1000;
    dirty = true;
    powerDirty = true;
    kickDirty = true;
    calDirty = true;
}

void MqttLamp::dnsTask() {
    for (;;) {
        ulTaskNotifyTake(pdTRUE, portMAX_DELAY);
        char host[65];
        strncpy(host, dnsHost, sizeof(host) - 1);
        host[sizeof(host) - 1] = '\0';

        IPAddress result;
        bool ok = false;
        if (WiFi.status() == WL_CONNECTED && host[0] != '\0') {
            ok = WiFi.hostByName(host, result) == 1;
        }
        if (ok) {
            resolvedIp = result;
            strncpy(resolvedHost, host, sizeof(resolvedHost) - 1);
            resolvedHost[sizeof(resolvedHost) - 1] = '\0';
            ipReady = true;
            Serial.printf("MQTT host %s is %s\n", host, result.toString().c_str());
        } else {
            ipReady = false;
            Serial.printf("MQTT DNS failed for %s\n", host);
        }
        dnsBusy = false;
    }
}

bool MqttLamp::ensureResolved() {
    const char *host = net.mqttHost();
    if (host[0] == '\0') {
        return false;
    }

    IPAddress literal;
    if (literal.fromString(host)) {
        resolvedIp = literal;
        strncpy(resolvedHost, host, sizeof(resolvedHost) - 1);
        resolvedHost[sizeof(resolvedHost) - 1] = '\0';
        ipReady = true;
        return true;
    }

    if (ipReady && strcmp(resolvedHost, host) == 0) {
        return true;
    }

    if (dnsBusy || dnsTaskHandle == nullptr) {
        return false;
    }

    unsigned long now = millis();
    if (lastDnsAttempt != 0 && now - lastDnsAttempt < DNS_RETRY_MS) {
        return false;
    }
    lastDnsAttempt = now;
    strncpy(dnsHost, host, sizeof(dnsHost) - 1);
    dnsHost[sizeof(dnsHost) - 1] = '\0';
    ipReady = false;
    dnsBusy = true;
    xTaskNotifyGive(dnsTaskHandle);
    return false;
}

bool MqttLamp::connectBroker() {
    if (!ensureResolved()) {
        return false;
    }

    client.setServer(resolvedIp, net.mqttPort());
    // TCP timeout is milliseconds. PubSubClient then waits at most one second
    // for CONNACK, and only if the broker accepts the socket and stalls.
    if (!wifiClient.connected()) {
        if (!wifiClient.connect(resolvedIp, net.mqttPort(), 250)) {
            wifiClient.stop();
            return false;
        }
    }

    const char *user = net.mqttUser();
    const char *pass = net.mqttPassword();
    bool ok;
    if (user[0] != '\0') {
        ok = client.connect(clientId, user, pass, topicAvail, 1, true, "offline");
    } else {
        ok = client.connect(clientId, topicAvail, 1, true, "offline");
    }
    if (!ok) {
        wifiClient.stop();
        Serial.printf("MQTT connect failed (%d)\n", client.state());
        return false;
    }

    client.subscribe(topicLightCmd);
    client.subscribe(topicPowerCmd);
    client.subscribe(topicKickCmd);
    client.subscribe(topicCalStrengthCmd);
    client.subscribe(topicCalResetCmd);
    for (int i = 0; i < CAL_ENTITIES; i++) {
        client.subscribe(topicCalCmd[i]);
    }
    client.publish(topicAvail, "online", true);
    publishDiscovery();
    dirty = true;
    powerDirty = true;
    kickDirty = true;
    calDirty = true;
    lastState[0] = '\0';
    lastPower = -1;
    lastKick = -1;
    Serial.printf("MQTT connected to %s:%u\n", net.mqttHost(), net.mqttPort());
    return true;
}

void MqttLamp::fillDevice(JsonObject device) {
    JsonArray ids = device["identifiers"].to<JsonArray>();
    ids.add(objectLight);
    device["name"] = "Color Shadow Lamp";
    device["manufacturer"] = "RCTestFlight";
    device["model"] = "Color Shadow Lamp";
    device["sw_version"] = "1.1.0-ha";
    JsonArray connections = device["connections"].to<JsonArray>();
    JsonArray mac = connections.add<JsonArray>();
    mac.add("mac");
    mac.add(macColon);
}

void MqttLamp::publishDiscovery() {
    {
        JsonDocument doc;
        doc["name"] = "Light";
        doc["unique_id"] = uniqueLight;
        doc["object_id"] = objectLight;
        doc["has_entity_name"] = true;
        doc["schema"] = "json";
        doc["brightness"] = true;
        doc["effect"] = true;
        JsonArray modes = doc["supported_color_modes"].to<JsonArray>();
        modes.add("rgb");
        JsonArray effects = doc["effect_list"].to<JsonArray>();
        effects.add(EFFECT_HA);
        effects.add(EFFECT_RGB);
        effects.add(EFFECT_LTT);
        effects.add(EFFECT_WIFI);
        effects.add(EFFECT_OFF);
        doc["state_topic"] = topicLightState;
        doc["command_topic"] = topicLightCmd;
        doc["availability_topic"] = topicAvail;
        doc["payload_available"] = "online";
        doc["payload_not_available"] = "offline";
        fillDevice(doc["device"].to<JsonObject>());

        char payload[1400];
        size_t n = serializeJson(doc, payload, sizeof(payload));
        if (n == 0 || n >= sizeof(payload)) {
            Serial.printf("MQTT light discovery did not fit (%u)\n", static_cast<unsigned>(n));
        } else if (!client.publish(topicDiscLight, payload, true)) {
            Serial.println("MQTT light discovery publish failed");
        } else {
            Serial.printf("MQTT light discovery %u bytes\n", static_cast<unsigned>(n));
        }
    }

    {
        JsonDocument doc;
        doc["name"] = "Power limit";
        doc["unique_id"] = uniquePower;
        doc["has_entity_name"] = true;
        doc["command_topic"] = topicPowerCmd;
        doc["state_topic"] = topicPowerState;
        doc["availability_topic"] = topicAvail;
        doc["payload_available"] = "online";
        doc["payload_not_available"] = "offline";
        doc["min"] = 10;
        doc["max"] = 60;
        doc["step"] = 1;
        doc["mode"] = "slider";
        doc["unit_of_measurement"] = "%";
        doc["icon"] = "mdi:flash";
        fillDevice(doc["device"].to<JsonObject>());

        char payload[900];
        size_t n = serializeJson(doc, payload, sizeof(payload));
        if (n == 0 || n >= sizeof(payload)) {
            Serial.printf("MQTT power discovery did not fit (%u)\n", static_cast<unsigned>(n));
        } else if (!client.publish(topicDiscPower, payload, true)) {
            Serial.println("MQTT power discovery publish failed");
        }
    }

    {
        JsonDocument doc;
        doc["name"] = "Kick power";
        doc["unique_id"] = uniqueKick;
        doc["has_entity_name"] = true;
        doc["entity_category"] = "config";
        doc["command_topic"] = topicKickCmd;
        doc["state_topic"] = topicKickState;
        doc["availability_topic"] = topicAvail;
        doc["payload_available"] = "online";
        doc["payload_not_available"] = "offline";
        doc["min"] = 0;
        doc["max"] = 100;
        doc["step"] = 5;
        doc["mode"] = "slider";
        doc["unit_of_measurement"] = "%";
        doc["icon"] = "mdi:flash-outline";
        fillDevice(doc["device"].to<JsonObject>());

        char payload[900];
        size_t n = serializeJson(doc, payload, sizeof(payload));
        if (n == 0 || n >= sizeof(payload)) {
            Serial.printf("MQTT kick discovery did not fit (%u)\n", static_cast<unsigned>(n));
        } else if (!client.publish(topicDiscKick, payload, true)) {
            Serial.println("MQTT kick discovery publish failed");
        }
    }

    publishCalibrationDiscovery();
}


static void calEntityName(int i, char *out, size_t n) {
    const char *names[3] = {"Red", "Green", "Blue"};
    const int knots[3] = {10, 20, 30};
    snprintf(out, n, "%s correction at %d%%", names[i / 3], knots[i % 3]);
}

void MqttLamp::publishCalibrationDiscovery() {
    {
        JsonDocument doc;
        doc["name"] = "Calibration strength";
        char uid[56];
        snprintf(uid, sizeof(uid), "color_shadow_%s_cal_strength", deviceId);
        doc["unique_id"] = uid;
        doc["has_entity_name"] = true;
        doc["entity_category"] = "config";
        doc["command_topic"] = topicCalStrengthCmd;
        doc["state_topic"] = topicCalStrengthState;
        doc["availability_topic"] = topicAvail;
        doc["payload_available"] = "online";
        doc["payload_not_available"] = "offline";
        doc["min"] = 0;
        doc["max"] = 100;
        doc["step"] = 5;
        doc["mode"] = "slider";
        doc["unit_of_measurement"] = "%";
        doc["icon"] = "mdi:tune-variant";
        fillDevice(doc["device"].to<JsonObject>());
        char payload[900];
        size_t n = serializeJson(doc, payload, sizeof(payload));
        if (n > 0 && n < sizeof(payload)) {
            client.publish(topicDiscCalStrength, payload, true);
        }
    }
    {
        JsonDocument doc;
        doc["name"] = "Reset calibration";
        char uid[56];
        snprintf(uid, sizeof(uid), "color_shadow_%s_cal_reset", deviceId);
        doc["unique_id"] = uid;
        doc["has_entity_name"] = true;
        doc["entity_category"] = "config";
        doc["command_topic"] = topicCalResetCmd;
        doc["payload_press"] = "PRESS";
        doc["availability_topic"] = topicAvail;
        doc["payload_available"] = "online";
        doc["payload_not_available"] = "offline";
        doc["icon"] = "mdi:restore";
        fillDevice(doc["device"].to<JsonObject>());
        char payload[900];
        size_t n = serializeJson(doc, payload, sizeof(payload));
        if (n > 0 && n < sizeof(payload)) {
            client.publish(topicDiscCalReset, payload, true);
        }
    }
    for (int i = 0; i < CAL_ENTITIES; i++) {
        JsonDocument doc;
        char name[40];
        calEntityName(i, name, sizeof(name));
        doc["name"] = name;
        char uid[56];
        const char *ch[3] = {"r", "g", "b"};
        const int knots[3] = {10, 20, 30};
        snprintf(uid, sizeof(uid), "color_shadow_%s_cal_%s%d", deviceId, ch[i / 3], knots[i % 3]);
        doc["unique_id"] = uid;
        doc["has_entity_name"] = true;
        doc["entity_category"] = "config";
        doc["command_topic"] = topicCalCmd[i];
        doc["state_topic"] = topicCalState[i];
        doc["availability_topic"] = topicAvail;
        doc["payload_available"] = "online";
        doc["payload_not_available"] = "offline";
        doc["min"] = 25;
        doc["max"] = 3000;
        doc["step"] = 1;
        doc["mode"] = "box";
        doc["unit_of_measurement"] = "%";
        doc["icon"] = "mdi:palette-outline";
        fillDevice(doc["device"].to<JsonObject>());
        char payload[900];
        size_t n = serializeJson(doc, payload, sizeof(payload));
        if (n > 0 && n < sizeof(payload)) {
            client.publish(topicDiscCal[i], payload, true);
        }
    }
}

const char *MqttLamp::effectFor(OperationMode mode) const {
    switch (mode) {
        case OperationMode::RGB:
            return EFFECT_RGB;
        case OperationMode::LTT:
            return EFFECT_LTT;
        case OperationMode::WIFI:
            return EFFECT_WIFI;
        case OperationMode::REMOTE:
            return EFFECT_HA;
        case OperationMode::OFF:
            return EFFECT_OFF;
    }
    return EFFECT_OFF;
}

bool MqttLamp::physicalEffect(const char *effect, OperationMode &mode) const {
    if (strcmp(effect, EFFECT_RGB) == 0) {
        mode = OperationMode::RGB;
        return true;
    }
    if (strcmp(effect, EFFECT_LTT) == 0) {
        mode = OperationMode::LTT;
        return true;
    }
    if (strcmp(effect, EFFECT_WIFI) == 0) {
        mode = OperationMode::WIFI;
        return true;
    }
    if (strcmp(effect, EFFECT_OFF) == 0) {
        mode = OperationMode::OFF;
        return true;
    }
    return false;
}

void MqttLamp::seedFromLamp(bool keepBrightness) {
    int cr, cg, cb;
    led.getCommandValues(cr, cg, cb);
    int maxc = cr;
    if (cg > maxc) {
        maxc = cg;
    }
    if (cb > maxc) {
        maxc = cb;
    }
    if (maxc <= 0) {
        return;
    }
    haR = static_cast<uint8_t>(cr * 255 / maxc);
    haG = static_cast<uint8_t>(cg * 255 / maxc);
    haB = static_cast<uint8_t>(cb * 255 / maxc);
    if (!keepBrightness) {
        int brightness = maxc * 255 / 2047;
        if (brightness < 1) {
            brightness = 1;
        }
        if (brightness > 255) {
            brightness = 255;
        }
        haBrightness = static_cast<uint8_t>(brightness);
    }
}

void MqttLamp::handleMessage(char *topic, byte *payload, unsigned int length) {
    if (topic == nullptr || payload == nullptr) {
        return;
    }

    if (strcmp(topic, topicPowerCmd) == 0) {
        char tmp[16];
        unsigned n = length < sizeof(tmp) - 1 ? length : sizeof(tmp) - 1;
        memcpy(tmp, payload, n);
        tmp[n] = '\0';
        if (tmp[0] < '0' || tmp[0] > '9') {
            return;
        }
        led.setPowerLimitPercent(atoi(tmp));
        powerDirty = true;
        return;
    }

    if (strcmp(topic, topicKickCmd) == 0) {
        char tmp[16];
        unsigned n = length < sizeof(tmp) - 1 ? length : sizeof(tmp) - 1;
        memcpy(tmp, payload, n);
        tmp[n] = '\0';
        if (tmp[0] < '0' || tmp[0] > '9') {
            return;
        }
        led.setKickPowerPercent(atoi(tmp));
        kickDirty = true;
        return;
    }

    if (strcmp(topic, topicCalStrengthCmd) == 0 || strcmp(topic, topicCalResetCmd) == 0) {
        if (strcmp(topic, topicCalResetCmd) == 0) {
            led.resetCalibrationDefaults();
            calDirty = true;
            return;
        }
        char tmp[16];
        unsigned n = length < sizeof(tmp) - 1 ? length : sizeof(tmp) - 1;
        memcpy(tmp, payload, n);
        tmp[n] = '\0';
        if (tmp[0] < '0' || tmp[0] > '9') {
            return;
        }
        led.setCalibrationStrength(atoi(tmp));
        calDirty = true;
        return;
    }

    for (int i = 0; i < CAL_ENTITIES; i++) {
        if (strcmp(topic, topicCalCmd[i]) == 0) {
            char tmp[16];
            unsigned n = length < sizeof(tmp) - 1 ? length : sizeof(tmp) - 1;
            memcpy(tmp, payload, n);
            tmp[n] = '\0';
            if (tmp[0] < '0' || tmp[0] > '9') {
                return;
            }
            led.setCalibrationGain(i / 3, i % 3, atoi(tmp));
            calDirty = true;
            return;
        }
    }

    if (strcmp(topic, topicLightCmd) != 0 || length == 0 || length > 512) {
        return;
    }

    JsonDocument doc;
    if (deserializeJson(doc, payload, length)) {
        Serial.println("MQTT light payload was not JSON");
        return;
    }

    bool effectPhysical = false;
    bool wantRemote = false;
    bool hadColor = false;
    bool hadBrightness = false;

    if (doc["effect"].is<const char *>()) {
        const char *effect = doc["effect"];
        OperationMode mode = OperationMode::OFF;
        if (physicalEffect(effect, mode)) {
            state.setPhysicalMode(mode);
            effectPhysical = true;
        } else if (strcmp(effect, EFFECT_HA) == 0) {
            wantRemote = true;
        }
    }

    JsonObject color = doc["color"];
    if (!color.isNull() && color["r"].is<int>() && color["g"].is<int>() && color["b"].is<int>()) {
        int r = color["r"].as<int>();
        int g = color["g"].as<int>();
        int b = color["b"].as<int>();
        haR = static_cast<uint8_t>(constrain(r, 0, 255));
        haG = static_cast<uint8_t>(constrain(g, 0, 255));
        haB = static_cast<uint8_t>(constrain(b, 0, 255));
        hadColor = true;
        if (!effectPhysical) {
            wantRemote = true;
        }
    }

    if (!doc["brightness"].isNull()) {
        int brightness = doc["brightness"].as<int>();
        haBrightness = static_cast<uint8_t>(constrain(brightness, 0, 255));
        hadBrightness = true;
        if (!effectPhysical) {
            wantRemote = true;
        }
    }

    if (doc["state"].is<const char *>()) {
        const char *st = doc["state"];
        if (strcmp(st, "OFF") == 0 && !effectPhysical) {
            state.setPhysicalMode(OperationMode::OFF);
            wantRemote = false;
        } else if (strcmp(st, "ON") == 0 && !effectPhysical) {
            if (!hadBrightness && haBrightness == 0) {
                haBrightness = 255;
            }
            wantRemote = true;
        }
    }

    if (wantRemote) {
        if (!hadColor) {
            seedFromLamp(hadBrightness);
        }
        state.enterRemote();
        pendingApply = true;
    }
    dirty = true;
}

void MqttLamp::applyRemoteOutput() {
    int32_t scale = static_cast<int32_t>(haBrightness) * 2047;
    int r = static_cast<int>(static_cast<int32_t>(haR) * scale / (255 * 255));
    int g = static_cast<int>(static_cast<int32_t>(haG) * scale / (255 * 255));
    int b = static_cast<int>(static_cast<int32_t>(haB) * scale / (255 * 255));
    led.setPWMDirectly(r, g, b);
}

void MqttLamp::publishCalibrationReports() {
    char buf[12];
    snprintf(buf, sizeof(buf), "%d", led.getCalibrationStrength());
    client.publish(topicCalStrengthState, buf, true);
    for (int i = 0; i < CAL_ENTITIES; i++) {
        snprintf(buf, sizeof(buf), "%d", led.getCalibrationGain(i / 3, i % 3));
        client.publish(topicCalState[i], buf, true);
    }
    calDirty = false;
}

void MqttLamp::publishReports() {
    unsigned long now = millis();
    if (calDirty && client.connected()) {
        publishCalibrationReports();
    }
    if (!dirty && !powerDirty && !kickDirty && now - lastCheck < 250) {
        return;
    }
    lastCheck = now;

    OperationMode mode = state.getCurrentMode();
    bool on = false;
    int brightness = 0;
    int r = 0;
    int g = 0;
    int b = 0;
    const char *effect = effectFor(mode);

    if (mode == OperationMode::REMOTE) {
        brightness = haBrightness;
        r = haR;
        g = haG;
        b = haB;
        on = haBrightness > 0;
    } else if (mode != OperationMode::OFF) {
        int cr, cg, cb;
        led.getCommandValues(cr, cg, cb);
        int maxc = cr;
        if (cg > maxc) {
            maxc = cg;
        }
        if (cb > maxc) {
            maxc = cb;
        }
        if (maxc > 8) {
            on = true;
            brightness = maxc * 255 / 2047;
            if (brightness < 1) {
                brightness = 1;
            }
            r = cr * 255 / maxc;
            g = cg * 255 / maxc;
            b = cb * 255 / maxc;
        }
    }

    JsonDocument doc;
    doc["state"] = on ? "ON" : "OFF";
    doc["brightness"] = brightness;
    doc["color_mode"] = "rgb";
    JsonObject color = doc["color"].to<JsonObject>();
    color["r"] = r;
    color["g"] = g;
    color["b"] = b;
    doc["effect"] = effect;

    char payload[384];
    size_t n = serializeJson(doc, payload, sizeof(payload));
    bool stateChanged = n > 0 && n < sizeof(payload) && strcmp(payload, lastState) != 0;
    if ((dirty || stateChanged || now - lastPublish >= 15000) && n > 0 && n < sizeof(payload)) {
        if (client.publish(topicLightState, payload, true)) {
            strncpy(lastState, payload, sizeof(lastState) - 1);
            lastState[sizeof(lastState) - 1] = '\0';
            lastPublish = now;
            dirty = false;
        }
    }

    int percent = led.getPowerLimitPercent();
    if (powerDirty || percent != lastPower || now - lastPublish >= 15000) {
        char power[8];
        snprintf(power, sizeof(power), "%d", percent);
        if (client.publish(topicPowerState, power, true)) {
            lastPower = percent;
            powerDirty = false;
        }
    }

    int kick = led.getKickPowerPercent();
    if (kickDirty || kick != lastKick || now - lastPublish >= 15000) {
        char kickBuf[8];
        snprintf(kickBuf, sizeof(kickBuf), "%d", kick);
        if (client.publish(topicKickState, kickBuf, true)) {
            lastKick = kick;
            kickDirty = false;
        }
    }
}

void MqttLamp::loop() {
    if (!net.hasMqtt()) {
        return;
    }
    if (WiFi.status() != WL_CONNECTED) {
        if (client.connected()) {
            client.disconnect();
        }
        return;
    }

    if (!client.connected()) {
        unsigned long now = millis();
        if (lastAttempt != 0 && now - lastAttempt < backoffMs) {
            return;
        }
        lastAttempt = now;
        if (!connectBroker()) {
            backoffMs = backoffMs < 2000 ? 2000 : backoffMs * 2;
            if (backoffMs > 60000) {
                backoffMs = 60000;
            }
            return;
        }
        backoffMs = 2000;
    }

    client.loop();
    if (pendingApply && state.getCurrentMode() == OperationMode::REMOTE) {
        applyRemoteOutput();
        pendingApply = false;
    }
    publishReports();
}
