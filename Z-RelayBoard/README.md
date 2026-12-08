# Thermostat Router Firmware

Firmware for the ESP32-WROOM-32 / ESP32 DevKitC V4 (38 pin module) installed on the ES32A08 board with the processor target being the classic ESP32. The ES32A08 74HC595 output pins and integrated display use the pin assignments from its board support package.

## MQTT

Wi-Fi and MQTT settings are kept in the ignored `local.conf`. The broker host and port can be changed there to values reachable on your network. This file is local and is not included in a clone; securely transfer it to each build machine. The firmware connects to 2.4 GHz Wi-Fi, as supported by the ESP32.

### Commands received

The application subscribes to these exact topics at QoS 1:

| Zone | Command topic | State topic | Relay pair (odd, even) |
| --- | --- | --- | --- |
| 1 | `thermostat-router/zone1/set` | `thermostat-router/zone1/state` | 1, 2 |
| 2 | `thermostat-router/zone2/set` | `thermostat-router/zone2/state` | 3, 4 |
| 3 | `thermostat-router/zone3/set` | `thermostat-router/zone3/state` | 5, 6 |
| 4 | `thermostat-router/zone4/set` | `thermostat-router/zone4/state` | 7, 8 |

Publish exactly one of these case-sensitive, plain-text payloads, with no
extra whitespace or newline:

| Payload | Action for the addressed zone | Display |
| --- | --- | --- |
| `bypass` | Deenergize both relays; return to bypass. | `b` |
| `on` | Energize both relays. | `1` |
| `off` | Deenergize the odd relay and energize the even relay. | `0` |

A valid command changes only its addressed zone and publishes that zone's
state after applying it, even when the requested mode was already active.
Invalid topics or payloads are ignored. Payloads larger than 64 bytes or
messages delivered above QoS 1 end the MQTT session and cause a reconnect.
For example, publishing `on` to `thermostat-router/zone2/set` energizes relays
3 and 4 and publishes `on` to `thermostat-router/zone2/state`.

All zones start in `bypass` after reset. **Do not retain commands** if reset
bypass must persist: the broker can replay a retained command after the
firmware reconnects, and the firmware will apply it. Loss of connectivity
leaves the last commanded relay states in place.

### Data published

All application publications use QoS 0 and are retained by the broker.
Payloads are plain text:

| Topic | Payloads | When published |
| --- | --- | --- |
| `thermostat-router/zone1/state` through `thermostat-router/zone4/state` | `bypass`, `on`, or `off` | All four after each successful subscription; the addressed zone after each valid command; and one zone every 120 seconds in round-robin order (each zone about every eight minutes). |
| `thermostat-router/availability` | `online`, `offline` | `online` after subscribing and publishing the initial states; `offline` is the retained last will published by the broker when it detects an unexpected connection loss. |

State reports describe the commanded mode, not measured relay contacts.
Retained state can be stale while the device is offline; check availability
as well. The application publishes no other MQTT data. It uses MQTT 3.1.1
over unencrypted TCP; use an appropriately trusted network.

The display shows the four zone modes from left to right and shows `----` for
five seconds every 25 seconds.

## ES32A08 onboard peripherals and GPIO assignments

The following describes the unmodified board in the
[ES32A08 revision 1.0 schematic](References/Schematic_ES32A08.pdf), dated
2023-07-13, and the supplied board-support examples. GPIO numbers are ESP32
signal numbers, not connector pin numbers. Confirm your board revision before
rewiring; a peripheral unused by this firmware is still electrically connected.

### Relays and four-digit seven-segment display

Eight relays and the four-digit display share three cascaded 74HC595 output
shift registers (U8, U6 and U5). They are not individually connected to ESP32
GPIOs.

| ESP32 GPIO | Board signal | Function |
| --- | --- | --- |
| 13 | `DATA_595` | Serial data into the output-register chain |
| 27 | `CLOCK_595` | Shift clock |
| 14 | `LATCH_595` | Latch shifted data onto the outputs |
| 4 | `595_OE` | Active-low output enable, shared by the registers |

