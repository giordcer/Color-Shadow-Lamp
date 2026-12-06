#ifndef STATE_H
#define STATE_H

#include <Arduino.h>
#include "LEDController.h"

enum class OperationMode {
    RGB,
    LTT,
    WIFI,
    OFF,
    REMOTE,
};

class StateHandler {
private:
    static constexpr int BUTTON_PIN = 9;
    static constexpr int DEBOUNCE_TIME = 50;

    OperationMode currentMode;
    OperationMode physicalMode;
    unsigned long lastButtonPress;
    bool buttonWasPressed;
    LEDController &ledController;

    void setCurrent(OperationMode mode) {
        if (currentMode == mode) {
            return;
        }
        currentMode = mode;
        Serial.printf("Mode -> %d\n", static_cast<int>(mode));
    }

public:
    StateHandler(LEDController &controller)
        : currentMode(OperationMode::RGB),
          physicalMode(OperationMode::RGB),
          lastButtonPress(0),
          buttonWasPressed(false),
          ledController(controller) {}

    void begin() {
        currentMode = OperationMode::RGB;
        physicalMode = OperationMode::RGB;
        pinMode(BUTTON_PIN, INPUT);
    }

    OperationMode getCurrentMode() const {
        return currentMode;
    }

    OperationMode getPhysicalMode() const {
        return physicalMode;
    }

    // MQTT color/brightness control. The physical mode is remembered so a
    // button press can hand the lamp back to the knobs, the web UI, or off.
    void enterRemote() {
        if (currentMode != OperationMode::REMOTE) {
            physicalMode = currentMode;
        }
        setCurrent(OperationMode::REMOTE);
    }

    // A Home Assistant effect, or the button, selects a real lamp mode.
    void setPhysicalMode(OperationMode mode) {
        if (mode == OperationMode::REMOTE) {
            enterRemote();
            return;
        }
        physicalMode = mode;
        setCurrent(mode);
    }

    // Knob movement cancels remote control and returns to a knob mode.
    void relinquishToKnobs() {
        if (currentMode != OperationMode::REMOTE) {
            return;
        }
        if (physicalMode != OperationMode::RGB && physicalMode != OperationMode::LTT) {
            physicalMode = OperationMode::RGB;
        }
        setCurrent(physicalMode);
        Serial.println("Knobs took control");
    }

    void update() {
        bool buttonIsPressed = (digitalRead(BUTTON_PIN) == 0);

        if (buttonIsPressed && !buttonWasPressed) {
            unsigned long now = millis();
            if (now - lastButtonPress >= DEBOUNCE_TIME) {
                lastButtonPress = now;

                // One press cancels Home Assistant and restores the mode it
                // interrupted. The next press cycles the physical modes.
                if (currentMode == OperationMode::REMOTE) {
                    setCurrent(physicalMode);
                } else {
                    switch (currentMode) {
                        case OperationMode::OFF:
                            physicalMode = OperationMode::RGB;
                            break;
                        case OperationMode::RGB:
                            physicalMode = OperationMode::LTT;
                            break;
                        case OperationMode::LTT:
                            physicalMode = OperationMode::WIFI;
                            break;
                        case OperationMode::WIFI:
                            physicalMode = OperationMode::OFF;
                            break;
                        case OperationMode::REMOTE:
                            break;
                    }
                    setCurrent(physicalMode);
                }
            }
        }
        buttonWasPressed = buttonIsPressed;
    }
};

#endif
