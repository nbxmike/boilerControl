# Z-2WireCCTLights

Zephyr 4.5.0 firmware for one tunable-white two-wire fixture, on a classic
ESP32-D0WD-V3 30-pin DevKitC with 4 MB
flash, no PSRAM. Control and MQTT behavior derive from Z-MOSFETBoard;
the optional SH1106 display adapts Z-Valve's status and burn-in behavior.
This is not firmware for an ESP32-S2/S3/C3 or a MOSFET X4 board.

## Wiring and safety

| Resource | ESP32 pin / configuration |
| --- | --- |
| Warm-polarity IR2104 | `IN` GPIO18, MCPWM0 channel 0A, normal polarity |
| Cool-polarity IR2104 | `IN` GPIO19, MCPWM0 channel 0B, inverted polarity |
| SH1106 128x64 | GPIO21 SDA, GPIO22 SCL, I2C0, address 0x3c, 3.3 V and GND |
| UART0 | GPIO1 TX / GPIO3 RX, 115200 baud |

Reserve the following pins for a future 10BASE-T1S interface using the
Open Alliance TC-6 SPI-to-host interface. They are not used by the current
firmware; enable and configure an SPI controller and GPIO routing when adding
the interface:

| Reserved GPIO | Future function |
| --- | --- |
| GPIO25 | SPI SCLK |
| GPIO23 | SPI MOSI |
| GPIO26 | SPI MISO |
| GPIO27 | SPI chip select (CS) |
| GPIO34 | MAC-PHY interrupt (IRQ) input |

GPIO34 is input-only and has no internal pull-up/down; add an external pull-up
if required by the MAC-PHY IRQ output.

GPIO18/19 are non-strapping output pins on the stated 30-pin DevKit; the
display pins and local LED wiring are not changed. MCPWM0 channels 0A and 0B
share timer 0 at 1 kHz. Channel 0A produces the warm interval at the start
of each period; inverted channel 0B produces the cool interval at the end.
Both channels are synchronized, so the two polarity intervals do not overlap.
The Zephyr ESP32 MCPWM driver has 1% duty resolution; nonzero brightness is
rounded down to 1% increments with a 1% minimum. Active duty is capped at
99%, leaving a 10 us low-side interval every period to refresh the IR2104
bootstrap supplies.
GPIO16/17 are intentionally avoided because some modules use them for PSRAM.
GPIO0 is the boot strap; keep UART and boot pins free for programming.

The GPIOs are **3.3 V logic inputs** to the IR2104 drivers, not load outputs.
Connect GPIO18 to the `IN` pin of the bridge driving strip wire A and GPIO19
to the `IN` pin of the bridge driving strip wire B. Connect each bridge
switch-node output (`VS`) to its strip conductor. With GPIO18 high and GPIO19
low, wire A is driven to +24 V and wire B to return; the opposite state
produces the reverse polarity. If that first polarity lights the cool LEDs
on your particular strip, swap the two strip conductors to make it warm.

The IR2104 datasheet specifies 3.3 V-compatible logic inputs, a 10..20 V
`VCC` gate-drive supply, and bootstrap operation for each high-side output.
Follow its application circuit and the MOSFET/driver-board requirements for
bootstrap diodes/capacitors, decoupling, gate resistors and ratings. Tie each
driver's active-high `SD` shutdown input low for normal operation, and fit
pulldowns from both `IN` pins to `COM` so they remain low while the ESP32 is
reset or unpowered. Connect driver `COM`, 24 V supply return and ESP32 ground
together unless proper signal isolation is added. Never connect 24 V to an
ESP32 pin or to the IR2104 `VCC` pin.

For each 1 ms frame, the firmware drives wire A high for the warm share,
drives both wires to return during any unused brightness interval, then
drives wire B high for the cool share. Both IR2104 `IN` signals low therefore
holds both strip wires at return and is the normal OFF state. The warm and
cool times sum to the brightness-scaled active duty (subject to 1%
quantization and the 99% bootstrap-refresh limit); 153 mired is all cool and
454 mired is all warm. OFF retains brightness/temperature in RAM. This is
electrical blending, not calibrated color or constant perceived brightness.
PWM errors attempt to drive both bridge inputs low and stop networking.

