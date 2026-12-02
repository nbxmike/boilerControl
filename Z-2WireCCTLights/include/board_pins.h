#ifndef STRIP_BOARD_PINS_H /* Shared C/devicetree pin configuration. */
#define STRIP_BOARD_PINS_H /* Prevent repeated inclusion. */

#define STRIP_MCPWM_OUTPUT_CHANNELS 6 /**< Number of MCPWM generator outputs on ESP32. */
#define STRIP_WARM_GPIO 18 /**< Warm-polarity IR2104 IN signal. */
#define STRIP_COOL_GPIO 19 /**< Cool-polarity IR2104 IN signal. */
#define STRIP_WARM_CHANNEL 0 /**< MCPWM0 output 0A, leading warm pulse. */
#define STRIP_COOL_CHANNEL 1 /**< MCPWM0 output 0B, trailing cool pulse. */
#define STRIP_PWM_DUTY_STEPS 100 /**< Zephyr ESP32 MCPWM driver duty resolution in percent. */
#define STRIP_PWM_MAX_DUTY_PERCENT 99 /**< Reserve 1% of each period for bootstrap refresh. */
#define STRIP_PWM_PERIOD_NS 1000000 /**< One millisecond period gives 1 kHz PWM. */
#define STRIP_WARM_PWM_FLAGS PWM_POLARITY_NORMAL /**< Warm pulse begins at the start of each period. */
#define STRIP_COOL_PWM_FLAGS PWM_POLARITY_INVERTED /**< Cool pulse ends at the end of each period. */

#endif
