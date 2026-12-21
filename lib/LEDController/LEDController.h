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

    // Brightness-dependent color calibration. Low-duty white comes out
    // yellow-green (blue, and to a lesser extent red, fall off faster than
    // green), so each channel gets a gain that depends on the drive level.
    // Gains are stored as percent, 100 = unchanged, at three knots of the
    // white-equivalent brightness: 10%, 20% and 30%. Between knots the gain
    // is linearly interpolated; from 30% to 100% it returns to 100, so full
    // brightness keeps the existing color. Strength scales the whole
    // correction, and 0 turns it off.
    static constexpr int CAL_KNOTS = 3;
    static constexpr int CAL_CHANNELS = 3;
    static constexpr int CAL_GAIN_MIN = 25;
    static constexpr int CAL_GAIN_MAX = 3000;
    static constexpr int CAL_STRENGTH_DEFAULT = 100;
    // Measured 2026-12-20 from photos of white at 10%..100%, white-balanced
    // against the TV text, referenced to the 80-100% white.
    static constexpr int CAL_GAIN_DEFAULT[CAL_CHANNELS][CAL_KNOTS] = {
        {111, 119, 107},   // red at 10%, 20%, 30%
        {100, 100, 100},   // green
        {1916, 186, 110},  // blue
    };
    int calStrength_ = CAL_STRENGTH_DEFAULT;
    int calGain_[CAL_CHANNELS][CAL_KNOTS] = {
        {111, 119, 107},
        {100, 100, 100},
        {1916, 186, 110},
    };
    void loadCalibration();
    void saveCalibration();
    // channelIdx: 0 red, 1 green, 2 blue. value is the post-trim command.
    int applyCalibration(int channelIdx, int value, float trim) const;
    float calibrationGain(int channelIdx, float levelPercent) const;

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

    // Calibration controls. channelIdx 0 red, 1 green, 2 blue; knot 0,1,2 =
    // 10%, 20%, 30%. Gains are percent (100 = unchanged).
    int getCalibrationStrength() const { return calStrength_; }
    void setCalibrationStrength(int percent);
    int getCalibrationGain(int channelIdx, int knot) const;
    void setCalibrationGain(int channelIdx, int knot, int percent);
    void resetCalibrationDefaults();

    bool shouldUpdate(int current, int new_value);
    void adjustThreshold(int current, int new_value);
};

#endif