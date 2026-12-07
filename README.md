Firmware Update Instructional Video: https://youtu.be/KALXqIxTB14

To upload code to blank ESP32-C3 via USB:
1. Hold the button down
2. Apply 12V
3. Plug in USB
4. Upload code
5. You can release the button once the code starts uploading
6. Power cycle

## Home Assistant

The lamp can be controlled from Home Assistant over MQTT. There is no ESPHome. The physical modes, the `Color_Shadow` access point, the power limit, and the LED path are unchanged: every color, including MQTT and the web page, goes through `LEDController::setPWMDirectly()`, which applies the RGB trim and the stored power limit.

The safe limit stored for a new lamp is still 30% (`unlocked` false in Preferences). Unlocking from the web UI, or setting the power-limit entity to 60, raises it to the existing full-power ceiling of 60%. Home Assistant cannot set the limit above 60%.

When a color channel goes from off to a low duty cycle, the controller pulses that channel at the current power-limited maximum for a few tens of milliseconds, then drops to the commanded level. Kick height is a percentage of that limited maximum (default 50%; 100% is a full limited pulse, 0 disables it) and is stored in Preferences. It never goes below the commanded duty. This kick-start gets the blue LED (and the other channels) to light at low settings without raising the steady-state limit. Duration stays fixed: 70 ms for blue, 50 ms for red and green. PWM is unchanged: 19 kHz, 11-bit.

This firmware does not read a heatsink temperature sensor, and it does not switch the LEDs off at 63°C. That 63°C line is only the warning shown by the web UI. Because MQTT cannot write the PWM pins itself, it also cannot bypass the power limit the LED driver already applies.

### What you need to fill in

The broker on this network does not allow anonymous clients. Provide either compile-time defaults, the web form, or both:

| Value | Notes |
| --- | --- |
| Wi-Fi SSID | 2.4 GHz only. The ESP32-C3 has no 5 GHz radio. |
| Wi-Fi password | Leave blank on the web form to keep the saved password. |
| MQTT host | LAN address of the Mosquitto host. A Docker bridge address is not reachable from the lamp. |
| MQTT port | Usually `1883`. |
| MQTT username | Required by the broker. |
| MQTT password | Leave blank on the web form to keep the saved password. |

Copy the example and edit it locally. `include/secrets.h` is gitignored:

```bash
cp include/secrets.example.h include/secrets.h
```

A value saved from the web UI overrides the matching `secrets.h` entry. Clear the SSID or the MQTT host on that form and save to fall back to `secrets.h`.

### Wi-Fi

On boot the lamp joins the home network as a station when an SSID is available. It does not start the access point until the button selects Wi-Fi mode.

In Wi-Fi mode the access point is still `Color_Shadow` / `password` at `http://192.168.4.1`, and the station connection stays up beside it (`WIFI_AP_STA`). The color page is unchanged. Below it, the Home Assistant form stores the station and MQTT settings in Preferences. `colorshadow.local` is still advertised while the access point is up.

The first time, either flash a `secrets.h` or use the access point to enter the broker. After that, MQTT stays connected in every mode, including when the access point is off.

### Modes

The button still cycles Direct RGB knobs, Mixed (tint / temperature / luminance), Wi-Fi, and Off.

A Home Assistant color, brightness, or on command switches the lamp to remote control and drives the LEDs from that command. The effect list is:

- `Home Assistant`
- `Direct knobs`
- `Mixed (tint/temp/lum)`
- `WiFi (web UI)`
- `Off`

One button press cancels remote control and returns to the physical mode that was active before it. The next press cycles modes as before. Turning any knob by a clear amount (after a short settle) also cancels remote control and returns to Direct knobs or Mixed, whichever of those was active; otherwise it returns to Direct knobs.

The state topic reports the mode that is actually driving the lamp.

### Entities and topics

Discovery is published under the default `homeassistant` prefix and uses one device, **Color Shadow Lamp** (manufacturer RCTestFlight). `<id>` is the station MAC, twelve hex characters.

| Entity | Discovery topic | Command | State |
| --- | --- | --- | --- |
| Light (JSON schema: on/off, RGB, brightness, effect) | `homeassistant/light/color_shadow_<id>/config` | `color-shadow/<id>/light/set` | `color-shadow/<id>/light/state` |
| Power limit number, 10–60% | `homeassistant/number/color_shadow_<id>_power/config` | `color-shadow/<id>/power/set` | `color-shadow/<id>/power/state` |
| Kick power number, 0–100% in steps of 5 (config) | `homeassistant/number/color_shadow_<id>_kick/config` | `color-shadow/<id>/kick/set` | `color-shadow/<id>/kick/state` |
| Availability, retained, with LWT | | | `color-shadow/<id>/availability` (`online` / `offline`) |

Do not retain the command topics. The lamp retains discovery, availability, and state.

The light command is a Home Assistant JSON schema payload, for example `{"state":"ON","brightness":128,"color":{"r":255,"g":80,"b":40}}` or `{"effect":"Direct knobs"}`. The power command is a plain number, for example `45`. The kick-power command is the same, for example `50`.

Reconnects are non-blocking aside from a short TCP attempt (about 250 ms) and, if the broker accepts the socket but does not answer, a one-second MQTT timeout. The wait backs off from 2 seconds to 60 seconds. Hostname lookup runs on its own task so a slow DNS server does not stall the knob loop. An IP address for the broker skips that lookup.

### Build and flash

PlatformIO project, environment `esp32-c3-devkitm-1`. The web UI lives in SPIFFS (`data/`), so a firmware upload alone does not update the page.

```bash
pio run
pio run -t upload
pio run -t uploadfs
```

Use the same button-and-power sequence as a blank chip if the USB port does not enumerate. Do not commit `include/secrets.h`.

The current partition table (`min_spiffs.csv`) already has two OTA app slots of 1,875 KB and a 128 KB SPIFFS partition, so enabling OTA does not require a partition change.

After the lamp is on the home Wi-Fi, later firmware updates can use ArduinoOTA instead of USB. The password lives in `include/secrets.h` as `SECRET_OTA_PASSWORD` (gitignored). The host is `colorshadow.local`, port 3232. The first flash, and any filesystem update, is still USB:

```bash
pio run -e ota -t upload
# or, if mDNS does not resolve:
pio run -e ota -t upload --upload-port <lamp-ip>
```

The `ota` environment reads the password from `secrets.h`. This updates firmware only; run `pio run -t uploadfs` over USB if the web UI in `data/` changed. If `SECRET_OTA_PASSWORD` is empty, OTA is not started.


