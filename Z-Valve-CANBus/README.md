# Z-Valve-CANBus

CAN valve-control firmware for the classic **ESP32-D0WD-V3 / DevKitC-style
30-pin module, 4 MB flash**. No ESP32-S3, BTS7960, LEDC, or RC-servo PWM
output is included.

Four bidirectional valve motors retain the original normally-closed limit
inputs, reversal pause, travel timeout, Wi-Fi/MQTT behavior, and SH1106 I2C
display. An external CAN transceiver is required; the ESP32's native TWAI
controller replaces the four PWM signals.

Development history: This project began as a CAN-focused spin-off of the
original Z-Valve application. It is maintained as a standalone firmware
project and does not depend on that application or its development environment.

## Supported controllers

| `CONFIG_APP_MOTOR_CONTROLLER` | Implemented interface |
| --- | --- |
| `VICTOR_SPX` (default) | CTRE non-FRC CAN PercentOutput |
| `TALON_SRX` | CTRE non-FRC CAN PercentOutput |
| `DMC60C` | Digilent voltage/duty mode and NoDrive |

**One model is selected for all four valves**; mixed-model configurations are
not implemented. Assign device IDs **1, 2, 3, 4** using the manufacturer's
tools before commissioning; change the overlay if needed. IDs must be unique
and in 0-62.

**Jaguars were intentionally skipped**, with the user's approval, because of
FRC trusted-driver availability, generic-firmware/model uncertainty, and a
generic-firmware watchdog that can be kept alive by unrelated CAN traffic.
See [CAN-Interface.md](CAN-Interface.md) for the findings, firmware download
link, and references. Unsupported controller selections fail configuration.
Victor 888/884 and Talon FX are not CAN targets for this project.

This is a source-verified implementation, **not hardware-certified support**.
No CAN controller, transceiver, or motor has been bench-tested or flashed as
part of creating this project. Confirm installed firmware compatibility and
watchdog behavior with the motors disconnected before operation.

## Wiring

| Function | Classic ESP32 GPIO |
| --- | --- |
| CAN TX to transceiver TXD | 4 |
| CAN RX from transceiver RXD | 13 |
| Display SDA / SCL | 21 / 22 |
| Valve 1 open / closed limits | 32 / 33 |
| Valve 2 open / closed limits | 34 / 35 |
| Valve 3 open / closed limits | 36 (VP) / 39 (VN) |
| Valve 4 open / closed limits | 27 / 14 |
| Future SPI SCLK / MISO / MOSI | 18 / 19 / 23 |
| Future SPI CS / IRQ | 25 / 26 |

The SPI3 pinctrl/CS reservation is present but **disabled**; GPIO26 is only
reserved by convention/documentation, not configured as an active IRQ.
No GPIO16/17 availability assumptions are needed. Flash pins, UART0, and
strap pins are not used by these assignments.

Use a **3.3 V logic-compatible, 1 Mbit/s-capable CAN transceiver** in normal
mode, e.g. an appropriately wired SN65HVD230 or a VIO-equipped transceiver.
Never connect CAN-H/CAN-L directly to GPIO4/13 or expose ESP32 RX to 5 V.
Wire ground/reference and a twisted CAN-H/CAN-L pair. Fit 120 ohms across
H/L at each of the two physical ends only; expect about 60 ohms across the
unpowered bus. Verify controller connector pinouts rather than assuming
wire colors. Disconnect unused RC PWM inputs.

Every limit requires an **external 4.7-10 kohm pull-up to 3.3 V** at the ESP32.
Connect COM-NC to ground so a healthy, untouched contact reads low.
An actuated limit or broken/open wire reads high and blocks motion toward
that end. Motion away is allowed when the opposite circuit is healthy;
both open circuits block both directions. GPIO34-39 have no internal pull-ups.
An open wire cannot be distinguished from a real endpoint; shorts to
ground, welded contacts, and failed pull-ups are not detected.

The SH1106 remains at address **0x3c**, 128x64, SDA21/SCL22. It shows IP,
MQTT readiness, and four valve states with change/minute refresh. Each successful
redraw advances the text one character (8 pixels) to the right, returning to the
left before the longest row would be clipped. Rows stay at their fixed vertical
positions; no controller start-line commands are used. A missing display does
not disable motors or networking.

## Configure and build

1. Open `Z-Valve-CANBus.code-workspace` in VS Code.
2. Copy [local.conf.example](local.conf.example) to ignored `local.conf`.
   Set Wi-Fi/MQTT credentials and the controller model. If `local.conf`
   already exists, update it instead of overwriting it.
3. Confirm CAN IDs and opening direction in
   [boards/esp32_can.overlay](boards/esp32_can.overlay).
   `open-counterclockwise;` reverses one valve's positive opening demand.

