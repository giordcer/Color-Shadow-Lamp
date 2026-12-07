#include <Arduino.h>
#include "LEDController.h"
#include "LTTController.h"
#include "WiFiManager.h"
#include "State.h"
#include "NetConfig.h"
#include "MqttLamp.h"
#include "LampOTA.h"

const int RED_PIN = 5;
const int GREEN_PIN = 6;
const int BLUE_PIN = 7;

const int POT_RED_PIN = 4;
const int POT_GREEN_PIN = 3;
const int POT_BLUE_PIN = 0;

const int MOVING_AVERAGE_SIZE = 8; // Size of the moving average window
const int KNOB_TAKEOVER = 120;     // Counts of travel that cancel Home Assistant control

int pot1Values[MOVING_AVERAGE_SIZE] = {0};
int pot2Values[MOVING_AVERAGE_SIZE] = {0};
int pot3Values[MOVING_AVERAGE_SIZE] = {0};
int potIndex = 0;

int lastPot1 = 0;
int lastPot2 = 0;
int lastPot3 = 0;

//unsigned long potTimer = 0;
//const int potInterval = 50; // Check every 50ms
//bool potChanged = false;

LEDController ledController(
    RED_PIN, GREEN_PIN, BLUE_PIN,
    0, 1, 2);

LTTController lttController(ledController);
NetConfig netConfig;
WiFiManager wifiManager(ledController, netConfig);
StateHandler stateHandler(ledController);
MqttLamp mqttLamp(ledController, stateHandler, netConfig);
LampOTA lampOta;

unsigned long bootMillis = 0;

int readAveragedADC(int pin, int samples = 4)
{
  int32_t sum = 0;
  for (int i = 0; i < samples; i++)
  {
    sum += analogReadMilliVolts(pin);
  }
  return sum / samples;
}

int calculateMovingAverage(int *values, int size)
{
  int sum = 0;
  for (int i = 0; i < size; i++)
  {
    sum += values[i];
  }
  return sum / size;
}

void setup()
{
  Serial.begin(115200);
  ledController.begin();
  stateHandler.begin();
  netConfig.begin();
  wifiManager.startStation(true);
  mqttLamp.begin();
  bootMillis = millis();

  analogSetAttenuation(ADC_2_5db);
  analogSetPinAttenuation(POT_RED_PIN, ADC_2_5db);
  analogSetPinAttenuation(POT_GREEN_PIN, ADC_2_5db);
  analogSetPinAttenuation(POT_BLUE_PIN, ADC_2_5db);
}

void loop()
{
  wifiManager.loop();
  if (netConfig.applyQueued())
  {
    wifiManager.startStation(true);
    mqttLamp.reconfigure();
  }
  mqttLamp.loop();
  lampOta.loop();
  ledController.update();

  static unsigned long lastUpdate = 0;
  const unsigned long UPDATE_INTERVAL = 20;

  unsigned long currentMillis = millis();
  if (currentMillis - lastUpdate >= UPDATE_INTERVAL)
  {
    lastUpdate = currentMillis;
    stateHandler.update();

    int pot1 = readAveragedADC(POT_RED_PIN);
    int pot2 = readAveragedADC(POT_GREEN_PIN);
    int pot3 = readAveragedADC(POT_BLUE_PIN);

    pot1 = map(constrain(pot1, 5, 950), 5, 950, 0, 2047); // Left pot (meant for Red)
    pot2 = map(constrain(pot2, 5, 950), 5, 950, 0, 2047); // Middle pot (meant for Green)
    pot3 = map(constrain(pot3, 5, 950), 5, 950, 0, 2047); // Right pot (meant for Blue)

    // Update moving average arrays
    pot1Values[potIndex] = pot1;
    pot2Values[potIndex] = pot2;
    pot3Values[potIndex] = pot3;
    potIndex = (potIndex + 1) % MOVING_AVERAGE_SIZE;

    // Calculate moving averages
    pot1 = calculateMovingAverage(pot1Values, MOVING_AVERAGE_SIZE);
    pot2 = calculateMovingAverage(pot2Values, MOVING_AVERAGE_SIZE);
    pot3 = calculateMovingAverage(pot3Values, MOVING_AVERAGE_SIZE);

    //Serial.print("pot1: ");
    //Serial.print(pot1);
    //Serial.print(", pot2: ");
    //Serial.print(pot2);
    //Serial.print(", pot3: ");
    //Serial.println(pot3);

    static bool remoteSnapshotValid = false;
    static int snap1 = 0;
    static int snap2 = 0;
    static int snap3 = 0;
    static unsigned long remoteSince = 0;

    OperationMode mode = stateHandler.getCurrentMode();
    if (mode == OperationMode::REMOTE)
    {
      if (!remoteSnapshotValid && currentMillis - bootMillis > 500)
      {
        snap1 = pot1;
        snap2 = pot2;
        snap3 = pot3;
        remoteSnapshotValid = true;
        remoteSince = currentMillis;
      }
      else if (remoteSnapshotValid && currentMillis - remoteSince > 1500)
      {
        int d1 = pot1 - snap1;
        int d2 = pot2 - snap2;
        int d3 = pot3 - snap3;
        if (d1 < 0) d1 = -d1;
        if (d2 < 0) d2 = -d2;
        if (d3 < 0) d3 = -d3;
        if (d1 > KNOB_TAKEOVER || d2 > KNOB_TAKEOVER || d3 > KNOB_TAKEOVER)
        {
          stateHandler.relinquishToKnobs();
          mode = stateHandler.getCurrentMode();
          remoteSnapshotValid = false;
        }
      }
    }
    else
    {
      remoteSnapshotValid = false;
    }

    static bool wasInWiFiMode = false;
    bool isInWiFiMode = mode == OperationMode::WIFI;

    if (isInWiFiMode)
    {
      wifiManager.update();
    }

    if (isInWiFiMode && !wasInWiFiMode)
    {
      wifiManager.begin();
      ledController.checkAndUpdatePowerLimit();
    }
    else if (!isInWiFiMode && wasInWiFiMode)
    {
      wifiManager.stop();
      ledController.setPWMDirectly(0, 0, 0);
      ledController.checkAndUpdatePowerLimit();
    }
    wasInWiFiMode = isInWiFiMode;

    switch (mode)
    {
    case OperationMode::RGB:
      // pot1 is LEFT (physically red), pot3 is RIGHT (physically blue)
      // since the LED pins are now swapped in begin(), we need to swap these too
      ledController.setPWMDirectly(pot3, pot2, pot1); // Swap values to match physical layout
      break;
    case OperationMode::LTT:
      lttController.updateLTT(pot1, pot2, pot3);
      break;
    case OperationMode::REMOTE:
      mqttLamp.applyRemoteOutput();
      break;
    case OperationMode::OFF:
      ledController.setPWMDirectly(0, 0, 0);
      break;
    case OperationMode::WIFI:
      // LED control happens via WiFi in WIFI mode
      break;
    }
  }
  delay(2);
}
