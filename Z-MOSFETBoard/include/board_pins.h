#ifndef STRIP_BOARD_PINS_H /* Shared C/devicetree pin configuration. */
#define STRIP_BOARD_PINS_H /* Prevent repeated inclusion. */

/* MOS-X2/X4 MOSFET mapping from Hardware/esp32_mosfet_board_pinout.md. */
#define STRIP_NUMBER_OF_MOSFETS 4 /**< Physical switch outputs on the X4 board. */
#define STRIP_ACTIVE_OUTPUT_COUNT 2 /**< Warm and cool PWM outputs used by the CCT strip. */
#define STRIP_LEDC_LOW_SPEED_CHANNELS 8 /**< Number of routable low-speed LEDC channels on ESP32. */
#define STRIP_WARM_GPIO 16 /**< MOSFET 1 gate, assigned to warm white. */
#define STRIP_COOL_GPIO 17 /**< MOSFET 2 gate, assigned to cool white. */
#define STRIP_UNUSED_3_GPIO 25 /**< MOSFET 3 gate on X4 boards, always held inactive. */
#define STRIP_UNUSED_4_GPIO 26 /**< MOSFET 4 gate on X4 boards, always held inactive. */
#define STRIP_STATUS_LED_GPIO 23 /**< Onboard D4 status LED for this board revision. */
#define STRIP_WARM_CHANNEL 0 /**< LEDC channel driving the warm-white gate. */
#define STRIP_COOL_CHANNEL 1 /**< LEDC channel driving the cool-white gate. */
#define STRIP_STATUS_LED_CHANNEL 2 /**< LEDC channel driving the onboard status LED. */
#define STRIP_PWM_TIMER 0 /**< Shared LEDC timer for the white channels and status LED. */
#define STRIP_PWM_PERIOD_NS 1000000 /**< One millisecond period gives 1 kHz PWM. */
#define STRIP_PWM_FLAGS PWM_POLARITY_NORMAL /**< Active-high gates; change for inverted hardware. */
#define STRIP_STATUS_LED_PWM_FLAGS PWM_POLARITY_NORMAL /**< Active-high status LED. */
#define STRIP_STATUS_LED_DUTY_PERCENT 1 /**< Status LED brightness while on. */
#define STRIP_UNUSED_FLAGS GPIO_ACTIVE_HIGH /**< Inactive logical zero drives unused gates low. */

#endif