Use a fused, current-limited 24 V supply and verify the logic waveforms and
both bridge switch nodes with the strip disconnected before connecting the
fixture. Confirm the strip polarity, voltage/current rating, MOSFET thermal
rating and board pinout before applying power. Disconnect power while
wiring; mains work requires qualified personnel. `include\board_pins.h`
contains the assigned GPIOs, MCPWM channels, period and polarity settings.

## MQTT

The default topic root is `TwoWireCctLight` and client/device name is
`CCT2WireLights`, distinct from Z-MOSFETBoard. For multiple units, change
both `STRIP_TOPIC_ROOT` and `STRIP_DEVICE_NAME` in
`include\strip_control.h` for each one.

| Subscribe, QoS 1 requested | Payload |
| --- | --- |
| `cmnd/TwoWireCctLight/POWER`, `cmnd/TwoWireCctLight/SET` | ON/OFF, TRUE/FALSE, YES/NO or 1/0, case-insensitive; SET is not JSON |
| `cmnd/TwoWireCctLight/brightness` | Numeric text, truncated/clamped to 1..254 |
| `cmnd/TwoWireCctLight/brightnessWithOnOff` | As brightness, also turns on |
| `cmnd/TwoWireCctLight/colorTemp` | Numeric mired text, truncated/clamped to 153..454 |
| `cmnd/TwoWireCctLight/colorTempWithOnOff` | As colorTemp, also turns on |
| `lights/TwoWireCctLight/set` | JSON fields `state`, `brightness`, `color_temp`, or nested `color.temp` |

Example: `{"state":"ON","brightness":127,"color_temp":300}`. Numeric
strings and decimals are accepted; top-level `color_temp` wins over nested
`color.temp`. Other fields are ignored; no supported fields or invalid
values reject the entire command. Plain brightness/temperature and JSON
without `state` do not turn the fixture on. Send commands non-retained;
retained replays are handled like the reference. Payloads over 512 bytes,
unsupported QoS or incomplete payloads close the connection.

After accepted commands, retained QoS 0 publications are
`stat/TwoWireCctLight/POWER`, `stat/TwoWireCctLight/brightness`,
`stat/TwoWireCctLight/colorTemp`, and `lights/TwoWireCctLight/state`:

```json
{"device":"CCT2WireLights","state":"ON","brightness":127,"color_temp":300,"color_mode":"ct","time_utc":"2026-11-26T19:00:00Z"}
```

`time_utc` is null until SNTP succeeds. The retained
`stat/TwoWireCctLight/manuallyTriggeredPower`, `manuallyTriggeredBrightness`
and `manuallyTriggeredColorTemp` flags turn ON for supplied fields, clear
after five seconds, and are OFF at startup/reconnect; WithOnOff sets only
its brightness or temperature flag. Retained Home Assistant JSON discovery
is at `homeassistant/light/TwoWireCctLight/light/config`, scale 254.
Power is reset OFF on startup, reconnect and detected session failure;
brightness and temperature persist only until reboot (defaults 127, 454).
Broker retained state may be stale during an outage: this is not an
instantaneous hardware interlock. MQTT is plaintext TCP; use a trusted
isolated LAN, as TLS and provisioning are not implemented.

## Display

The optional SH1106 displays IPv4 or `down`, MQTT Up/Down, ON/OFF and
brightness, then mireds. MQTT is Up only after subscriptions and setup.
It redraws on changes or every minute; as in Z-Valve and Z-MOSFETBoard,
each redraw shifts the text right by one character to reduce burn-in,
returning to the left before the longest line would be clipped.
Display setup failure is logged and control continues; refresh failures are
retried after five seconds. The 5x7 font permits a full IPv4 address.

## Configure, build and flash

Install Python 3.12+, west, CMake, Ninja, a working `dtc`, Zephyr SDK 1.0.1
with `gnu\xtensa-espressif_esp32_zephyr-elf`, and required Espressif blobs.
The included `west.yml` pins Zephyr v4.5.0 and the required modules. From
the project directory, create its own Python environment and, for a new
checkout outside an existing west workspace, initialize the workspace:

