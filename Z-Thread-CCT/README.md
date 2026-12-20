# Z-Thread-CCT — CCT LED Strip Controller

This project is a multithreaded derivative of Z-MOSFETBoard. Its default MQTT
topic root and MQTT client ID are `ZThreadedCCT` for isolated testing. Discovery
also uses a distinct device identity, allowing this controller and the older
`CCTLedStrip` controller to connect to the same broker simultaneously.

This project is Zephyr 4.5.0 C firmware for an ESP32-WROOM-32E (4 MB flash)
MOSFET switch board. It controls two low-side MOSFET outputs as warm- and
cool-white channels, combines them with PWM for tunable-white lighting, and
connects to Wi-Fi and an MQTT broker for control and reporting.
An optional local SH1106 OLED reports network, MQTT, and lighting status.
A built-in [web interface](#web-interface) provides live status, text-based light
controls, and a persistent MQTT topic setting from a browser on the trusted LAN.

The firmware originated within a collection of ESP32 projects and adopted the
native MQTT command structure of the virtual light in
[kitchenSpecter.py](Sample/kitchenSpecter.py). It is maintained as a standalone
application; the sample is a historical reference, not a build dependency.
The default topic root is `ZThreadedCCT`; the firmware also implements the Tasmota
command/state subset used by the kitchen automations. A previously saved topic
root takes precedence over this default.

The generic build target is `esp32_devkitc/esp32/procpu` (ESP32, not ESP32-S2 / ESP32-S3 / ESP32-C3 / etc).  Commercially available hardware is readily available at the time of this writing from source such as aliexpress and e-bay.  It is generically often called the "ESP32 MOSFET X4 board"

![ESP32 MOSFET X4 board, front view](Hardware/JESSINIE_ESP32_MOS_X4_Front.png)

The COTS hardware utilizes NCE60H10K N-channel enhancement MOSFETs in TO-252 / DPAK packages.  These are 60V / 100 A MOSFETs with a RDSon of 4.5 mΩ if the drive is VGS = 10 V; however, the commercial assembly only supplies a VGS = 5V so the RDSon will be significantly higher and thus the current must be substantialy derated to perhaps 5A continous.

At startup both active MOSFET outputs are first made inactive for initialization.
If `Strip_hardwareInit` fails, the firmware logs the error, waits one second,
and requests a cold reboot. A persistent failure will repeat this cycle.
If no Wi-Fi interface is found, startup logs the error and requests a cold reboot
after one second.
After initialization and configuration validation, the strip turns ON at
brightness 50 out of 254 (approximately 20%) and 500 mireds (fully warm),
before connecting to Wi-Fi or MQTT. The firmware then associates with a 2.4 GHz
Wi-Fi network, obtains an IPv4 address through DHCP,
resolves and connects to the configured MQTT broker, and subscribes to the
command topics below. Accepted brightness and mired commands update the two
LEDC PWM channels. Light settings live in RAM only; every reboot uses the same
startup settings rather than restoring the previous state. The MQTT topic root
is stored separately in flash and survives reboot.
If topic initialization fails, MQTT remains disconnected and initialization is
retried every five seconds. The web interface remains available; saving a
replacement topic requires usable flash storage.

## Pin assignment and wiring status

The MOSFET and onboard-LED GPIO assignments are editable `#define`s in
[board_pins.h](include/board_pins.h), shared by C code and [app.overlay](app.overlay).
I2C0 uses the board's default pinctrl mapping for GPIO21/22.

| X4 output | Purpose | ESP32 GPIO | LEDC channel |
| --- | --- | --- | --- |
| 1 | Warm white | 16 | 0 |
| 2 | Cool white | 17 | 1 |
| 3 | Unused, held inactive | 25 | — |
| 4 | Unused, held inactive | 26 | — |

This follows the normative [MOSFET board pinout](Hardware/esp32_mosfet_board_pinout.md):
MOSFET 1 uses GPIO16 and MOSFET 2 uses GPIO17. On X4 boards, MOSFETs 3 and 4
use GPIO25 and GPIO26 and are held inactive by this two-output application.
The onboard D4 status LED is configured on GPIO23 for this board revision.

The MOS module manual describes N-channel switches, so the provisional strip
wiring is common positive to the strip supply, warm negative to output 1 drain,
cool negative to output 2 drain, and a common supply/board ground. **Connector
polarity, gate routing, gate polarity, load voltage/current, grounding, and
switching performance remain to be measured/confirmed.** Do not connect an LED
load or power the strip until these are established.

Default PWM is active high at 1 kHz. Change `STRIP_PWM_PERIOD_NS` for frequency,
`STRIP_PWM_FLAGS` for active-low gates, and `STRIP_UNUSED_FLAGS` for inactive
polarity on unused outputs. Low-speed LEDC channel macros must remain distinct
and within 0..7. Warm, cool, and the status LED share a timer and period.

All outputs are initialized inactive before applying the startup state. A power-off command
retains brightness/temperature but sets both duties to zero. Linear mired
blending uses 153 mireds as fully cool and 500 as fully warm; the **sum** of
warm/cool duties equals brightness/254 (apart from integer quantization).
This is electrical blending, not calibrated photometric/black-body CCT.
Use external gate pulldowns or appropriate board circuitry to keep the load
off before firmware initialization, during reset, and during flashing.
The onboard LED flashes at 2 Hz until a valid IPv4 address is available, then
at 1 Hz; losing the address returns it to the faster rate. Its on brightness
uses 1% PWM duty; adjust `STRIP_STATUS_LED_DUTY_PERCENT` or
`STRIP_STATUS_LED_PWM_FLAGS` in [board_pins.h](include/board_pins.h) if needed.

### ESP32 resources used

| Resource | Assignment | Purpose |
| --- | --- | --- |
| MOSFET 1 / warm channel | GPIO16, LEDC channel 0 | Active-high 1 kHz PWM |
| MOSFET 2 / cool channel | GPIO17, LEDC channel 1 | Active-high 1 kHz PWM |
| MOSFET 3 and 4 (X4 boards) | GPIO25 and GPIO26 | Configured inactive; not used by this application |
| Onboard D4 LED | GPIO23, LEDC channel 2 | Network status blink at 1% on duty |
| OLED bus | I2C0, SDA GPIO21, SCL GPIO22 | SH1106 128x64 display |
| Wi-Fi | ESP32 2.4 GHz station | Association and DHCPv4 |
| MQTT transport | IPv4 TCP socket | Broker connection, subscriptions, publications, keepalive |
| Web interface | HTTP/1.1, TCP port 80 | Browser status, light controls, and MQTT topic configuration |
| Topic storage | NVS in `storage_partition` | Persistent MQTT topic root |
| SNTP | Configured server name | UTC timestamps in published state |
| UART0 / boot | GPIO1 TX, GPIO3 RX, GPIO0 boot strap | Serial programming and diagnostics, depending on board wiring |

The firmware uses one LEDC timer and three distinct low-speed LEDC channels for
the MOSFET outputs and status LED. The SH1106 framebuffer occupies 1024 bytes
of RAM. GPIO21 and GPIO22 are not used by the MOSFET or status-LED assignments.
The main stack is 2 KiB. Light, network, OLED, web-status and SNTP worker stacks
are 4 KiB each; MQTT and the Zephyr HTTP server use 8 KiB each. The system
workqueue uses 4 KiB and the heap pool is 64 KiB. Thread names, stack metadata and
stack initialization are enabled for on-board stack-usage inspection; these are
initial allocations, not measured high-water marks. Network packet buffers are
statically sized in [prj.conf](prj.conf).
Both network contexts and shared TCP/UDP connection registrations are limited
to eight, allowing HTTP clients alongside MQTT, DHCP, DNS and NTP. Network
logging is enabled so HTTP failures and connection-pool exhaustion are visible
on the serial console.

Wi-Fi association and DHCP are managed by the application, with the driver's
automatic DHCP and reconnect paths disabled. Retries check the driver's state
instead of issuing duplicate association requests while a connection is pending.
The one-second Wi-Fi check does not submit another connect request while the
driver is scanning, associating or authenticating. An associated device waiting
for DHCP also keeps its current connection attempt; a new association request
is submitted only when the driver reports disconnected or inactive.
If association or DHCP leaves the device without a usable IPv4 address for
15 seconds, it requests a Wi-Fi disconnect and resumes checking/retrying every
second. Failed MQTT sessions are retried after one second, and the MQTT keepalive
is ten seconds. These retry delays start after the preceding attempt returns;
DNS/TCP operations and the ten-second MQTT handshake/ping timeout can add delay.
OLED, topic initialization and web-startup retries remain five seconds.
A broker outage alone does not reset a healthy Wi-Fi link
or change the light settings. Wi-Fi debug logs include the driver's disconnect
reason; MQTT logs distinguish TCP/CONNECT failures from CONNACK failures.

## Thread ownership

| Thread | Priority (lower is higher) | Ownership |
| --- | --- | --- |
| Light/PWM | 5 | Accepted light target, command parsing/application, fades and all runtime LEDC writes, including the status LED |
| Network | 7 | Wi-Fi association/recovery, DHCP start/stop and IP/mask/router snapshots |
| MQTT | 8 | DNS/broker connections, the MQTT client and buffers, subscriptions, retained state and manual-flag deadlines |
| OLED | 9 | I2C SH1106 initialization/retries and framebuffer rendering |
| Web status | 8 | HTTP startup/retries and periodic network/MQTT/time status assembly |
| Time | 8 | SNTP queries and the protected UTC anchor |

Zephyr's existing HTTP server thread runs HTTP callbacks; the web-status worker
does not duplicate socket handling. Main initializes inactive outputs, validates
configuration, applies the startup target and starts workers, then returns.

Web and MQTT commands share a four-entry FIFO. The light worker parses MQTT
input against the latest accepted target, preventing partial commands from
overwriting another interface's changes. MQTT copies the input and waits at most
five seconds for validation and initial PWM setup, not for a fade to finish,
before publishing and acknowledging QoS 1. A full queue
returns HTTP 503 for web requests; MQTT logs the failure and closes the session
without acknowledging the unapplied command.

On a light-command timeout, MQTT logs the error, ends the session without a
QoS 1 acknowledgment, and returns to its normal reconnect loop. Requests and
replies contain copied data and matching IDs, not pointers to the waiting
caller's stack; late replies cannot satisfy a newer request. A command still
queued when its deadline expires is rejected without changing PWM. A hardware
operation already in progress cannot be cancelled safely and may finish after
the timeout, so its outcome is uncertain until later status is available.
A permanently stuck PWM worker is not restarted by this timeout.

An initial PWM driver rejection is logged and returned to MQTT; it does not
commit a new accepted target or leave MQTT waiting for a reply. Later failures
during a fade are logged by the hardware module, which stops the fade and tries
the final target once; they cannot retroactively change the setup reply.

Web completion means the light command was applied, independently of broker
availability. MQTT publishes accepted-target snapshots and coalesces pending
web updates while retaining each field's latest manual-change deadline. Reconnect
publishes current state and resets manual flags. Offline edits never accumulate
an unbounded publication queue.

Status is exchanged through short mutex-protected copies; no network or display
I/O runs under those locks. Wi-Fi callbacks record association changes and
invalidate stale network readiness; DHCP runs only in the network worker. The
light worker advances fades after each command and at approximately 20 ms
intervals when idle. OLED status is checked every 100 ms, retaining the existing
15-second unchanged-status refresh and five-second initialization retry.
Network and web-status workers iterate every 50 ms; scheduling and driver
latency still require physical-board validation.

## Source map

- [src/main.c](src/main.c): Wi-Fi association and DHCP, MQTT connection and
  topic handling, SNTP time synchronization, OLED and web-status workers.
- [src/strip_light.c](src/strip_light.c): shared command FIFO, accepted-state
  snapshots, light/PWM worker and status LED scheduling.
- [src/strip_control.c](src/strip_control.c): command parsing, validation,
  CCT state updates, and warm/cool duty-cycle calculation.
- [src/strip_hardware.c](src/strip_hardware.c): LEDC PWM initialization and
  safe application of output states.
- [src/strip_web.c](src/strip_web.c): trusted-LAN web status and light controls.
- [src/topic_storage.c](src/topic_storage.c): flash-backed MQTT topic root.
- [src/status_display.c](src/status_display.c): SH1106 framebuffer and status
  text rendering.
- [app.overlay](app.overlay), [prj.conf](prj.conf), and
  [Kconfig](Kconfig): board device-tree wiring and Zephyr configuration.

## SH1106 OLED status display

Connect a 128x64 SH1106 I2C module to 3V3/GND, SDA on GPIO21, and SCL on GPIO22.
The firmware enables the board's I2C0 controller and configures the display at
address `0x3C`; change `reg` in [app.overlay](app.overlay) to `0x3D` if the
module's address-select pin is strapped for that address.

The four display rows show the IPv4 address (or `down` until a preferred IPv4
address is assigned), MQTT status, power and brightness, and mired temperature.
MQTT is shown as Up only after the broker connection and command subscriptions
and initial application setup are ready. The display is redrawn on state changes
and at least once every 15 seconds; each redraw shifts the text right by one
character, returning to the left before the longest line would be clipped.
The OLED is optional at runtime: if initialization or a display update fails,
the firmware logs the problem and continues operating while retrying display
initialization no more often than every five seconds. A successful retry redraws
the current status. An already-initialized OLED driver is not reset, so a
power-cycled display may still need a device restart.

## Web interface

After the device obtains an IP address (shown on the OLED), open
`http://<device-ip>/` on the same network, for example
[http://172.24.40.36/](http://172.24.40.36/) for the current installation.
Use **HTTP, not HTTPS**; the server listens on TCP port 80 and requires no
login. DHCP can change the address, so check the OLED if the saved URL stops
working.

**_Nanny Browsers_** Many modern browser will automatically promote unsafe http
to safe https;  if connections fail check your browser is not _protecting_ you
from the mean, mean world.  Change browser setting or broswer program as 
needed.

The simple black-and-white page uses text inputs, not sliders, and refreshes
status every two seconds. It shows the IP address,
netmask and router; resolved broker IP, port, MQTT connection and topic;
light settings; UTC time; and the last NTP query result. Before the first
query, NTP is shown as `Not queried`; subsequent results are `Reply` or
`No reply`. UTC is unavailable until synchronization; no local time zone is
configured. Failed time queries are retried after ten seconds, while successful
synchronization is refreshed hourly. A later failed query does not discard an
already synchronized clock.

Enter ON or OFF, brightness 1-254 and temperature 153-500 mireds, then select
**Apply**. Brightness uses the native MQTT scale, not a percentage; 153 mireds
is fully cool and 500 is fully warm. The response confirms completion or reports
an error. Controls can be
used while MQTT is offline, but retained broker state may remain stale until
reconnection. Wi-Fi/MQTT outages and reconnection do not change the light settings.

The page warns when the topic is not 1-40 ASCII letters, digits, underscores
or hyphens, but allows it to be saved. An invalid saved topic prevents MQTT
from connecting until corrected. The stored value is limited to 40 UTF-8 bytes.
Selecting **Save and restart** writes the root to flash and restarts the device;
it persists across power loss. Startup light settings remain ON, 50/254, 500 mireds. The default
root is `ZThreadedCCT`. An existing NVS topic is preserved across firmware updates;
use **Save and restart** to select `ZThreadedCCT` on a previously configured board.
Changing it affects all command, state, manual
flag and discovery topics: existing Python automations and other clients must
be updated. Retained messages under the previous root are not removed
automatically; remove obsolete discovery and state messages explicitly if
needed. Avoid using a root already assigned to another device.

**Security:** HTTP has no login or encryption and is intended only for a
trusted, isolated LAN. Anyone with network access can control the light and
change its topic. Do not expose port 80 to the internet. A custom request
header helps prevent ordinary cross-origin browser form submissions, but is
not authentication.

## MQTT contract

Topics use the configurable root `ZThreadedCCT` by default and are
case-sensitive. The examples below use this default root.
The old `KitchenLedStrip` topics are no longer subscribed or published.
When upgrading an existing installation, remove its obsolete retained
`homeassistant/light/KitchenLedStrip/light/config` discovery message and update
any other clients still using the old root. Do not run another device (including
the previous Tasmota firmware) on the same MQTT root.

### Alexa voice-system color-temperature exception

As a concession to the Alexa voice system, whose presets do not reach the
physical mired endpoints, incoming MQTT temperature commands use these special
cases:

| Received temperature (mireds, inclusive) | Accepted target |
| --- | --- |
| 205-207 (`206 +/-1`) | 153 mireds, fully cool |
| 417-419 (`418 +/-1`) | 500 mireds, fully warm |

This applies to native `colorTemp`/`colorTempWithOnOff`, Tasmota `Backlog0`
`CT`, and JSON `color_temp` or nested `color.temp` commands, regardless of the
sender or configured topic root. Mapping occurs after normal input validation
and integer conversion; all other temperatures retain their existing behavior.
This is endpoint snapping, not a rescaling of the intervening range.

The accepted target drives the output (with any requested fade) and is reported
by MQTT state, the OLED and the web interface. Power, brightness and fade
semantics are unchanged. Commands that do not supply a temperature and STATE
queries do not remap an existing setting. Direct web-interface temperature
inputs remain literal and do not use this MQTT-only exception.

### Kitchen automation compatibility

The Python scripts in `D:\SideQuests\MQTTs\Automations` use `KitchenCombinedStrip`.
The equivalent testing topics for this application's new default are:

| Subscribe | Payload / behavior |
| --- | --- |
| `cmnd/ZThreadedCCT/Backlog0` | Semicolon-separated `Power ON/OFF`, `Dimmer 0..100`, `CT 153..500`, with optional `Fade2 0/1` and `Speed2 1..40` prefixes |
| `cmnd/ZThreadedCCT/STATE` | Empty payload; replies with state without changing the light or manual flags |

`Dimmer` uses percentages, converted to the native 1..254 scale with rounding.
Nonzero `Dimmer` and `CT` turn the light ON; `Dimmer 0` turns it OFF without
discarding stored brightness. `Fade2`/`Speed2` apply to the next light command
only, with Speed2 measured in 0.5-second steps. Without prefixes changes are
immediate. Backlog command words are case-insensitive.

For example, the vacancy dimming scene is:

```text
Fade2 1; Speed2 6; Dimmer 15; Fade2 1; Speed2 6; CT 500
```

Each backlog is validated atomically and applied as a single combined target;
the last light command's fade duration controls the transition. Invalid or
unsupported entries reject the whole backlog and are logged. This is the subset
required by the automations, not a full Tasmota command interpreter.
Fades interpolate both PWM channels without blocking MQTT, manual-flag timers,
or the display; a new command starts from the last applied PWM frame.
Network loss does not cancel fades; they continue to the accepted target while
offline. Network connection attempts and OLED rendering run in other threads
and no longer share the fade-update loop.
If a fade update fails, the firmware logs the error, stops the fade, and tries
the final target once. If that also fails, it leaves the channels at their last
successful settings; a partial update can leave the channels at different
stages of the transition. Later commands can try again. Reported light settings
remain the accepted target and can differ from the actual output.

At startup/reconnect, after each accepted command, and on a STATE request,
the firmware publishes retained snapshots to both
`stat/ZThreadedCCT/RESULT` and `tele/ZThreadedCCT/STATE`:

```json
{"POWER":"ON","Dimmer":15,"CT":500}
```

Snapshots report the accepted target, not intermediate fade frames, so automated
changes are not mistaken for manual brightness changes. Both
`Actions/kitchen_dimming.py` and `Actions/kitchen_early_morning_on.py` consume
these replies and request STATE on connect. `Actions/default_color_temp.py`
and `Routers/kitchen_spectre_router.py` send compatible Backlog0 commands.
These scripts require updated topic configuration to use `ZThreadedCCT`.
For parallel testing, keep separate topic roots and have your automation or
external forwarding publish the same command payload to both roots, for example
`cmnd/KitchenCombinedStrip/Backlog0` and `cmnd/ZThreadedCCT/Backlog0`.
Both controllers then operate their own strips and publish state independently.
The firmware does not implement topic forwarding. Alternatively, selecting the
same root on both controllers intentionally makes both consume the same commands,
but also mixes their retained state, manual flags and discovery publications.

### Native commands and Home Assistant

| Subscribe | Payload / behavior |
| --- | --- |
| `cmnd/ZThreadedCCT/POWER` | ON/OFF; also TRUE/FALSE, YES/NO, 1/0 (case-insensitive) |
| `cmnd/ZThreadedCCT/SET` | Same as POWER; not a JSON topic |
| `cmnd/ZThreadedCCT/brightness` | Numeric text, truncated and clamped to 1..254; does not change power |
| `cmnd/ZThreadedCCT/brightnessWithOnOff` | Same, also turns on after validation |
| `cmnd/ZThreadedCCT/colorTemp` | Numeric mired text, truncated and clamped to 153..500; does not change power |
| `cmnd/ZThreadedCCT/colorTempWithOnOff` | Same, also turns on after validation |
| `lights/ZThreadedCCT/set` | JSON `state`, `brightness`, `color_temp`, or nested `color.temp` |

JSON example: `{"state":"ON","brightness":127,"color_temp":300}`.
Numeric strings/decimals are accepted. Top-level `color_temp` takes precedence
over nested `color.temp`. A JSON brightness/temperature command without `state`
does not implicitly turn on. Unknown fields are ignored; a command with no
supported fields is rejected and logged.

Accepted commands and state requests publish these retained QoS 0 states
(pending web updates may be coalesced to the latest accepted target):

- `stat/ZThreadedCCT/POWER`: `ON` or `OFF`
- `stat/ZThreadedCCT/brightness`: decimal 1..254
- `stat/ZThreadedCCT/colorTemp`: decimal mireds 153..500
- `lights/ZThreadedCCT/state`, for example:

```json
{"device":"ZThreadedCCT","state":"ON","brightness":127,"color_temp":300,"color_mode":"ct","time_utc":"2026-11-26T19:00:00Z"}
```

The application publishes retained manual-control flags on these topics:

- `stat/ZThreadedCCT/manuallyTriggeredPower`
- `stat/ZThreadedCCT/manuallyTriggeredBrightness`
- `stat/ZThreadedCCT/manuallyTriggeredColorTemp`

The flag for each field supplied by a command is set to `ON` and cleared to
`OFF` after five seconds. At startup and after reconnect, all three are
published as `OFF`. `WithOnOff` commands set only the corresponding brightness
or temperature flag.

Retained discovery is published to
`homeassistant/light/ZThreadedCCT/light/config`, with JSON schema,
brightness scale 254 and a range of 153 to 500 mireds. The device's unique ID
is `esp32_ZThreadedCCT_01`, and its device identifier is `ZThreadedCCT_id`.
Discovery advertises the standard `color_temp`
mode while state reports `"color_mode":"ct"`.

The client ID is `ZThreadedCCT`; the broker host, TCP port, and optional
username/password come from `local.conf`. MQTT keepalive is 10 seconds.
The OLED's MQTT indicator is local only; it is not an MQTT availability topic.

On reboot the strip starts ON at brightness 50/254 and 500 mireds, even before
Wi-Fi or MQTT connects. The Tasmota-compatible `Dimmer` state reports this as
20 percent; the native brightness state reports 50. The first successful MQTT
connection, subsequent Wi-Fi/MQTT session failures, and reconnection preserve
the current power, brightness and temperature. Reconnection republishes the
current state; received commands still apply normally. Hardware faults retain
their protective output shutdown. A reboot resets all three settings to the
startup values.

Subscriptions request QoS 1; incoming QoS 0/1 is supported. QoS 1 is acknowledged
after the complete payload is consumed. Commands must be **non-retained**;
retained replays are logged and processed. Oversized commands
(over 512 bytes), unsupported QoS, and incomplete payloads close the connection.
Invalid values are logged and rejected **atomically**.

UTC comes from an independent SNTP worker. Before the first successful query,
`time_utc` is explicitly `null`, never an invented 1970 timestamp; later state
publications contain UTC. An SNTP failure is logged and retried without blocking
MQTT/manual flags. Wi-Fi/MQTT session failures do not change the light output;
retained broker state can be stale during outages.

MQTT uses plaintext TCP, including optional username/password. Use only a trusted,
isolated LAN; TLS and provisioning are not implemented.

## Build and VS Code

Open [Z-Thread-CCT.code-workspace](Z-Thread-CCT.code-workspace).
This application supports both the repository's shared Zephyr workspace and a
standalone Zephyr workspace without changing any sibling application's
configuration.

When working in this repository, do not edit the root `.west\config` or its
manifest selection. It may intentionally point at another application so that
the repository shares one Zephyr checkout and module set. The included
`Zephyr: Build` task runs from the shared Zephyr source and builds only this
application, so sibling projects are unaffected. For a standalone clone,
[west.yml](west.yml) pins Zephyr 4.5.0 and its required Espressif, Mbed TLS,
and PSA Crypto modules. Initialize a new west workspace with that manifest
only when this folder is being used outside an existing west workspace.

This repository clone can reuse the machine's existing Zephyr 4.5.0
environment. Installing another SDK is not necessary when it already contains
the ESP32 toolchain at `D:\Tools\zephyr-sdk-1.0.1` (or another valid Zephyr SDK)
and the repository's working Zephyr source/modules. To rebuild, verify/use:

- A Zephyr 4.5.0 west workspace with its matching modules, including
  `hal_espressif`, `mbedtls`, and `tf-psa-crypto`. Set `ZEPHYR_BASE` to
  its `zephyr` source directory. The shared repository workspace already has
  this source; do not run `west init` in it again.
- Python 3.12 or newer, `west`, and the Python packages in the Zephyr
  source tree's `scripts\requirements.txt`.
- CMake 3.20 or newer, Ninja, and a working Device Tree Compiler (`dtc.exe`).
- The Zephyr SDK, including the `xtensa-espressif_esp32_zephyr-elf` compiler
  and tools. Set `ZEPHYR_SDK_INSTALL_DIR` to the SDK root.
- The Espressif binary blobs matching the Zephyr workspace's module revisions.
  This project does not require a separate ESP-IDF install.
- GCC, CMake, and Ninja if you also want to build and run the host tests.

Visual Studio Code and the included workspace/tasks are optional; the same
build can be run from PowerShell as shown below.

If this application already has an ignored `.venv`, it can be reused. Otherwise,
from this folder in PowerShell, create a project-local environment:

```powershell
$env:ZEPHYR_BASE = "D:\path\to\zephyr-workspace\zephyr"
python -m venv .venv
.\.venv\Scripts\python.exe -m pip install -r "$env:ZEPHYR_BASE\scripts\requirements.txt"
Copy-Item local.conf.example local.conf
```

These commands install Python dependencies and require network access if the
packages are not already cached. They do not install a compiler or Zephyr SDK.
The ignored `.venv` belongs only to this application and is not a Zephyr
workspace or a shared dependency location. On a prepared multi-application
checkout, a project-local `.venv` may instead be a Windows junction to another
application's compatible environment; it remains ignored and does not alter
the source project or shared west configuration.

[local.conf.example](local.conf.example) is the tracked template: it lists only
the Kconfig settings this application needs and uses placeholders rather than
working credentials. Copy it to [local.conf](local.conf), then edit the copy
with the target network's values. The build automatically adds `local.conf` as
an extra Zephyr configuration file when it exists; it is excluded by
[.gitignore](.gitignore) and is never overwritten by the build.

Set `CONFIG_STRIP_WIFI_SSID`, `CONFIG_STRIP_WIFI_PASSWORD`,
`CONFIG_STRIP_MQTT_HOST`, and `CONFIG_STRIP_SNTP_HOST`. The Wi-Fi password may
be empty for an open network. Set `CONFIG_STRIP_MQTT_PORT` if the broker does
not use port 1883. For an authenticated broker, set both
`CONFIG_STRIP_MQTT_USERNAME` and `CONFIG_STRIP_MQTT_PASSWORD`; leave both empty
for anonymous access. Missing required settings prevent normal application
startup and leave the MOSFET outputs inactive.

The local file protects credentials from accidental source-control commits; it
is not secure storage. Kconfig values are compiled into the firmware image, so
do not distribute `local.conf`, build configuration/cache files, or firmware
images as if they were secret-free.

Set `ZEPHYR_BASE` and `ZEPHYR_SDK_INSTALL_DIR` to the Zephyr source and SDK
directories, respectively, and add the directory containing a working `dtc.exe`
to PATH **before launching VS Code**. The installed SDK layout used here has
`gnu\xtensa-espressif_esp32_zephyr-elf`. Then run the workspace's
**Zephyr: Build** task (Ctrl+Shift+B), or run the following from the project
directory. Run this pristine build once when moving the project or changing
Zephyr workspaces, before using the task, so old CMake paths are not reused:

```powershell
$project = (Get-Location).Path
$python = Join-Path $project ".venv\Scripts\python.exe"
$env:ZEPHYR_TOOLCHAIN_VARIANT = "zephyr"
$env:PATH = "$project\.venv\Scripts;$env:PATH"
Push-Location $env:ZEPHYR_BASE
try {
    & $python -m west build -p always -b esp32_devkitc/esp32/procpu -d "$project\build" $project -- -DCMAKE_EXPORT_COMPILE_COMMANDS=ON
} finally {
    Pop-Location
}
```

Running west from the Zephyr source directory makes it discover that workspace's
manifest even when the application is elsewhere. In the shared repository,
that manifest remains selected by the existing root `.west\config`; do not
replace it with this application's manifest. In a standalone workspace
initialized from [west.yml](west.yml), the same build command works from that
workspace's Zephyr source directory.
If PATH contains a broken/unrelated `dtc`, add
`"-DDTC=C:\path\to\working\dtc.exe"` to the CMake arguments after `--`.
On Windows, the application first checks every `dtc.exe` returned by `where`
and selects the first executable that successfully answers `--version`, so an
earlier broken copy no longer blocks Zephyr automatically.
On Windows, use short project and workspace paths if the toolchain encounters
path-length errors.
Build outputs include `build\zephyr\zephyr.elf` and `build\zephyr\zephyr.bin`.
The configured west runner handles the ESP32 image and flash address. IntelliSense consumes
`build\compile_commands.json`; build once to generate it.

**Zephyr: Flash** builds first and prompts for the serial port. This task writes
flash and must only be run after connecting/verifying the intended board.
Equivalent command:

```powershell
$project = (Get-Location).Path
$python = Join-Path $project ".venv\Scripts\python.exe"
Push-Location $env:ZEPHYR_BASE
try {
    & $python -m west flash -d "$project\build" --esp-device COM3
} finally {
    Pop-Location
}
```

Use the module's USB port or a **3.3 V logic-level** UART adapter. If needed,
hold GPIO0 low while resetting to enter the ROM bootloader, then release it
for normal boot. Read serial logs at 115200 baud. Confirm flashing-header
power requirements from the actual module, not the AC/DC cousin reference.

## Tests and style

**Tests: Run** builds/runs host C tests using GCC and the actual Zephyr JSON
source (no parser mocks). It requires `ZEPHYR_BASE` and GCC, CMake and Ninja in
PATH. The light-thread test additionally uses the host compiler's pthread support
(provided by MinGW-w64/winpthreads on Windows). Set `ZEPHYR_BASE` before launching VS Code, or pass
`-DZEPHYR_BASE="D:\path\to\zephyr-workspace\zephyr"` when configuring CMake.
When changing Zephyr trees, reconfigure with the new cache entry or use a fresh
test build directory:

```powershell
cmake -S tests -B build-tests -G Ninja -DCMAKE_C_COMPILER=gcc
cmake --build build-tests
ctest --test-dir build-tests --output-on-failure
```

Tests cover scalar/JSON topic behavior, clamping, ON/OFF semantics, nested
temperature precedence, malformed input and atomic rejection, plus all
88,392 valid brightness/temperature pairs, PWM endpoints, Tasmota Backlog0
commands and STATE replies, percent conversion, timed/interrupted fades,
immediate power-off commands and PWM faults during fades, and status LED PWM duty and blink timing.
The light-thread test runs the production worker with a pthread-backed kernel
shim, covering shared FIFO capacity/order, partial MQTT commands following web
edits, invalid-command and hardware-error state preservation, and periodic PWM
updates without MQTT traffic or network availability. It also verifies prompt
setup replies for a 20-second fade, the real five-second reply timeout, safe late
replies, and rejection of expired queued commands.
They do not replace oscilloscope/load testing or on-board Wi-Fi/broker testing.

On the board, verify simultaneous web/MQTT edits, Wi-Fi loss and DHCP recovery,
broker/DNS failures during a fade, OLED disconnection/retry, topic save/restart,
and stack high-water marks under HTTP and MQTT load.

Source follows these coding conventions:
four-space Allman formatting, component-prefixed APIs/macros, descriptive camelCase
variables with same-line comments, `_t` typedefs, named operational constants,
and functional comments rather than line-by-line narration. Zephyr's required
`main`, framework macros/types and generated code retain framework naming. The
OLED character framebuffer allocates a 1024-byte buffer from the Zephyr heap;
network/DNS stacks use their configured memory pools. C17 compilation is
required by this Zephyr tree, although application code uses C99-compatible
constructs. Protocol field strings and configuration initializers intentionally
contain wire-format literals.
