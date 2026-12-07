#include "LEDController.h"

LEDController::LEDController(
    int rPin, int gPin, int bPin,
    int rChannel, int gChannel, int bChannel,
    int freq, int res
) : redPin(rPin), 
    greenPin(gPin), 
    bluePin(bPin),
    redChannel(rChannel), 
    greenChannel(gChannel), 
    blueChannel(bChannel),
    frequency(freq), 
    resolution(res) 
{
}

void LEDController::begin() {
    // Configure LED PWM channels
    ledcSetup(redChannel, frequency, resolution);
    ledcSetup(greenChannel, frequency, resolution);
    ledcSetup(blueChannel, frequency, resolution);
    
    // Attach PWM channels to GPIO pins, but swap red and blue
    ledcAttachPin(redPin, blueChannel);    // Red pin gets blue channel
    ledcAttachPin(greenPin, greenChannel); // Green stays same
    ledcAttachPin(bluePin, redChannel);    // Blue pin gets red channel
    
    // Initialize all LEDs to off
    ledcWrite(redChannel, 0);
    ledcWrite(greenChannel, 0);
    ledcWrite(blueChannel, 0);

    loadPowerLimit();
    loadKickPower();
}

void LEDController::updatePowerLimitFromPreferences() {
    preferences.begin("led", false);
    bool unlocked = preferences.getBool("unlocked", false);
    float fallback = unlocked ? UNLOCKED_POWER_LIMIT : LOCKED_POWER_LIMIT;
    // Missing key returns fallback, so lamps that only stored the bool keep
    // the safe 30% limit or the unlocked 60% limit.
    float stored = preferences.getFloat("limit", fallback);
    if (stored < 0.10f || stored > UNLOCKED_POWER_LIMIT + 0.001f) {
        stored = fallback;
    }
    currentPowerLimit = stored;
    preferences.end();
    Serial.printf("Power limit updated to: %f\n", currentPowerLimit);
}

void LEDController::storePowerLimit(float limit) {
    preferences.begin("led", false);
    preferences.putFloat("limit", limit);
    preferences.putBool("unlocked", limit > LOCKED_POWER_LIMIT + 0.005f);
    preferences.end();
    currentPowerLimit = limit;
}

void LEDController::applyCurrentOutput() {
    writePWM(redChannel, currentRed);
    writePWM(greenChannel, currentGreen);
    writePWM(blueChannel, currentBlue);
}

void LEDController::setPowerLimitPercent(int percent) {
    if (percent < 10) {
        percent = 10;
    }
    // The web UI's full-power ceiling stays the hard maximum.
    const int maxPercent = static_cast<int>(UNLOCKED_POWER_LIMIT * 100.0f + 0.5f);
    if (percent > maxPercent) {
        percent = maxPercent;
    }

    float limit = percent / 100.0f;
    if (percent == static_cast<int>(LOCKED_POWER_LIMIT * 100.0f + 0.5f)) {
        limit = LOCKED_POWER_LIMIT;
    } else if (percent == maxPercent) {
        limit = UNLOCKED_POWER_LIMIT;
    }
    storePowerLimit(limit);
    applyCurrentOutput();
    Serial.printf("Power limit set to %d%%\n", percent);
}

void LEDController::loadKickPower() {
    preferences.begin("led", false);
    int stored = preferences.getInt("kickpct", KICK_POWER_DEFAULT);
    preferences.end();
    if (stored < 0) {
        stored = 0;
    }
    if (stored > 100) {
        stored = 100;
    }
    kickPowerPercent_ = stored;
    Serial.printf("Kick power set to %d%% of the limited maximum\n", kickPowerPercent_);
}

void LEDController::setKickPowerPercent(int percent) {
    if (percent < 0) {
        percent = 0;
    }
    if (percent > 100) {
        percent = 100;
    }
    // Snap to the same 5% steps Home Assistant exposes.
    percent = ((percent + 2) / 5) * 5;
    preferences.begin("led", false);
    preferences.putInt("kickpct", percent);
    preferences.end();
    kickPowerPercent_ = percent;
    Serial.printf("Kick power set to %d%% of the limited maximum\n", percent);
}

int LEDController::kickDutyActual(int limitedMax, int targetActual) const {
    if (kickPowerPercent_ <= 0) {
        return targetActual;
    }
    int level = static_cast<int>(limitedMax * (kickPowerPercent_ / 100.0f));
    if (level < targetActual) {
        return targetActual;
    }
    return level;
}

void LEDController::loadPowerLimit() {
    updatePowerLimitFromPreferences();
}

void LEDController::checkAndUpdatePowerLimit() {
    updatePowerLimitFromPreferences();
}

void LEDController::unlock() {
    storePowerLimit(UNLOCKED_POWER_LIMIT);
    applyCurrentOutput();
}

void LEDController::resetToSafeMode() {
    storePowerLimit(LOCKED_POWER_LIMIT);
    applyCurrentOutput();
}

void LEDController::applyPowerLimit(int& red, int& green, int& blue) {
    float totalPower = (red + green + blue) / (3.0f * 2047.0f);
    if (totalPower > currentPowerLimit) {
        float scale = currentPowerLimit / totalPower;
        red = static_cast<int>(red * scale);
        green = static_cast<int>(green * scale);
        blue = static_cast<int>(blue * scale);
    }
}