U8 selects the display digits, U6 drives segments A-G and the decimal point,
and U5 drives the eight relay channels through the U2 ULN2803 driver. Each
relay also has a channel indicator LED. Relays K1-K8 expose NO, COM and NC
contacts on CN1-CN8 respectively; the schematic numbers each connector's pins
1 = NO, 2 = COM, 3 = NC.

The firmware uses this chain for all relay commands and display multiplexing.
Do not repurpose its four GPIOs while retaining these functions.

### Opto-isolated digital inputs

Eight optocoupler input channels feed the U11 74HC165 parallel-input serial
shift register. CN14-CN16 expose inputs IN1-IN8 and a ground connection.
The ESP32 reads the register rather than eight separate input GPIOs.

| ESP32 GPIO | Board signal | Function |
| --- | --- | --- |
| 16 | `LOAD_165` | Active-low parallel load |
| 17 | `CLK_165` | Serial shift clock |
| 5 | `DATA165` | Serial data from the input register |

These inputs are not read by this firmware. Their field terminals are not
general-purpose 3.3 V GPIO connections.

### Buttons and indicator LED

| Peripheral | ESP32 GPIO | Electrical behavior |
| --- | --- | --- |
| KEY1 | 18 | Button connects the signal to ground when pressed |
| KEY2 | 19 | Button connects the signal to ground when pressed |
| KEY3 | 21 | Button connects the signal to ground when pressed |
| KEY4 | 23 | Button connects the signal to ground when pressed |
| `PWR` LED | 15 | GPIO-controlled, active low, through R21 |

The buttons need input pull-ups when used as inputs. Neither the buttons nor
this GPIO-controlled LED are used by the application. KEY3 must be isolated
for the OLED wiring described below. GPIO15 is also an ESP32 boot-strapping
pin, so external circuits must respect its reset requirements.

### Analog inputs

The board provides four current inputs and four voltage inputs, conditioned
by LM324 amplifiers U4 and U3 respectively. The schematic labels the current
range 0-20 mA and the voltage range 0-10 V.

| Field input | Connector | Board ADC net | ESP32 GPIO | ESP32 ADC channel | Buffer output |
| --- | --- | --- | --- | --- | --- |
| I1 | CN10 | `ADC0` | 36 | ADC1 channel 0 | U4 pin 14 |
| I2 | CN10 | `ADC1` | 39 | ADC1 channel 3 | U4 pin 8 |
| I3 | CN9 | `ADC2` | 34 | ADC1 channel 6 | U4 pin 1 |
| I4 | CN9 | `ADC3` | 35 | ADC1 channel 7 | U4 pin 7 |
| V1 | CN11 | `ADC4` | 32 | ADC1 channel 4 | U3 pin 14 |
| V2 | CN11 | `ADC5` | 33 | ADC1 channel 5 | U3 pin 8 |
| V3 | CN12 | `ADC6` | 25 | ADC2 channel 8 | U3 pin 1 |
| V4 | CN12 | `ADC7` | 26 | ADC2 channel 9 | U3 pin 7 |

The board's `ADC0`-`ADC7` net names are not ESP32 ADC channel numbers.
Current inputs use shunt resistors and buffering; voltage inputs use dividers
and buffering. These field terminals are therefore **not direct GPIO access**.
All eight inputs are unused by this firmware. ADC2 conversion on the classic
ESP32 conflicts with Wi-Fi use; this restriction does not prevent GPIO25/26
from being used for digital functions after suitable hardware isolation.

Before reusing an analog GPIO for SPI or another digital interface, isolate
it from its actively driven amplifier-output network. Leaving the field
terminal disconnected is insufficient. GPIO34-39 are input-only and have no
internal pull-ups/pull-downs; GPIO25/26/32/33 support digital outputs as well
as inputs. SPI MISO and IRQ can use input-only pins, but SCLK, MOSI and CS
require output-capable pins.

