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

void LEDController::writePWM(int channel, int value) {
    value = static_cast<int>(value * currentPowerLimit);
    ledcWrite(channel, value);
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
    if(abs(current - new_value) > noiseThreshold){ //if the noise threshold is exceeded
        lastChangeTime = millis(); //start a timer
        updateThreshold = minThreshold; //make the pots sensative
    } else if (millis() - lastChangeTime > idleTimeThreshold) { //if the timer is up
            updateThreshold = noiseThreshold;
        }
    
  return abs(current - new_value) > updateThreshold;
}