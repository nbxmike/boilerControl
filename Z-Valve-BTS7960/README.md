# Z-Valve-BTS7960

Zephyr 4.5.0 firmware for four BTS7960/IBT-2 valve bridges on an
**ESP32-S3-DevKitC-1, ESP32-S3-WROOM-1-N16R8** (16 MB flash, PSRAM disabled).
This is the dedicated bridge variant split from [Z-Valve](../Z-Valve/README.md).
It has no RC PWM controller selection and cannot run on classic ESP32.
No private configuration, virtual environment, or generated firmware was copied.

## Wiring

Use GPIO numbers, not header positions.

| Valve | RPWM | LPWM | R_EN + L_EN | Open limit | Closed limit |
| --- | --- | --- | --- | --- | --- |
| 1 | 4 | 5 | 17 | 39 | 40 |
| 2 | 6 | 7 | 18 | 41 | 42 |
| 3 | 8 | 9 | 19 | 47 | 48 |
| 4 | 15 | 16 | 20 | 21 | 38 |

Limit switches are normally closed dry contacts to ground that open at the
limit; an open circuit is active-high. Provide individual external 4.7-10 kohm
pull-ups to 3.3 V on GPIO21 and GPIO38-42.
**GPIO47/48 are in the N16R8 module's 1.8 V domain**: use suitable level
translation or a correctly designed divider, never direct 3.3 V pull-ups.
GPIO38 is also connected to the DevKitC RGB LED.

SH1106 128x64 OLED: I2C address `0x3c`, SDA GPIO1, SCL GPIO2, 3.3 V
power/pull-ups. It shows IP, MQTT readiness, and four valve states, with a
one-character (6-pixel) shift to the right after each successful update,
wrapping to the left before the longest row would clip. Rows stay at fixed
vertical positions; no SH1106 start-line commands are used. The display uses
Z-MOSFETBoard's 5x7 font with 1-pixel character spacing, extended for valve labels.
A maximum-length IPv4 address occupies 89 pixels, allowing offsets
0, 6, 12, 18, 24, 30, and 36 pixels before wrapping to zero.
Refresh remains on state changes and once a minute. Display failure is logged
and does not stop valve supervision.

SPI2 pins are reserved for a future 10BASE-T1S interface using the
OPEN Alliance TC6 SPI-to-host interface: GPIO12 for SCLK, GPIO13 for MISO,
GPIO11 for MOSI, GPIO10 for the single active-low CS output (idle high),
and GPIO14 for the IRQ input. IRQ polarity is provisional and must be
confirmed for the selected peripheral. No SPI peripheral driver or IRQ
handler is installed.

GPIO19/20 are bridge enables, so native USB is unavailable: use USB-to-UART
on GPIO43/44.

Tie R_EN/L_EN together only within each bridge. Provide external pull-downs
on PWM and enable signals. Verify 3.3 V compatibility; use a suitable
noninverting buffer if required (5 V 74HC inputs are not guaranteed suitable).
Use a separate fused motor supply, common signal ground, transient suppression,
and independent hardwired interlocks/emergency isolation. Never power motors
from the DevKitC. A disconnected switch wire reads as a reached limit: it
stops or blocks movement toward that limit, but movement away is still allowed.
If both limit circuits are open, motion is stopped and blocked. A short to
ground can mask a reached limit.
This is **not a safety-rated controller**.

The bridge runs at 20 kHz and full duty by default. Stop clears both PWM legs
and disables the bridge (coast). Direction changes clear/disable the bridge
before applying the next output, with at least 100 ms stopped reversal time.
The motor thread samples limits every 1 ms (not a hard real-time guarantee).
Destination limits, conflicting switches, and a 120-second travel timeout
stop motion without automatic restart. Network loss does not stop an existing
movement before its limit or timeout. GPIO/PWM faults latch motion off until reboot.

## Configuration and build

Copy [local.conf.example](local.conf.example) to `local.conf` and fill in
Wi-Fi/MQTT details. Use a unique MQTT client ID and root per device; the
default is `heater-valves-bts7960`. Do not reuse Z-Valve's private file: this
project has no `CONFIG_APP_MOTOR_CONTROLLER` setting. Missing network settings
are logged and leave networking disabled with outputs stopped.