### RS485, console and other ESP32 connections

| ESP32 GPIO | Board signal | Function |
| --- | --- | --- |
| 1 | `TXD` | UART transmit into the U9 BL3085 RS485 transceiver |
| 3 | `RXD` | UART receive from the RS485 receiver path |
| 22 | `R/D` | RS485 direction control, joining driver-enable and active-low receiver-enable |

CN13 exposes RS485 A+/B-, ground and the board supply input. GPIO1/3 are also
UART0 console/programming signals on the DevKitC; external RS485 traffic can
interfere with console reception. RS485 is not used by this application.
GPIO22's transceiver connection must be isolated for the OLED.

Wi-Fi is built into the ESP32 and needs none of these peripheral GPIOs.
GPIO6-11 are reserved for the module's flash and must not be repurposed.
GPIO0/2/5/12/15 have boot-strapping roles, and GPIO16/17 availability also
depends on the fitted module's PSRAM connections. The GPIO21/22 I2C defaults
and the SPI defaults of a generic ESP32 DevKitC do not imply those signals
are free on the ES32A08 carrier.

## SH1106 OLED

The optional 128x64 SH1106 I²C display uses address `0x3c`: SDA on GPIO21,
SCL on GPIO22, 3.3 V power and common ground. Use suitable pull-ups from SDA
and SCL to **3.3 V**, accounting for any already on the module; do not pull
the bus up to 5 V or connect it to the RS485 A/B terminals.

**Board modification is required before connecting the OLED.** The
[ES32A08 schematic](References/Schematic_ES32A08.pdf) connects GPIO21 to
KEY3 and GPIO22 to the RS485 transceiver direction control. Electrically
isolate both connections from the ESP32 pins; merely leaving the button
unpressed or disabling RS485 in software does not isolate the circuitry.
This sacrifices KEY3 and the existing RS485 direction connection unless
they are separately rewired. Verify the actual board revision and isolation
with power and all relay loads disconnected before wiring or powering it.

The OLED shows the IPv4 address (or `Wi-Fi Down` until an address is ready),
MQTT `Up`/`Down`, and zones 1–4 as `byp`, `on`, or `off`. These are commanded
modes, not contact feedback. It uses a 5x7 font with one pixel of character spacing
and refreshes on changes and every minute. Each successful redraw advances the
text one character (six pixels) to the right, wrapping to the left before any
row would clip, to reduce burn-in. It does not shift the controller's display
start line or modify Zephyr's framebuffer implementation. Initialization or
refresh errors are logged; the relay and existing seven-segment display continue operating. A
failed refresh is retried every five seconds; an initialization failure
disables the OLED thread until restart.

## Hardware and safety

The three cascaded 74HC595 registers are shifted MSB-first in relay, digit,
segment order, using GPIO13 (data), GPIO27 (clock), GPIO14 (latch), and GPIO4
(active-low output enable). Digit selects are active low; segment and relay
bits are active high. The display is multiplexed independently of networking.
The firmware latches all relays off before enabling outputs, and sequences
relay pairs with a 20 ms settling delay to disconnect the thermostat before
applying forced 24 VAC, and remove forced 24 VAC before reconnecting it.

Output levels before firmware initialization, during reset, or on power loss
are not guaranteed. Verify the board, contact wiring, and actual relay
settling time with loads disconnected; use suitable external fail-safe
circuitry/interlocks. The opto inputs, analog inputs, buttons and RS485 are
not used by this application.

## Setup and build (Windows)

The application pins Zephyr 4.5.0 and its ESP32 dependencies in
`west\west.yml`; the local west workspace, Python environment, and downloaded
sources are ignored by git. Install Git, Python, CMake, Ninja, device-tree
compiler and a Zephyr SDK with the ESP32 toolchain separately. An existing
SDK such as `D:\Tools\zephyr-sdk-1.0.1` can be used without copying it.
From this directory:

