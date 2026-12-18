# ESP32 MOS X4 Connector Pinouts

## Orientation and numbering

All connector diagrams are shown **from the front of the PCB**, with the ESP32 antenna at the top, based the back-side photograph and not confirmed at time of writing.

The **square pad is pin 1**. On both vertical 2x10 headers, pin 1 is the upper-left pad when viewed from the front, antenna up. Odd-numbered pins run down the left column, and even-numbered pins run down the right column.

---

## Right vertical 2x10 header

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


## Left vertical 2x10 header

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

**Note:** SVP and SVN are the ESP32 SENSOR_VP and SENSOR_VN inputs, normally associated with GPIO36 and GPIO39, respectively.

## Horizontal 1x6 header

Viewed from the back, the square pad is at the right end and is pin 1.

| Pin | Signal |
|---:|---|
| 1 | 5V |
| 2 | TX |
| 3 | RX |
| 4 | GND |
| 5 | GND |
| 6 | GPIO0 |

## Verification note

These assignments were transcribed from the PCB in the supplied back-side photograph. Before designing a mating PCB or applying power, verify the square-pad orientation and critical power pins with a continuity meter.
