# CAN interface, firmware assumptions, and references

## Scope

This project uses native classic ESP32 TWAI, **1 Mbit/s, extended 29-bit data
frames**, with an external transceiver. No MCP2515 or SPI adapter is required.
I2C display and all eight NC limits are supported; SPI pins are reserved as
described in [README.md](README.md).

The implemented models are **Talon SRX, Victor SPX, and Digilent DMC60C**.
One model is configured for all four motors, with IDs 1-4 by default.
There is no Phoenix library, roboRIO emulation, firmware updater, closed-loop
position/current control, parameter configuration, or detailed fault telemetry.
Do not use this firmware on an FRC competition bus or with another enable
producer. Use a dedicated bus with one controlling application.

## Talon SRX and Victor SPX

Primary evidence is CTRE's official
[HERO Low Level Percent Output Example](https://github.com/CrossTheRoadElec/Phoenix5-Examples/blob/master/HERO%20C%23/HERO%20Low%20Level%20Percent%20Output%20Example/Program.cs).
Its stated scope is custom platforms with **non-FRC controller firmware**.
Its commissioning instructions use HERO LifeBoat/roboRIO to prepare that
firmware. Do not assume that an installed FRC firmware image or FRC-locked
controller accepts these frames.

CTRE's current
[non-roboRIO setup and FRC-lock documentation](https://v5.docs.ctr-electronics.com/en/latest/ch13_MC.html)
is relevant, but clearing a lock is not evidence that every firmware revision
matches this older low-level wire protocol. Verify the precise firmware and
controller preparation using the manufacturer's tools and a bench test.

### Control

| Model | Arbitration ID |
| --- | --- |
| Talon SRX | `0x02040080 | deviceId` |
| Victor SPX | `0x01040080 | deviceId` |

DLC is 8. Demand is signed -1023 through +1023: zero neutral,
positive/negative output directions. The first three bytes contain signed
24-bit two's-complement demand, **high, middle, low**, followed by five zero
bytes. The application uses integer permille scaling and per-valve direction.

Examples, before scaling:

| Demand | Bytes 0-7 |
| --- | --- |
| +1023 | `00 03 FF 00 00 00 00 00` |
| 0 | `00 00 00 00 00 00 00 00` |
| -1023 | `FF FC 01 00 00 00 00 00` |

### Non-FRC global enable

ID **`0x000401BF`**, DLC8, first byte **1 enabled / 0 disabled**, seven
remaining zero bytes. This is **not** the generic FRC heartbeat.
The official example refreshes control every 10 ms and documents a 100 ms
watchdog. This application refreshes enable from the motor supervisor only;
no independent background sender keeps a stale application enabled.
Idle output commands are neutral, with global disable.

The global enable is not device-addressed. Other CTRE controllers connected
to the bus can be affected by it, including devices not configured as valves.
Do not put unrelated motors on this bus.

## Digilent DMC60C

Primary sources:

- [Manufacturer FRC API repository](https://github.com/Digilent/dmc60c-frc-api)
- [Manufacturer CANframes declarations](https://github.com/Digilent/dmc60c-frc-api/blob/master/Documentation/html/_c_a_nframes_8h_source.html)
- [Manufacturer 1.0.13 driver source archive](https://github.com/Digilent/dmc60c-frc-api/blob/master/Install/maven/com/digilent/frc/DMC60C-driver/1.0.13/DMC60C-driver-1.0.13-sources.zip)
- [Manufacturer original firmware CAN receiver](https://github.com/Digilent/dmc-60/blob/master/DMC60.X/Can.c)
- [Original firmware declarations](https://github.com/Digilent/dmc-60/blob/master/DMC60.X/Can.h)
- [Software Reference Manual](https://media.distrelec.com/Web/Downloads/_t/ds/Digilent_DMC60C_eng_tds.pdf)
- [Manufacturer getting-started / firmware page](https://reference.digilentinc.com/dmc-60c/getting-started)

The manufacturer's desktop driver scales duty to 32767 and calls
`sendControl(Voltage, duty)`. The 2019 CANCTRL0 declarations specify the
target order H,L,M. The earlier firmware exposes a signed 16-bit voltage
target in bytes 4-5, with mode 0 for voltage and 15 for NoDrive. The basic
voltage target encoding below also places the 16-bit value in those bytes;
byte 3 preserves sign for the newer 24-bit target representation.

**The 2016 firmware declarations and 2019 API are not identical.** In
particular, do not transplant the older reserved-byte layout for newer
closed-loop modes. This application implements only the common basic
voltage/NoDrive subset, not a complete 2019 API port. Verify the installed
DMC60C firmware against these sources; a DMC60 without CAN is not a target.

### Control

ID **`0x02060000 | deviceId`**, DLC8:

| Byte | Meaning |
| --- | --- |
| 0 | mode 0 (voltage/duty) while moving; mode 15 (NoDrive) while stopped |
| 1-2 | zero: no inversion, PID selection, or limit overrides |
| 3 | signed target high byte |
| 4 | signed target low byte |
| 5 | signed target middle byte |
| 6-7 | zero ramp setting |

| Command | Bytes 0-7 |
| --- | --- |
| +32767 | `00 00 00 00 FF 7F 00 00` |
| NoDrive | `0F 00 00 00 00 00 00 00` |
| -32767 | `00 00 00 FF 01 80 00 00` |

No CTRE global enable or FRC heartbeat is sent for DMC60C. Its original
receiver clears the halt on voltage control and refreshes its control
heartbeat timer; NoDrive halts and forces neutral. That source configures a
**104 ms** heartbeat timeout. Firmware versions must be tested to confirm
their actual stop behavior; the API source alone is not a hardware test.
Do not assume later controller configuration leaves all watchdog/ramp/limit
settings at their defaults.

The manufacturer's normal status IDs include `0x02061400 | deviceId`
(general), `0x02061480 | deviceId` (encoder), and
`0x020614C0 | deviceId` (analog). They are used as incoming presence traffic,
not interpreted here as detailed telemetry. Configure usable periodic
status reporting with the manufacturer's tools; intervals must remain
comfortably below this application's 500 ms receive deadline.

## Discovery, refresh, and failures

Each receive filter matches the model's device/manufacturer prefix and
device number, while ignoring API bits: mask **`0x1FFF003F`**. A nonempty
extended non-RTR frame for that identity refreshes presence. TWAI normal
mode does not loop the application's transmitted commands back as presence.

This proves only that traffic with that ID is arriving. CAN ACK is bus-level,
not proof the addressed motor accepted an output; CAN IDs are unauthenticated
and duplicate IDs cannot reliably be distinguished. This firmware does not
verify controller firmware version, decode CTRE status fields, or confirm
actual applied motor duty. Device numbering and firmware identification are
commissioning steps, not automatically inferred.

All four controllers must be present and startup neutral/disable transmissions
completed before motion is accepted. Missing startup devices or subsequent
stale traffic fault the group. Commands received before readiness are
discarded. Reboot and explicitly command again after repairing a fault.

The supervisor checks limits first, then encodes the newest demand just before
each send. There is at most **one in-flight frame**, with no software backlog.
Demand changes take priority over periodic refresh. A not-yet-completed,
obsolete drive/enable frame is aborted via Zephyr TWAI `can_stop`, which
enters reset mode and aborts pending transmission. Its fault remains latched.
This avoids automatic retries delivering a stale drive after a limit stop.

The 10 ms refresh is a due interval, **not a hard real-time guarantee of exactly
10 ms wire spacing**. Four controls and a CTRE enable are serialized through
one TX buffer; scheduler/interrupt and arbitration latency add to it. Pending
TX has a 5 ms deadline, and a supervisor gap over 40 ms is rejected before
another enable can be emitted. Failure stops the bus and refresh rather than
silently dropping control or automatically recovering bus-off.

Normal CAN neutral completion starts the output layer's additional 100 ms
minimum reversal interval. A frame already received by a controller cannot
be undone; normal stops still require CAN delivery and controller response.
Fault stops rely on the controller watchdog and are not instantaneous.
Where physical safety depends on stopping within a guaranteed time, use
independent motor-power/enable interlocks and validate them.

## Jaguars: intentionally omitted

**No Jaguar model is selectable or implemented**, following the user's
explicit decision after the firmware/watchdog investigation. This is an
intentional omission, not an alias for generic CAN support.

### FRC firmware

Historical [CANJaguar.cpp](https://github.com/rbmj/wpilib/blob/master/CANJaguar.cpp)
uses trusted APIs and delegates transmission to
`FRC_NetworkCommunication_JaguarCANDriver_sendMessage`.
Its two zero placeholder bytes are **not a verified working token**.
The public [JaguarCANDriver header](https://github.com/rbmj/wpilib/blob/master/CAN/JaguarCANDriver.h)
declares that external driver rather than implementing its trusted-token
handling. No verified portable implementation was found for this ESP32
application. Generic TI factory firmware and FIRST trusted firmware cannot
be treated as interchangeable.

### Downloadable generic firmware found, with limitations

The community
[FRC-Team-4143 StellarisWare repository](https://github.com/FRC-Team-4143/StellarisWare)
contains an accessible generic rebuild for **black MDL-BDC24 / LM3S2616**:

- [Application BIN download](https://raw.githubusercontent.com/FRC-Team-4143/StellarisWare/c28d902b03cd5cd280d399bea5dcc3390da4419e/boards/rdk-bdc24/qs-bdc24/gcc/qs-bdc24.bin)
- File: `qs-bdc24.bin`, 22,240 bytes; repository describes version **6969**
- SHA-256: `EA21DC5E52000ADEDE289F16FA6F3BF4FA68715273A28D11865FE79381941AE8`
- [Firmware source directory](https://github.com/FRC-Team-4143/StellarisWare/tree/c28d902b03cd5cd280d399bea5dcc3390da4419e/boards/rdk-bdc24/qs-bdc24)
- [Repository license](https://github.com/FRC-Team-4143/StellarisWare/blob/master/EULA.txt)

This is **not a verified TI official release**, not established compatible
with the earlier **grey MDL-BDC**, and not tested on the user's controllers.
No install or controller flash was performed. Do not install it based solely
on a matching external case or the former project's ambiguous Jaguar label.
The historical flashing paths use BDC-COMM serial or a 2CAN bridge, not this
ESP32 application. Controller recovery and model-specific bootloader
compatibility would need verification before any firmware change.

An official TI download is still accessible:
[BDC-COMM download page](https://www.ti.com/tool/download/BDC-COMM-92.EXE/01.00.00.0B)
and [spmc015b.zip](https://dr-download.ti.com/software-development/support-software/MD-OtpMDk00M9/01.00.00.0B/spmc015b.zip).
It contains the BDC-COMM 101 Windows tool, **not a Jaguar firmware image**.

### Why the generic rebuild was also rejected

The generic source's watchdog timeout is 200 ms, but
`ControllerWatchdog(LINK_TYPE_CAN)` is called at the end of the CAN ISR.
Bridge receive FIFOs accept arbitrary extended frames and generate RX
interrupts. Thus **unrelated bus traffic can keep a stale motor command
alive after the controlling ESP32 stops transmitting**. A normal protocol
heartbeat or software neutral-on-error does not fix an absent/crashed host.
Independent watchdog/interlock hardware would be required for a dependable
supervision-loss stop; that is outside this project's current scope.

Relevant generic protocol facts, for future investigation only:

| Generic black Jaguar API | Extended ID |
| --- | --- |
| Voltage enable (empty payload) | `0x02020000 | deviceId` |
| Voltage disable (empty payload) | `0x02020040 | deviceId` |
| Voltage set (little-endian signed16) | `0x02020080 | deviceId` |
| Voltage set without ACK | `0x02020200 | deviceId` |
| ACK (empty payload) | `0x02022000 | deviceId` |
| System halt / resume | `0x00000000` / `0x00000280` |

These are **not FRC trusted frames**, nor driver implementation/commissioning
instructions. Source-based byte-order inference is not a captured-frame test.
The source describes substantial neutral/end plateaus, so scaling is not
identical to CTRE/DMC60C behavior.

### Additional Jaguar references

- [TI getting started, SPMU131A](https://www.ti.com/lit/ug/spmu131a/spmu131a.pdf)
- [TI BDC-COMM guide, SPMU065A](https://www.ti.com/lit/ug/spmu065a/spmu065a.pdf)
- [Jaguar firmware FAQ](https://www.robotcombat.com/products/images/IFI-JAGUAR_FAQ.pdf)
- [Generic firmware CAN receiver/watchdog](https://github.com/FRC-Team-4143/StellarisWare/blob/c28d902b03cd5cd280d399bea5dcc3390da4419e/boards/rdk-bdc24/qs-bdc24/can_if.c)
- [Generic message dispatch](https://github.com/FRC-Team-4143/StellarisWare/blob/c28d902b03cd5cd280d399bea5dcc3390da4419e/boards/rdk-bdc24/qs-bdc24/message.c)
- [Watchdog constants](https://github.com/FRC-Team-4143/StellarisWare/blob/c28d902b03cd5cd280d399bea5dcc3390da4419e/boards/rdk-bdc24/qs-bdc24/constants.h)

TI source carries TI-microcontroller-use restrictions. It was not copied
into the ESP32 driver. The community BIN is linked, not bundled; verify
its licensing and provenance yourself before downloading/installing it.

## Commissioning checklist

1. Confirm the **classic ESP32**, external transceiver supply/logic levels,
   controller models and exact firmware, dedicated bus, 1 Mbit/s, common
   reference, and two end terminators.
2. With motor power isolated or motors disconnected, assign and verify unique
   device IDs 1-4 and periodic status traffic. Prepare non-FRC CTRE firmware.
   Confirm the selected model and opening polarity match all four controllers.
3. Verify every NC contact and external pull-up. Removing either switch wire
   must block the associated direction; removing both must block both.
4. Boot and confirm all four IDs are discovered, initial output neutral, no
   unexpected movement, and early commands do not execute later.
5. Measure the actual control/enable frame IDs, DLC and bytes with a CAN
   analyzer. Test neutral, both directions, limits while moving, and the
   minimum acknowledged-neutral reversal interval.
6. Verify missing-ID startup, unplugged controller, unplugged transceiver,
   communication loss/bus-off, supervisor failure, and reboot behavior.
   **Measure remote drive stopping after host transmission stops**, with
   other nodes still producing normal status traffic.
7. Only then energize a mechanically secured unloaded motor at reduced
   magnitude; validate physical direction and independent emergency stop
   before connecting a valve or applying load.

No flash or hardware commissioning has been performed by this change.

## Offline references and licensing

[References/README.md](References/README.md) indexes downloaded originals.
Original notices are preserved. CTRE's example is for CTRE hardware;
Digilent's API carries its MIT notice and an exception for the configuration
utility shared library, which is not bundled or ported. Downloaded reference
source is not compiled into the application.

Independent Arduino/ROS ports were useful discovery aids but were not
vendored: [willGuimont/CanControl](https://github.com/willGuimont/CanControl)
and [ProjectLadon/DMC60_CAN](https://github.com/ProjectLadon/DMC60_CAN).
Their GPL source was not used as application source.
