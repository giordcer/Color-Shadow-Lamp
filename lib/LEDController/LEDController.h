#ifndef LED_CONTROLLER_H
#define LED_CONTROLLER_H

#include <Arduino.h>
#include <Preferences.h>

static constexpr float RED_TRIM = 0.95f;   // Adjust these between 0.0-1.0
static constexpr float GREEN_TRIM = 1.0f;  // to trim individual colors
static constexpr float BLUE_TRIM = 0.40f; 

class LEDController {
private:
    const int redPin;
    const int greenPin;
    const int bluePin;
    const int frequency;
    const int resolution;
    const int redChannel;
    const int greenChannel;
    const int blueChannel;
    int currentRed = 0;
    int currentGreen = 0;
    int currentBlue = 0;
    int commandRed = 0;
    int commandGreen = 0;
    int commandBlue = 0;
    //int updateThreshold = 30;
    //bool shouldUpdate(int current, int new_value);

    static constexpr float LOCKED_POWER_LIMIT = 0.3f;   // 30% power
    static constexpr float UNLOCKED_POWER_LIMIT = 0.6f; // 60% power
    float currentPowerLimit = LOCKED_POWER_LIMIT;
    Preferences preferences;
    
    void applyPowerLimit(int& red, int& green, int& blue);
    void loadPowerLimit();
    void writePWM(int channel, int value);
    void updatePowerLimitFromPreferences();
    void applyCurrentOutput();
    void storePowerLimit(float limit);

    // Per-channel MOSFET/LED kick-start. A channel that was off and is
    // commanded to a low duty gets a brief pulse at the power-limited
    // maximum, then drops to the target. begin() swaps the red and blue
    // LEDC channels onto the pins, so kick is enabled on all three.
    static constexpr int KICK_OFF_THRESHOLD = 4;       // actual PWM counts treated as off
    static constexpr int KICK_CMD_OFF_THRESHOLD = 8;   // post-trim command treated as off
    static constexpr unsigned long KICK_DURATION_MS_RED = 50;
    static constexpr unsigned long KICK_DURATION_MS_GREEN = 50;
    static constexpr unsigned long KICK_DURATION_MS_BLUE = 70;
    static constexpr bool KICK_ENABLE_RED = true;
    static constexpr bool KICK_ENABLE_GREEN = true;
    static constexpr bool KICK_ENABLE_BLUE = true;
    static constexpr int KICK_CHANNEL_MAX = 8;
    static constexpr int KICK_POWER_DEFAULT = 50; // percent of the power-limited max

    struct KickState {
        bool active = false;
        unsigned long endMs = 0;
        int pendingValue = 0;
        int lastActual = 0;
    };

    KickState kicks_[KICK_CHANNEL_MAX];
    int kickPowerPercent_ = KICK_POWER_DEFAULT;

    void loadKickPower();
    int kickDutyActual(int limitedMax, int targetActual) const;

    KickState* kickStateFor(int channel);
    bool kickEnabled(int channel) const;
    unsigned long kickDurationMs(int channel) const;
    int pwmMax() const { return (1 << resolution) - 1; }

    float updateThreshold = 5; // Initial threshold - no need to change this
    float noiseThreshold = 20; // Max pot noise level should be below this
    float minThreshold = 5;  // Minimum threshold for high precision
    unsigned long lastChangeTime = 0;
    const unsigned long idleTimeThreshold = 7000;


public:
    LEDController(
        int redPin, int greenPin, int bluePin,
        int redChannel = 0, int greenChannel = 1, int blueChannel = 2,
        int frequency = 19000, int resolution = 11
    );
    void begin();
    void setPWMDirectly(int red, int green, int blue);
    void getPWMValues(int& red, int& green, int& blue) {
        red = currentRed;
        green = currentGreen;
        blue = currentBlue;
    }
    // Values last requested, before color trim and the power limit.
    void getCommandValues(int& red, int& green, int& blue) const {
        red = commandRed;
        green = commandGreen;
        blue = commandBlue;
    }
    bool isUnlocked() const { return currentPowerLimit > LOCKED_POWER_LIMIT + 0.005f; }
    int getPowerLimitPercent() const {
        return static_cast<int>(currentPowerLimit * 100.0f + 0.5f);
    }
    void setPowerLimitPercent(int percent);
    int getKickPowerPercent() const { return kickPowerPercent_; }
    void setKickPowerPercent(int percent);
    void unlock();
    void resetToSafeMode();
    void checkAndUpdatePowerLimit();
    // End any expired kick-start pulses. Call from loop() often; no delay.
    void update();

    bool shouldUpdate(int current, int new_value);
    void adjustThreshold(int current, int new_value);
};

#endif