Open [Z-Valve-BTS7960.code-workspace](Z-Valve-BTS7960.code-workspace) and choose
the **Zephyr** VS Code profile; association is local to VS Code, not embedded
in the workspace. Nordic extensions are not required.

The configured layout uses sibling `..\zephyr` (v4.5.0), `..\modules`, and
the existing parent west workspace. Do not change its manifest just to build.
For an independent checkout, this app's [west.yml](west.yml) selects the same
Zephyr release and required modules. Use `west update` only in the intended
workspace when initially setting up dependencies.

On this machine the workspace reuses the already working Python environment
at `D:\SideQuests\MQTTs\ESP32\Z-Valve\.venv`, including its Scripts directory
on PATH. This shares build tools only; there are no includes or links to
Z-Valve's application sources or private settings. Package downloads were
unavailable during setup, so no additional Python packages were installed.

On another machine, create an app-local Python environment if needed, then
install west and Zephyr/Espressif build requirements:

```powershell
py -3.12 -m venv .venv
.\.venv\Scripts\python.exe -m pip install west
.\.venv\Scripts\python.exe -m pip install -r ..\zephyr\scripts\requirements.txt
.\.venv\Scripts\python.exe -m pip install -r ..\modules\hal\espressif\zephyr\requirements.txt
```

When changing environments, update VS Code's `python.defaultInterpreterPath`,
`cmake.configureArgs` (`WEST_PYTHON`), terminal activation, and the Scripts
paths in settings/tasks together, so esptool resolves consistently.

The SDK/compiler must be on D:, not a stale C: SDK:

```powershell
$env:ZEPHYR_BASE = (Resolve-Path ..\zephyr).Path
$env:ZEPHYR_TOOLCHAIN_VARIANT = "zephyr"
$env:ZEPHYR_SDK_INSTALL_DIR = "D:\Tools\zephyr-sdk-1.0.1"
$Python = (Resolve-Path ..\Z-Valve\.venv\Scripts\python.exe).Path
$env:PATH = "$(Split-Path $Python);$env:LOCALAPPDATA\Microsoft\WinGet\Packages\oss-winget.dtc_Microsoft.Winget.Source_8wekyb3d8bbwe\usr\bin;C:\Program Files\7-Zip;$env:PATH"
& $Python -m west build -p always -b esp32s3_devkitc/esp32s3/procpu -d build .
```

The SDK needs `gnu\xtensa-espressif_esp32s3_zephyr-elf`; CMake, Ninja, DTC
and 7-Zip must be installed. The default VS Code build task uses this same
board/SDK. Set `$Python` to your own environment's interpreter if not using
this machine's shared environment. Firmware is `build\zephyr\zephyr.bin`.

Before flashing, isolate motor power and verify the port is really an S3
with 16 MB flash. Substitute the actual COM port; do not assume COM24.

```powershell
& $Python -m esptool --port COM3 flash-id
& $Python -m west flash -d build --esp-device COM3
```

Console: 115200 baud. Commission disconnected from the mechanism: verify boot
disable levels, motor direction, each limit, conflict, reversal delay, timeout,
and network recovery before applying motor power. The build alone cannot
verify wiring or physical behavior.

## MQTT contract

With the default root `heater-valves-bts7960`:

| Topic suffix | Payload |
| --- | --- |
| `/valve1` through `/valve4`, optionally `/set` | Exact lowercase `open`, `on`, `close`, `off` |
| `/valve1/state` through `/valve4/state` | `open`, `closed`, `opening`, `closing`, `unknown`, `error` |
| `/availability` | `online`, `offline` (last will) |

Status/availability are retained; status is republished on change/reconnect
and one valve every minute round-robin. Both limits active reports error;
physical limits take priority over motion. Commands use QoS 1 subscriptions;
status uses QoS 0. Keepalive is 30 seconds. **Never retain commands**: replay
on reconnect can move a valve. MQTT uses plain TCP, not TLS; isolate the network
and configure broker ACLs appropriately.

## Tests

Host-side motion/limit, reversal, timeout, rollover, MQTT parsing, display
formatting and bridge-output tests require CMake, Ninja and a C++17 compiler:

```powershell
cmake -S tests -B build-tests -G Ninja
cmake --build build-tests
ctest --test-dir build-tests --output-on-failure
```
