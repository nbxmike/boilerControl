# Testing the Z-MOSFETBoard with Tasmota

This guide explains how to run Tasmota on the same ESP32 board and the same two MOSFET outputs that the Zephyr firmware uses. The goal is to validate the hardware (MOSFET wiring, LED strip, power, and MQTT) before the Zephyr firmware is finished.

Tasmota can drive this board as an MQTT-controlled CCT (warm/cool white) light. It can do the job, but its CCT blend is not identical to the Zephyr firmware's blend, so brightness and color temperature will not match one-for-one.

## Pin mapping used by both firmwares

These values come from [esp32_mosfet_board_pinout.md](Hardware/esp32_mosfet_board_pinout.md).

| Function | ESP32 GPIO | Zephyr name | Tasmota template entry |
|---|---|---|---|
| MOSFET 1, warm white | GPIO16 | `STRIP_WARM_GPIO` | PWM1 (code 416) |
| MOSFET 2, cool white | GPIO17 | `STRIP_COOL_GPIO` | PWM2 (code 417) |
| Onboard status LED (D4) | GPIO23 | `STRIP_STATUS_LED_GPIO` | optional, see below |
| I2C SDA / SCL (OLED) | GPIO21 / GPIO22 | not used by Tasmota test | optional |

Notes:
- The MOSFETs are low-side switches. The strip `+` goes to VIN, and the strip `-` is switched to GND through the MOSFET. Active is HIGH.
- Only MOSFET 1 and MOSFET 2 are used here. The 4-channel board also has MOSFET 3 and 4, which are on GPIO25/26 or GPIO18/19 depending on the revision (check the silkscreen; see [esp32_mosfet_board_pinout.md](Hardware/esp32_mosfet_board_pinout.md)).
- Tasmota does not drive MOSFET 3 or 4. Leave those GPIOs as `None` in the template. The Zephyr firmware holds them inactive explicitly, but an unassigned gate may float, so check that channels 3 and 4 stay off (for example, with a multimeter) or add a pull-down resistor on each gate.
- GPIO16 and GPIO17 are shared by the Zephyr firmware and this Tasmota test. Flash and run only one firmware at a time.

## Step 1: Flash Tasmota to the ESP32

Use a Tasmota build for ESP32. Tasmota publishes separate binaries for the ESP32 family; choose the one that matches your chip (for this board, the ESP32-WROOM-32E, `tasmota32.bin`).

1. Open the Tasmota web installer at https://tasmota.github.io/install/ in Chrome or Edge.
2. Connect the board by USB and select the serial port.
3. Choose `Tasmota32` (ESP32) and install.
4. After reboot, join the `tasmota-XXXX` Wi-Fi network it creates, or use the installer's Wi-Fi setup page.
5. Enter the Wi-Fi SSID and password from your `local.conf` (do not copy them into any shared file).

The Tasmota web UI is then available at `http://<device-ip>/`.

## Step 2: Set the MQTT broker

In the web UI, go to **Configuration > Configure MQTT** and enter:

- Host: the broker address from your `local.conf` (`STRIP_MQTT_*` settings)
- Port: `STRIP_MQTT_PORT` from your `local.conf`
- Username and password: the `STRIP_MQTT_*` values from your `local.conf`
- Topic: `KitchenCombinedStrip`
- Full topic: leave the default `%prefix%/%topic%/`

With the default prefixes, Tasmota uses:
- Commands: `cmnd/KitchenCombinedStrip/<Command>`
- State: `stat/KitchenCombinedStrip/<Result>`
- Telemetry: `tele/KitchenCombinedStrip/...`

