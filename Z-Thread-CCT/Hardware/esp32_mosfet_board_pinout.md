# ESP32-32E 2-Channel & 4-Channel MOSFET Switch Boards — Pinout & GPIO Reference

## 1. Overview & Hardware Compatibility

Both boards belong to the generic **ESP32-32E DC 5–60V 2/4-Channel MOSFET Switch Module** family 

![ESP32 MOSFET X4 board, front view](JESSINIE_ESP32_MOS_X4_Front.png)

(commonly listed under model codes such as `ESP32_Relay_X2`, `ESP32_Relay_X4`, and PCB revision `5437314A_Y1066_250602`).
* **Core Module:** ESP32-WROOM-32E (`ESP32-32E N4`, 4 MB Flash)
* **Shared Architecture:** Both boards share the same power stage (wide-input buck converter), UART programming header (`P4`), boot button (`IO0`), status LED (`D4`), dual $2 \times 10$ expansion headers, and identical routing for the first two MOSFET channels.
* **Logic Level:** $3.3\text{ V}$ TTL across all GPIOs (not $5\text{ V}$ tolerant).

---

## 2. Onboard Peripherals & MOSFET GPIO Mapping

| Function | 2-Channel Board | 4-Channel Board | ESP32-32E Module Pin | Notes |
| :--- | :--- | :--- | :--- | :--- |
| **MOSFET Channel 1** | **GPIO 16** | **GPIO 16** | Pin 27 | Active HIGH; shared across both boards |
| **MOSFET Channel 2** | **GPIO 17** | **GPIO 17** | Pin 28 | Active HIGH; shared across both boards |
| **MOSFET Channel 3** | *Not Populated* | **GPIO 25** *(or GPIO 18)* | Pin 10 *(or 30)* | Verify against bottom silkscreen (`IO25` vs `IO18`) |
| **MOSFET Channel 4** | *Not Populated* | **GPIO 26** *(or GPIO 19)* | Pin 11 *(or 31)* | Verify against bottom silkscreen (`IO26` vs `IO19`) |
| **Onboard Status LED (`D4`)** | **GPIO 23** *(or GPIO 2)* | **GPIO 23** *(or GPIO 2)* | Pin 37 *(or 24)* | Active HIGH indicator LED near `R4` |
| **Boot / User Button (`IO0`)** | **GPIO 0** | **GPIO 0** | Pin 25 | Pulls LOW when pressed; holds boot mode at reset |

> **Verification Note:** Some production batches of the 4-channel board route Channels 3 and 4 to **GPIO 25 / GPIO 26** (left edge of the module), while other revisions use **GPIO 32 / GPIO 33** or **GPIO 18 / GPIO 19**. Always inspect the silkscreen labels printed on the underside of the PCB before finalizing firmware pin definitions.

---

## 3. Connector Pinouts

### 3.1 UART Programming Header (`P4` — $1 \times 6$ Header)
Located directly below the ESP32-32E module antenna/shield area. Because neither board includes an onboard USB-to-UART bridge (the USB-C port is wired for $5\text{ V}$ power input only), external flashing requires a $3.3\text{ V}$ USB-to-TTL adapter connected to `P4`.  If the external USB-to-TTL is to power the hardware for flashing operations it must provide a 5V nominal **supply** voltage.  
**NOTICE REPEATED** the signals must be 3.3V levels but the supply must be 5V.  A 3.3 supply will not power the board; 5V signal levels will damage the board.

| Pin # | Label | Signal / GPIO | Description |
| :--- | :--- | :--- | :--- |
| **1** | `5V` | $+5\text{ V}$ Power | Regulated $5\text{ V}$ rail (or USB adapter $5\text{ V}$) |
| **2** | `GND` | Ground | Common system ground |
| **3** | `TX` | **GPIO 1** (`U0TXD`) | Connect to **RX** on USB-TTL adapter |
| **4** | `RX` | **GPIO 3** (`U0RXD`) | Connect to **TX** on USB-TTL adapter |
| **5** | `IO0` | **GPIO 0** | Tie to `GND` during reset to enter bootloader mode |
| **6** | `EN` | `CHIP_PU` / Reset | Active-LOW reset line (has onboard pull-up) |

*(Note: Pin 1 orientation is marked by a square solder pad on the PCB; verify `5V` and `GND` using a multimeter and not just silkscreen markings on the bottom of the board before connecting power.)*
---

### 3.2 Dual $2 \times 10$ Expansion Headers
Each side of the ESP32-32E module features a $2 \times 10$ header grid. All connector diagrams are shown **from the front of the PCB**, with the ESP32 antenna at the top, The **square pad is pin 1**. On both vertical 2x10 headers, pin 1 is the upper-left pad when viewed from the front, antenna up. Odd-numbered pins run down the left column, and even-numbered pins run down the right column.