```powershell
python -m venv .venv
$python = (Resolve-Path .venv\Scripts\python.exe).Path
& $python -m pip install west
& $python -m west init -l .
& $python -m west update
& $python -m pip install -r ..\zephyr\scripts\requirements-base.txt -r ..\modules\hal\espressif\zephyr\requirements.txt
& $python -m west blobs fetch hal_espressif
```

`west update` and the blob fetch require network access. Follow Zephyr's
instructions for the Espressif blobs and their licenses. An existing
compatible west workspace can instead be used unchanged: skip `west init`
and `west update`, and install the requirements from its Zephyr and
Espressif module directories. It must have Zephyr v4.5.0 and the modules
and blobs required by this application.

The supplied Windows VS Code tasks use `.venv\Scripts\python.exe`; they and
the terminal and CMake settings put its Scripts directory first in `PATH`
and set `WEST_PYTHON` to the same interpreter. They use the existing west
workspace and inherit SDK and other tool settings from the environment.
Make sure CMake, Ninja and a working `dtc` are on `PATH`, and set
`ZEPHYR_SDK_INSTALL_DIR` if the SDK is not automatically detected. Restart
VS Code after changing environment variables. After changing interpreters,
use a pristine build (`west build -p always`) to replace cached CMake Python
settings.

On Windows, a short workspace path helps avoid toolchain path-length limits.
After moving the project, recreate `.venv` and use a pristine build; west
workspace configuration and other projects with absolute paths may also
need updating.

Copy the placeholder template only when configuring the device:

```powershell
Copy-Item local.conf.example local.conf
```

Set Wi-Fi SSID/password, broker host/port, optional MQTT username/password
and SNTP host in `local.conf`. An empty Wi-Fi password selects an open
network; an empty broker username selects anonymous access. Without valid
required configuration the build still works, logs the problem, keeps
outputs OFF, displays down status and does not start network connections.
The ignored local config and resulting firmware/build files contain secrets;
do not distribute them.

```powershell
$env:ZEPHYR_TOOLCHAIN_VARIANT = "zephyr"
$env:ZEPHYR_SDK_INSTALL_DIR = "D:\Tools\zephyr-sdk-1.0.1"
$python = (Resolve-Path .venv\Scripts\python.exe).Path
$env:WEST_PYTHON = $python
$env:PATH = "$(Split-Path $python);$env:PATH"
& $python -m west build -p auto -b esp32_devkitc/esp32/procpu -d build . -- -DCMAKE_EXPORT_COMPILE_COMMANDS=ON
```

If the first `dtc` in PATH is broken, add `-DDTC=C:\path\to\dtc.exe` after
the `--` CMake arguments. Open `Z-2WireCCTLights.code-workspace` for tasks
and IntelliSense; **Zephyr: Flash** builds and prompts for the COM port.
To flash manually only after verifying the intended board, run:

```powershell
$port = Read-Host "ESP32 COM port"
& $python -m west flash -d build --esp-device $port
```

Use the USB port or a 3.3 V UART adapter; hold GPIO0 low while resetting if
bootloader entry is required, then release it. Do not flash a connected load.

## Host tests and source map

```powershell
cmake -S tests -B build-tests -G Ninja -DCMAKE_C_COMPILER=gcc
cmake --build build-tests
ctest --test-dir build-tests --output-on-failure
```

Tests compile the portable control code with the actual Zephyr JSON parser
and exercise commands, atomic validation and all brightness/temperature
pairs, including the 1% non-overlapping PWM duty quantization. They require a
host GCC, CMake, Ninja and Zephyr source. The default source location is
`..\zephyr`; for another location set the `ZEPHYR_BASE` environment variable
before configuring, or pass `-DZEPHYR_BASE=C:\path\to\zephyr` to CMake.
When changing the location in an existing test build, pass the CMake option
to update its cached value. The tests do not test physical hardware, Wi-Fi,
MQTT, or OLED operation.
`src\main.c` owns network/MQTT/SNTP and state; `strip_control.c` parses and
mixes; `strip_hardware.c` applies PWM; `status_display.c` renders the OLED.
`app.overlay`, `prj.conf` and `Kconfig` define board and configuration.