These match the topic base the Zephyr firmware uses. Tasmota command names are case-insensitive, so `cmnd/KitchenCombinedStrip/power` and `cmnd/KitchenCombinedStrip/POWER` both work.
Zephyr supports only the automation subset described in its [MQTT contract](README.md#kitchen-automation-compatibility), not all commands in this Tasmota guide.

## Step 3: Create a template for the two MOSFETs

1. Go to **Configuration > Configure Other > Template** (or **Configuration > Configure Module** on older builds).
2. Set **Name** to `Z-MOSFETBoard`.
3. Set **Base** to `18` (Generic) if the page asks for a base.
4. In the **GPIO** list, set:
   - GPIO16 to `PWM1`
   - GPIO17 to `PWM2`
   - GPIO23 to `LED1` (optional; this lights the onboard status LED for Tasmota's Wi-Fi/MQTT indication)
   - GPIO21 to `I2C SDA` and GPIO22 to `I2C SCL` (optional; only if you want Tasmota to use the OLED)
5. Save. The device reboots.

If you prefer the console, the template JSON has this form. The GPIO array index is the ESP32 GPIO number. Verify the codes on your Tasmota version before using them, because the numbers depend on the Tasmota release (PWM1 = 416 and PWM2 = 417 in the current GPIO conversion table):

```text
Template {"NAME":"Z-MOSFETBoard","GPIO":[0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,416,417,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0],"FLAG":0,"BASE":18}
Module 0
```

Then restart. Use `Module 0` to select the custom template, and check `Status 0` to confirm the GPIO assignments.

Replace the `0` values in the array with `416` at index 16 and `417` at index 17, as shown. The example above already does this. Do not change the other entries.

## Step 4: Configure the light as CCT

Tasmota treats two PWM outputs as a CCT light. Check this in the console:

- `Status 11` should show a light with color temperature support, and `CT` should be listed.
- If it is not, run `SetOption68 1` for the CT behavior and then reboot.

Set the color temperature range to match the Zephyr firmware's mired range, which is 153 (fully cool) to 500 (fully warm) per the Zephyr [README.md](README.md):

```text
CTRange 153,500
```

## Step 5: Test over MQTT

Publish these from any MQTT client (or the Tasmota console). Replace `KitchenCombinedStrip` if you changed the topic.

| Action | Topic | Payload |
|---|---|---|
| Power on | `cmnd/KitchenCombinedStrip/Power` | `ON` |
| Power off | `cmnd/KitchenCombinedStrip/Power` | `OFF` |
| Brightness 50 % | `cmnd/KitchenCombinedStrip/Dimmer` | `50` |
| Warm white (500 mireds) | `cmnd/KitchenCombinedStrip/CT` | `500` |
| Cool white (153 mireds) | `cmnd/KitchenCombinedStrip/CT` | `153` |
| Read full state | `cmnd/KitchenCombinedStrip/Status` | `0` |

Tasmota replies on `stat/KitchenCombinedStrip/RESULT` and `stat/KitchenCombinedStrip/POWER`.

Test order:
1. Power on at low brightness first (for example `Dimmer 10`) and confirm the LED strip is steady, with no flicker.
2. Check that the warm and cool MOSFETs switch independently with `CT 500` and `CT 153`.
3. Check MOSFET temperature and wiring with a multimeter if anything gets warm.

## Troubleshooting

- **No Wi-Fi or MQTT:** Check `Status 5` (network) and `Status 6` (MQTT). The Wi-Fi and broker values must match your `local.conf`.
- **Only one channel changes:** Recheck the template. GPIO16 must be `PWM1` and GPIO17 must be `PWM2`.
- **Strip does not switch:** Verify that the MOSFET gate is driven HIGH when on (active high, low-side). Check the strip's common connection to VIN and that the MOSFET drain is the switched side.
- **Brightness or color looks different from the Zephyr firmware:** Expected. Tasmota uses its own CCT algorithm, which is not identical to the Zephyr blend.

## Returning to the Zephyr firmware

Stop Tasmota's use of the pins before flashing the Zephyr build. The Zephyr build reflashes the full flash image, so no special cleanup is needed. Use `west flash` as usual.

## Is this possible?

Yes. The board's two MOSFETs on GPIO16 and GPIO17 map cleanly to Tasmota's two PWM outputs, and Tasmota supports a 2-channel CCT light over MQTT. This is a good way to validate the hardware before the Zephyr firmware is finished. The hardware is the same, so a result here (wiring, LED load, power, and MQTT timing) carries over to the Zephyr firmware.

This guide has not been tested on the physical board. Confirm the template codes and `CTRange` on your Tasmota version before relying on them.