**Pin numbers are based the back-side photograph and not confirmed at time of writing.**

---

## Left-Side Vertical 2x10 Header layout

| Pin | Function | Function | Pin |
|---:|---|---|---|
| 1 | 3V3 | GND | 2 |
| 3 | SVP | EN | 4 |
| 5 | GPIO34 | SVN | 6 |
| 7 | GPIO32 | GPIO35 | 8 |
| 9 | GPIO25 | GPIO33 | 10 |
| 11 | GPIO27 | GPIO26 | 12 |
| 13 | GPIO12 | GPIO14 | 14 |
| 15 | SD2 | GPIO13 | 16 |
| 17 | CMD | SD3 | 18 |
| 19 | GND | 5V | 20 |


#### Left-Side Vertical 2x10 Header Module Pins and Functions
| Header Pos | ESP32-WROOM-32E Module Pin | GPIO / Signal | Functional Description |
| :--- | :--- | :--- | :--- |
| **1** | — | `3V3` | Board 3.3 V supply rail |
| **2** | — | `GND` | System ground rail |
| **3** | Pin 4 | **SVP (`GPIO 36`)** | Input only; ADC1_CH0; no internal pull-up/down |
| **4** | Pin 3 | `EN` | Chip enable/reset; active low |
| **5** | Pin 6 | **GPIO 34** | Input only; ADC1_CH6; no internal pull-up/down |
| **6** | Pin 5 | **SVN (`GPIO 39`)** | Input only; ADC1_CH3; no internal pull-up/down |
| **7** | Pin 8 | **GPIO 32** | Bidirectional I/O; ADC1_CH4; Touch9 |
| **8** | Pin 7 | **GPIO 35** | Input only; ADC1_CH7; no internal pull-up/down |
| **9** | Pin 10 | **GPIO 25** | Bidirectional I/O; ADC2_CH8; DAC1 *(Check 4-CH MOSFET 3)* |
| **10** | Pin 9 | **GPIO 33** | Bidirectional I/O; ADC1_CH5; Touch8 |
| **11** | Pin 12 | **GPIO 27** | Bidirectional I/O; ADC2_CH7; Touch7 |
| **12** | Pin 11 | **GPIO 26** | Bidirectional I/O; ADC2_CH9; DAC2 *(Check 4-CH MOSFET 4)* |
| **13** | Pin 14 | **GPIO 12** | Bidirectional I/O; ADC2_CH5; Touch5; strapping pin |
| **14** | Pin 13 | **GPIO 14** | Bidirectional I/O; ADC2_CH6; Touch6 |
| **15** | Pin 17 | `SD2` | SPI flash interface; reserved, do not use as GPIO |
| **16** | Pin 16 | **GPIO 13** | Bidirectional I/O; ADC2_CH4; Touch4 |
| **17** | Pin 19 | `CMD` | SPI flash interface; reserved, do not use as GPIO |
| **18** | Pin 18 | `SD3` | SPI flash interface; reserved, do not use as GPIO |
| **19** | — | `GND` | System ground rail |
| **20** | — | `5V` | Board 5 V supply rail; not an ESP32 module pin |


## Right-Side Vertical 2x10 Header Layout

| Pin | Function | Function | Pin |
|---:|---|---|---|
| 1 | GND | GPIO23 | 2 |
| 3 | GPIO22 | TXD | 4 |
| 5 | RXD | GPIO21 | 6 |
| 7 | GND | GPIO19 | 8 |
| 9 | GPIO18 | GPIO5 | 10 |
| 11 | GPIO17 | GPIO16 | 12 |
| 13 | GPIO4 | GPIO0 | 14 |
| 15 | GPIO2 | GPIO15 | 16 |
| 17 | SD1 | SD0 | 18 |
| 19 | CLK | 3V3 | 20 |

