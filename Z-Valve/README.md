# Z-Valve: classic ESP32 RC PWM valve controller

Zephyr **4.5.0** firmware for four matching RC PWM valve controllers on a
**classic ESP32-D0WD-V3, 4 MB flash**, using the 30-pin DevKitC-style platform.
The Zephyr board is `esp32_devkitc/esp32/procpu`. VICTOR_888 is the default.

The ESP32-S3/BTS7960 application has moved to
[Z-Valve-BTS7960](../Z-Valve-BTS7960/README.md); it is no longer supported
by this application. The separate [Z-2WireCCTLights](../Z-2WireCCTLights/README.md)
application controls one warm/cool CCT light fixture on classic ESP32.
These are independent application sources, not runtime-selected variants.

## Wiring: 30-pin classic ESP32

Follow **GPIO numbers**, not header positions: 30-pin boards are not
header-compatible with every Espressif DevKitC variant.

| Valve | RC PWM signal | Open limit | Closed limit |
| --- | --- | --- | --- |
| 1 | 18 | 32 | 33 |
| 2 | 19 | 34 | 35 |
| 3 | 25 | 36 (VP) | 39 (VN) |
| 4 | 26 | 27 | 14 |

Use individual **external 4.7-10 kohm pull-ups to 3.3 V**, located at the
ESP32 inputs, on all eight limit circuits. Wire each switch's **COM and NC
(normally closed)** contacts between its input and GND: the contact must
open when the corresponding end stop is reached. GPIO34-39 are input-only
and have no internal pull-ups. Never apply 5 V to an ESP32 input.

| Limit circuit | Input level | Effect |
| --- | --- | --- |
| Healthy, switch not touched (NC contact closed) | Low | That direction is permitted |
| Limit touched, switch disconnected, or wire broken | High | That direction is blocked; active/pending motion toward it stops |
| Both circuits open | Both high | Both directions blocked; status `error` |

Motion away from one asserted limit remains permitted if the other limit
circuit is healthy. This change **requires NC wiring**, not the previous
normally-open wiring. Without the external pull-ups, open inputs can float
and broken-wire blocking is not reliable. A short to ground, welded contact,
or failed pull-up is not detected; independent hardwired interlocks remain
necessary. The firmware cannot distinguish a reached limit from a broken wire.

Add `open-counterclockwise;` to a valve node in
[boards/esp32_frc_pwm.overlay](boards/esp32_frc_pwm.overlay) to reverse that
valve's opening direction without changing MQTT or limit semantics.

SH1106 128x64 OLED: address `0x3c`, **SDA GPIO21, SCL GPIO22**, with 3.3 V
power and pull-ups to 3.3 V. It displays the IPv4 address (or `Down`), MQTT
readiness and four valve states in a 5x7 font with one-pixel character spacing.
It refreshes on changes and every minute; each successful refresh advances
all rows one character (six pixels) to the right, wrapping to the left before
the longest row would be clipped, as in Z-MOSFETBoard. No controller start-line
commands or Zephyr framebuffer changes are needed.
Display initialization failure is logged and disables only the
display thread, not valve supervision or networking.

SPI2/SPI3 and Bluetooth are disabled. The former future-SPI reservation is
not used. GPIO6-11 (flash), GPIO16/17 (potential PSRAM), boot-strapping pins
and UART0 GPIO1/3 are not assigned to valves or the display. Console/flashing
use the board's USB-to-UART bridge at **115200 baud** for the console.

### Electrical precautions

- Check controller input thresholds; use a suitable noninverting TTL-input
  3.3-to-5 V buffer if needed. A bare 5 V 74HC244 is not guaranteed suitable.
- Use a separate fused motor supply, common signal ground, appropriate wiring,
  decoupling and transient suppression. Never power motors from the DevKitC.
- RC PWM stop is continuous neutral, not electrical isolation. Verify controller
  calibration and signal-loss behavior with the mechanism disconnected.
- Provide independent hardwired interlocks/emergency isolation and suitable
  external signal pull-downs for reset/flashing. This is **not a safety-rated
  controller**.