The build requires Python, Zephyr **v4.5.0**, and the Zephyr SDK with the
Espressif ESP32 toolchain. The included `west.yml` defines the Zephyr
dependencies. From the project directory, create a project-local Python environment and
install West:

```powershell
py -3 -m venv .venv
.\.venv\Scripts\python.exe -m pip install west
```

For a new West workspace, run the following from the directory containing
`Z-Valve-CANBus`:

```powershell
.\Z-Valve-CANBus\.venv\Scripts\python.exe -m west init -l Z-Valve-CANBus
.\Z-Valve-CANBus\.venv\Scripts\python.exe -m west update
.\Z-Valve-CANBus\.venv\Scripts\python.exe -m west packages pip --install
```

If using an existing workspace, update its dependencies and install the
Zephyr Python requirements with `.\.venv\Scripts\python.exe -m west update`
and `.\.venv\Scripts\python.exe -m west packages pip --install`.
The workspace layout expected by VS Code has this project in
`Z-Valve-CANBus` and the Zephyr checkout in `zephyr` beside it. Set
`ZEPHYR_SDK_INSTALL_DIR` to the installed SDK directory and ensure CMake,
Ninja, and any required device-tree tools are on `PATH` before launching VS
Code. The build task uses this project's `.venv` and these workspace-relative
Zephyr settings; it does not rely on a virtual environment from elsewhere.
Run **Zephyr: Build** after setup. **Zephyr: Flash** asks for a port (default
COM24); verify it is the classic ESP32 before flashing. Flashing is not
automatic.

From a PowerShell terminal with that environment configured:

```powershell
.\.venv\Scripts\python.exe -m west build -p auto -b esp32_devkitc/esp32/procpu -d build .
```

`CONFIG_APP_MOTOR_SPEED_PERMILLE` is 1-1000, default 1000. Controller ramp,
inversion, follower, limits, and other persistent settings must be prepared
with manufacturer tools; this application does not factory-reset them.

## Runtime and fault handling

- Priority-2 motor supervision samples all limits and mailboxes every 1 ms.
  Network/display work runs at priorities 7/8.
- Initial neutral/disable frames and incoming frames from **all four IDs**
  are required before accepting motion. Early commands are discarded, not
  saved for surprise movement later. Discovery has a 2 s deadline.
- Output refresh becomes due every 10 ms. Changes/neutral have priority;
  CTRE enable is emitted only after updated outputs and only while motion
  is requested and supervision is healthy.
- CAN uses one asynchronous in-flight frame, no pre-encoded drive queue.
  An obsolete pending drive/enable is aborted and faults the bus.
- A transmit failure or 5 ms completion deadline, passive/bus-off condition,
  stale/missing controller traffic (500 ms), GPIO read failure, or supervisor
  gap over 40 ms latches **all four motors** off until reboot. CAN is stopped,
  pending transmission aborted, and refresh is not automatically restarted.
- The remote controller's watchdog must then stop drive. This is **not an
  immediate physical emergency stop**, nor a certified safety system.
  Test the actual controller firmware and use independent safety interlocks.
- Direction reversal waits at least 100 ms **after CAN neutral completion**,
  in addition to the valve state-machine pause. Travel timeout is 120 s.
- Losing Wi-Fi/MQTT does not itself stop already requested motion; limits,
  travel timeout, and CAN supervision remain active.

While discovering or faulted, the display/MQTT valve states are `error`.
CAN receive presence is not an application-level command acknowledgement,
output feedback, or authenticated identity. See the interface document.

## MQTT

Default root/client ID: **`heater-valves-canbus`**.

| Topic | Payload |
| --- | --- |
| `heater-valves-canbus/valve1` (through `valve4`) | exact lowercase `open`, `on`, `close`, `off` |
| `heater-valves-canbus/valve1/set` (through `valve4/set`) | same commands |
| `heater-valves-canbus/valve1/state` (through `valve4/state`) | retained `open`, `closed`, `opening`, `closing`, `unknown`, `error` |
| `heater-valves-canbus/availability` | retained network `online` / `offline` |

Subscription QoS1, status QoS0, keepalive 30 s. Availability reports the MQTT
connection, **not CAN readiness**. Missing network configuration logs an
error and disables networking.

## Tests

Use an available host C++ compiler (the firmware compiler is not a host compiler):

```powershell
cmake -S tests -B build-tests -G Ninja
cmake --build build-tests
ctest --test-dir build-tests --output-on-failure
```

Seven executables cover the retained valve/MQTT/display behavior and each
supported model's frame bytes, direction, neutral, current-demand refresh,
stale frame cancellation, enable ordering, acknowledged-neutral reversal
timing, half-speed scaling, and rollover/receive-timeout boundaries.

Track source, overlays, board configs, workspace settings, and documents in
Git. Ignore private `local.conf`, environments, west metadata, and generated
`build*` directories.