#### Right-Side Vertical 2x10 Header Module Pins and Functions
| Header Pos | ESP32-WROOM-32E Module Pin | GPIO / Signal | Functional Description |
| :--- | :--- | :--- | :--- |
| **1** | — | `GND` | System ground rail |
| **2** | Pin 37 | **GPIO 23** | Bidirectional I/O; VSPI MOSI |
| **3** | Pin 36 | **GPIO 22** | Bidirectional I/O; I2C SCL |
| **4** | Pin 35 | `TXD0` (**GPIO 1**) | UART0 transmit; used for programming/log output |
| **5** | Pin 34 | `RXD0` (**GPIO 3**) | UART0 receive; used for programming |
| **6** | Pin 33 | **GPIO 21** | Bidirectional I/O; I2C SDA |
| **7** | — | `GND` | System ground rail |
| **8** | Pin 31 | **GPIO 19** | Bidirectional I/O; VSPI MISO |
| **9** | Pin 30 | **GPIO 18** | Bidirectional I/O; VSPI SCK |
| **10** | Pin 29 | **GPIO 5** | Bidirectional I/O; VSPI CS; strapping pin |
| **11** | Pin 28 | **GPIO 17** | Bidirectional I/O; used onboard by MOSFET 2 |
| **12** | Pin 27 | **GPIO 16** | Bidirectional I/O; used onboard by MOSFET 1 |
| **13** | Pin 26 | **GPIO 4** | Bidirectional I/O; ADC2_CH0; Touch0 |
| **14** | Pin 25 | **GPIO 0** | Boot button (`IO0`); strapping pin |
| **15** | Pin 24 | **GPIO 2** | Bidirectional I/O; strapping pin *(Check LED `D4`)* |
| **16** | Pin 23 | **GPIO 15** | Bidirectional I/O; HSPI CS; strapping pin |
| **17** | Pin 22 | `SD1` | SPI flash interface; reserved, do not use as GPIO |
| **18** | Pin 21 | `SD0` | SPI flash interface; reserved, do not use as GPIO |
| **19** | Pin 20 | `CLK` | SPI flash interface; reserved, do not use as GPIO |
| **20** | — | `3V3` | Board 3.3 V supply rail |

---

### 3.3 Screw Terminals (Power & Load Outputs)
* **DC Power Input (`+` / `-` 2-Pin Terminal):** Accepts **DC $5\text{ V}$ to $60\text{ V}$** (verify capacitor voltage rating; the onboard $33\text{ }\mu\text{F}\ 100\text{ V}$ electrolytic capacitor supports up to $60\text{ V}$ nominal input). Also powers the onboard buck regulator for the ESP32.
* **USB Type-C Port:** Provides **$5\text{ V}$ DC power only** for bench testing and logic power. Contains no USB data lines (`D+`/`D-`).
* **MOSFET Output Terminals (`+ OUT -`):** Low-side N-channel MOSFET switching outputs. The `+` terminal is tied directly to the DC input supply rail (`VIN+`), while the `-` terminal is switched to `GND` when the corresponding GPIO is driven HIGH.

---

## 4. Preferred Bus Configurations (I2C & SPI)

### 4.1 Preferred I2C Bus Pins
The default hardware I2C pins on the ESP32-32E are completely free of onboard MOSFET drivers and strapping constraints on both board variants:

* **I2C SDA (Data):** **GPIO 21** (Module Pin 33)
* **I2C SCL (Clock):** **GPIO 22** (Module Pin 36)

**Implementation Guidelines:**
1. **Pull-Up Resistors:** Ensure $4.7\text{ k}\Omega$ pull-up resistors to `3V3` are present on both `SDA` and `SCL` (most I2C sensor breakouts include these onboard).
2. **Alternative I2C Pins:** If GPIO 21/22 are needed elsewhere, **GPIO 32 (SDA)** and **GPIO 33 (SCL)** are clean, bidirectional alternatives with no boot-strapping restrictions.

---

### 4.2 Recommended Hardware SPI Bus (VSPI)
For running an SPI bus alongside I2C without interfering with MOSFET channels or boot strapping:

* **SPI SCK:** **GPIO 18**
* **SPI MISO:** **GPIO 19**
* **SPI MOSI:** **GPIO 23** *(If onboard LED `D4` is tied to GPIO 23 on your revision, reassign MOSI to **GPIO 27** or **GPIO 32** via the ESP32 GPIO matrix)*
* **SPI CS:** **GPIO 5** *(or **GPIO 4** / **GPIO 27** for additional chip-select lines)*

---

## 5. Summary of Safe vs. Restricted Pins

* **Best General-Purpose & Bus Pins:** `GPIO 4`, `GPIO 21` (I2C SDA), `GPIO 22` (I2C SCL), `GPIO 27`, `GPIO 32`, `GPIO 33`.
* **Best Input-Only Pins (Sensors / Interrupts / MISO):** `GPIO 34`, `GPIO 35`, `GPIO 36`, `GPIO 39` *(require external pull-ups if used for open-drain signals)*.
* **Avoid / Reserved:**
  * `GPIO 16`, `GPIO 17` (MOSFET 1 & 2)
  * `GPIO 25`, `GPIO 26` (MOSFET 3 & 4 on 4-CH board)
  * `GPIO 0`, `GPIO 1`, `GPIO 3` (UART programming & boot mode)
  * `GPIO 12` (Boot strapping pin—pulling HIGH at boot causes flash voltage mismatch and boot failure)