See also the Arduino application's detailed
[motor wiring precautions](../ValveController/README.md#pin-selection-and-wiring).

## Controller selection and behavior

Select one controller for all four valves in the Git-ignored `local.conf`:

```properties
CONFIG_APP_MOTOR_CONTROLLER="VICTOR_888"
```

| Value | Controller | Reverse / neutral / forward (us) | Nominal frame |
| --- | --- | --- | --- |
| `VICTOR_SPX` | Victor SPX | 997 / 1500 / 2004 | 5050 us |
| `TALON_SRX` | Talon SRX | 997 / 1500 / 2004 | 5050 us |
| `JAGUAR_GREY` | Jaguar Grey | 697 / 1507 / 2310 | 5050 us |
| `VICTOR_888` | Victor 888 (default) | 1026 / 1507 / 2027 | 10100 us |
| `VICTOR_884` | Victor 884; verify calibration | 1026 / 1507 / 2027 | 10100 us |

The LEDC driver uses integer-Hz frames (198 or 99 Hz), and pulse widths use
that same frame. Divider quantization still requires oscilloscope verification.
Optional compile definitions `FRC_PWM_PERIOD_US`, `FRC_PWM_REVERSE_US`,
`FRC_PWM_NEUTRAL_US`, `FRC_PWM_FORWARD_US` and `FRC_PWM_SPEED_PERMILLE` remain
available. For example, append
`'-DEXTRA_CPPFLAGS=-DFRC_PWM_SPEED_PERMILLE=500 -DFRC_PWM_PERIOD_US=20000'`
to a fresh build's CMake arguments to halve pulse excursion at 50 Hz.

Preserved behavior:

- Independent valves, exact lowercase `open`/`on` and `close`/`off` commands.
- An open destination-limit circuit (switch reached or wire broken) or both
  circuits open cancels active and pending movement; an asserted departure
  limit still permits moving away when the destination circuit is healthy.
- At least **100 ms neutral** during reversal and a **120,000 ms travel
  timeout**. Repeated same-direction commands do not extend the travel timer.
- No automatic restart after a limit, conflict, timeout or reboot.
- A priority-2 thread samples limits every 1 ms; this is not a hard real-time
  guarantee. Networking runs at priority 7 and display work at priority 8.
- Network loss does not stop existing motion before its limit or timeout.
  Atomic latest-command mailboxes keep motor supervision independent.
- GPIO/PWM faults are logged and latch affected motion off until reboot.
  Hardware failures cannot be guaranteed to stop by software.
- Missing/invalid network settings are logged and disable networking while
  the motor supervisor remains active with stopped outputs.

## Build on this Windows machine

Use **PowerShell 7**. Run commands from this application's directory, one
block at a time, in the same terminal. Do not copy Markdown fences or prompts.

Open [Z-Valve.code-workspace](Z-Valve.code-workspace) with VS Code's **Zephyr**
profile. Profile associations are local to each VS Code installation.
Nordic/nRF Connect is not needed for ESP32; disable it for this workspace
if it reports unrelated toolchain/extension conflicts. Keep CMake Tools and
Devicetree enabled.

The configured repository-local layout is:

| Component | Location |
| --- | --- |
| Application | `Z-Valve` |
| Python environment | `Z-Valve\.venv` |
| west workspace metadata | Parent `.west` |
| Zephyr source | `..\zephyr`, v4.5.0 |
| HAL and crypto modules | `..\modules` |
| SDK | `D:\Tools\zephyr-sdk-1.0.1` |
| Output | `build\zephyr\zephyr.bin` |

The required compiler is **`gnu\xtensa-espressif_esp32_zephyr-elf`**, not a
compiler for a different ESP chip. IntelliSense and build settings select
the D-drive SDK explicitly. Install CMake, Ninja, DTC (at least 1.4.6) and
7-Zip, and ensure the commands work before building.

Copy [local.conf.example](local.conf.example) to `local.conf` if it does not
already exist. Fill in Wi-Fi and MQTT details, retaining a unique client ID
and topic root per device. Do not overwrite an existing private file or
commit it to Git.

The existing environment and modules need no reinstall when reopening.
If the app-local Python environment is missing:

```powershell
py -3.12 -m venv .venv
.\.venv\Scripts\python.exe -m pip install west
.\.venv\Scripts\python.exe -m pip install -r ..\zephyr\scripts\requirements.txt
```

Then set the build environment:

```powershell
$ErrorActionPreference = "Stop"
$env:ZEPHYR_BASE = (Resolve-Path ..\zephyr).Path
$env:ZEPHYR_TOOLCHAIN_VARIANT = "zephyr"
$env:ZEPHYR_SDK_INSTALL_DIR = "D:\Tools\zephyr-sdk-1.0.1"
$env:PATH = "$PWD\.venv\Scripts;$env:LOCALAPPDATA\Microsoft\WinGet\Packages\oss-winget.dtc_Microsoft.Winget.Source_8wekyb3d8bbwe\usr\bin;C:\Program Files\7-Zip;$env:PATH"
.\.venv\Scripts\python.exe -m west topdir
.\.venv\Scripts\python.exe -m west build -p always -b esp32_devkitc/esp32/procpu -d build .
```

`west topdir` must be the intended parent workspace. Do not reinitialize or
change its manifest simply to switch applications. The **Zephyr: Build** task
uses the same board/environment. Use pristine `-p always` after changing the
controller or output overrides. Regular application changes can use
`python -m west build -d build`.

The overlay selects the pin map, and [boards/esp32.conf](boards/esp32.conf)
selects the matching **4 MB** image/flasher configuration. Check actual
selection rather than trusting a successful build:

```powershell
Select-String -Path build\CMakeCache.txt -Pattern "^(BOARD|CMAKE_C_COMPILER|ZEPHYR_SDK_INSTALL_DIR):"
Select-String -Path build\zephyr\.config -Pattern "^CONFIG_APP_MOTOR_CONTROLLER=|^CONFIG_ESPTOOLPY_FLASHSIZE="
.\.venv\Scripts\python.exe -m esptool --chip esp32 image-info build\zephyr\zephyr.bin
```

### Flash and commission

Isolate motor power first. **Verify the chip family, flash size and COM port**:
a successful write alone does not establish image compatibility.

```powershell
.\.venv\Scripts\python.exe -m esptool --port COM24 flash-id
.\.venv\Scripts\python.exe -m west flash -d build --esp-device COM24
```

COM24 was the confirmed classic ESP32 target on this machine; substitute its
current port if it changes. Check the 115200-baud startup log for
`motor controller Victor 888` (or your selected model), and address errors
before connecting mechanisms. With pull-ups installed and switches unwired,
both directions must remain blocked. Check that opening either NC circuit
stops and blocks motion toward that limit, including during a pending
reversal, while the other direction remains available if its circuit is healthy.

### New or external Zephyr workspace

For a fresh, separate checkout, [west.yml](west.yml) pins Zephyr v4.5.0 and
the required `hal_espressif`, `mbedtls` and `tf-psa-crypto` modules. Initialize
and update only the intended workspace, then install its Python requirements
and SDK toolchain. Do not copy virtual environments or CMake caches between
machines.

If using an existing external workspace instead of this repository's layout,
run west **from that external root**, using its Python and Zephyr tree.
Pass absolute application and build paths to avoid selecting a different
parent `.west` unintentionally. Adjust VS Code paths consistently. Never
reinitialize a working workspace just to add this application.

## MQTT contract

The default root and client ID are `heater-valves`:

| Topic | Payload |
| --- | --- |
| `heater-valves/valve1` ... `/valve4` | `open`, `on`, `close`, `off` |
| `heater-valves/valve1/set` ... `/valve4/set` | Same commands |
| `heater-valves/valve1/state` ... `/valve4/state` | `open`, `closed`, `opening`, `closing`, `unknown`, `error` |
| `heater-valves/availability` | `online`, `offline` (last will) |

Both limit circuits open reports error; otherwise asserted limits take
precedence over motion. One open circuit reports the corresponding `open` or
`closed` endpoint, whether caused by the switch or a broken wire: this is not
proof of physical position. With both circuits healthy,
stopped/reversing/timed-out reports unknown.
Uppercase, whitespace, embedded NULs, wrong valve numbers and unrelated
topics do not move a motor.

Status/availability are retained, with status on change, reconnect and one
valve every minute round-robin. Commands use QoS 1 subscriptions and status
uses QoS 0. Keepalive is 30 seconds; retries are at least five seconds apart.
**Never retain commands**: retained replays are accepted, logged and can move
a valve on reconnect. Clear retained commands before commissioning.

MQTT is plain TCP without TLS or credential encryption; use a trusted,
isolated network and broker ACLs. Availability is subject to broker
keepalive/will delay, not an instantaneous health guarantee.

## Verification

Host tests require CMake, Ninja and a C++17 compiler, not Zephyr:

```powershell
cmake -S tests -B build-tests -G Ninja
cmake --build build-tests
ctest --test-dir build-tests --output-on-failure
```

Tests cover all five RC models plus half-speed RC output, motion/limit
behavior, reversal/timeout boundaries, time rollover, independent valves,
exact MQTT commands/topics and display formatting.

Build/tests do not verify physical pins, motor direction, Wi-Fi association
or a live MQTT broker. With mechanisms disconnected, check neutral at boot,
each limit, conflict, reversal delay, timeout, network-loss supervision,
reconnect status and last will before applying motor power.