LEDController::KickState* LEDController::kickStateFor(int channel) {
    if (channel < 0 || channel >= KICK_CHANNEL_MAX) {
        return nullptr;
    }
    return &kicks_[channel];
}

bool LEDController::kickEnabled(int channel) const {
    if (channel == redChannel) {
        return KICK_ENABLE_RED;
    }
    if (channel == greenChannel) {
        return KICK_ENABLE_GREEN;
    }
    if (channel == blueChannel) {
        return KICK_ENABLE_BLUE;
    }
    return false;
}

unsigned long LEDController::kickDurationMs(int channel) const {
    if (channel == blueChannel) {
        return KICK_DURATION_MS_BLUE;
    }
    if (channel == greenChannel) {
        return KICK_DURATION_MS_GREEN;
    }
    return KICK_DURATION_MS_RED;
}

void LEDController::writePWM(int channel, int value) {
    const int maxCount = pwmMax();
    value = constrain(value, 0, maxCount);
    const int targetActual = static_cast<int>(value * currentPowerLimit);
    const int limitedMax = static_cast<int>(maxCount * currentPowerLimit);

    KickState* ks = kickStateFor(channel);
    if (ks == nullptr || !kickEnabled(channel)) {
        if (ks != nullptr) {
            ks->active = false;
            ks->lastActual = targetActual;
        }
        ledcWrite(channel, targetActual);
        return;
    }

    const int kickDuty = kickDutyActual(limitedMax, targetActual);

    if (ks->active) {
        if (targetActual <= KICK_OFF_THRESHOLD) {
            ks->active = false;
            ks->pendingValue = value;
            ks->lastActual = targetActual;
            ledcWrite(channel, targetActual);
            return;
        }
        ks->pendingValue = value;
        if (kickDuty <= targetActual) {
            ks->active = false;
            ks->lastActual = targetActual;
            ledcWrite(channel, targetActual);
            return;
        }
        // Already kicking: keep the boost on and just remember the new target.
        ledcWrite(channel, kickDuty);
        return;
    }

    const bool fromOff = ks->lastActual <= KICK_OFF_THRESHOLD;
    if (fromOff && targetActual > KICK_OFF_THRESHOLD && kickDuty > targetActual) {
        ks->active = true;
        ks->endMs = millis() + kickDurationMs(channel);
        ks->pendingValue = value;
        ledcWrite(channel, kickDuty);
        return;
    }

    ks->lastActual = targetActual;
    ledcWrite(channel, targetActual);
}

void LEDController::update() {
    const unsigned long now = millis();
    const int channels[] = {redChannel, greenChannel, blueChannel};
    for (int channel : channels) {
        KickState* ks = kickStateFor(channel);
        if (ks == nullptr || !ks->active) {
            continue;
        }
        if ((int32_t)(now - ks->endMs) < 0) {
            continue;
        }
        const int targetActual = static_cast<int>(ks->pendingValue * currentPowerLimit);
        ledcWrite(channel, targetActual);
        ks->lastActual = targetActual;
        ks->active = false;
    }
}

void LEDController::setPWMDirectly(int red, int green, int blue) {
    // Constrain values first
    red = constrain(red, 0, 2047);
    green = constrain(green, 0, 2047);
    blue = constrain(blue, 0, 2047);

    commandRed = red;
    commandGreen = green;
    commandBlue = blue;

    // Apply RGB trim values
    red = static_cast<int>(red * RED_TRIM);
    green = static_cast<int>(green * GREEN_TRIM);
    blue = static_cast<int>(blue * BLUE_TRIM);

    bool updateRed = shouldUpdate(currentRed, red);
    bool updateGreen = shouldUpdate(currentGreen, green);
    bool updateBlue = shouldUpdate(currentBlue, blue);

    #ifdef DEBUG_LED
    if (Serial) {
        Serial.printf("DEBUG: Writing to channels - Red(ch%d): %d, Green(ch%d): %d, Blue(ch%d): %d\n",
        redChannel, red, greenChannel, green, blueChannel, blue);
    }
    #endif

    if (updateRed || updateGreen || updateBlue) {
        if (updateRed) {
            currentRed = red;
            writePWM(redChannel, red);
        }
        if (updateGreen) {
            currentGreen = green;
            writePWM(greenChannel, green);
        }
        if (updateBlue) {
            currentBlue = blue;
            writePWM(blueChannel, blue);
        }
    }
}

bool LEDController::shouldUpdate(int current, int new_value) {
    // Always accept off <-> on so a low first command still reaches writePWM
    // and can trigger kick-start. The idle noise threshold would otherwise
    // swallow small turn-on values.
    if (current <= KICK_CMD_OFF_THRESHOLD && new_value > KICK_CMD_OFF_THRESHOLD) {
        lastChangeTime = millis();
        updateThreshold = minThreshold;
        return true;
    }
    if (current > KICK_CMD_OFF_THRESHOLD && new_value <= KICK_CMD_OFF_THRESHOLD) {
        lastChangeTime = millis();
        updateThreshold = minThreshold;
        return true;
    }

    if(abs(current - new_value) > noiseThreshold){ //if the noise threshold is exceeded
        lastChangeTime = millis(); //start a timer
        updateThreshold = minThreshold; //make the pots sensative
    } else if (millis() - lastChangeTime > idleTimeThreshold) { //if the timer is up
            updateThreshold = noiseThreshold;
        }

  return abs(current - new_value) > updateThreshold;
}
