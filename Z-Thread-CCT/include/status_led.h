#ifndef STRIP_STATUS_LED_H
#define STRIP_STATUS_LED_H /* Prevent repeated inclusion. */

#include <stdbool.h>
#include <stdint.h>

/** Initializes the onboard status LED PWM output to off. */
int Strip_statusLedInit(void);
/** Updates the status LED blink pattern based on IP availability. */
int Strip_statusLedUpdate(int64_t nowMs, bool hasIp);

#endif