```powershell
python -m venv .venv
.\.venv\Scripts\python.exe -m pip install west
```

In a checkout without a parent west workspace, initialize with
`.\.venv\Scripts\python.exe -m west init -l west`. If a parent west
workspace already exists, west refuses nested initialization; create the
local configuration instead, without changing the parent workspace:

```powershell
New-Item -ItemType Directory -Force .west | Out-Null
@(
    '[manifest]'
    'path = west'
    'file = west.yml'
    '[zephyr]'
    'base = zephyr'
) | Set-Content .west\config
```

Then fetch the pinned sources and install their Python requirements:

```powershell
.\.venv\Scripts\python.exe -m west update
.\.venv\Scripts\python.exe -m pip install -r zephyr\scripts\requirements.txt
.\.venv\Scripts\python.exe -m pip install -r modules\hal\espressif\zephyr\requirements.txt
.\.venv\Scripts\python.exe -m west blobs fetch hal_espressif
if (-not (Test-Path local.conf)) {
    Copy-Item local.conf.example local.conf
}
```

Edit `local.conf` with the Wi-Fi and MQTT settings before building; do not
overwrite an existing credentials file. The file is automatically included
as a Zephyr configuration overlay. Use an empty Wi-Fi password for an open
network, and set `CONFIG_ROUTER_MQTT_AUTH_ENABLED=n` for anonymous MQTT.
The firmware, generated configuration, and build artifacts can contain
secrets. The old `include\config_secrets.h` is no longer used; retain or
securely remove it as appropriate, especially if it contains other credentials.
Build using the installed SDK:

```powershell
$env:ZEPHYR_TOOLCHAIN_VARIANT = 'zephyr'
$env:ZEPHYR_SDK_INSTALL_DIR = 'D:\Tools\zephyr-sdk-1.0.1'
$env:ZEPHYR_BASE = (Resolve-Path zephyr).Path
$env:WEST_PYTHON = (Resolve-Path .venv\Scripts\python.exe).Path
$env:PATH = "$(Split-Path $env:WEST_PYTHON);$env:PATH"
$dtc = Join-Path $env:LOCALAPPDATA 'Microsoft\WinGet\Packages\oss-winget.dtc_Microsoft.Winget.Source_8wekyb3d8bbwe\usr\bin\dtc.exe'
& $dtc --version
& $env:WEST_PYTHON -m west build -p auto -b esp32_devkitc/esp32/procpu -d build . -- -DCMAKE_EXPORT_COMPILE_COMMANDS=ON "-DZEPHYR_SDK_INSTALL_DIR=$env:ZEPHYR_SDK_INSTALL_DIR" "-DPython3_EXECUTABLE=$env:WEST_PYTHON" "-DDTC=$dtc"
```

The example selects the locally installed WinGet `dtc`, because the first
`dtc` on this machine's PATH may be broken. On another machine set `$dtc` to
the full path of a working executable, verified with `dtc --version`.
Open `Z-RelayBoard.code-workspace` for the build and flash tasks. Both tasks
use this project's `.venv` and `zephyr` checkout with the SDK at
`D:\Tools\zephyr-sdk-1.0.1`. The build task prompts for a working `dtc.exe`;
the flash task builds first and asks for the COM port. CMake Tools uses the
same local Python, Zephyr checkout and SDK, and the WinGet `dtc` path above.
If these tools move, update the workspace and task settings. A previously
configured build directory may retain old toolchain paths; use a new build
directory or explicitly request a pristine build when changing toolchains.
Verify the intended device and disconnect loads before flashing or testing.

Portable routing and display tests can be run with a host C compiler:

```powershell
cmake -S tests -B build-tests -G Ninja -DCMAKE_C_COMPILER=gcc
cmake --build build-tests
ctest --test-dir build-tests --output-on-failure
```

These tests do not validate actual contacts, display, Wi-Fi or MQTT hardware.
