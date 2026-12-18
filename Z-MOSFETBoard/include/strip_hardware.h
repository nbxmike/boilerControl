#ifndef STRIP_HARDWARE_H /* Hardware PWM API. */
#define STRIP_HARDWARE_H /* Prevent repeated inclusion. */

#include "strip_control.h"

/* Initialize both PWM outputs and both unused gates inactive before starting networking. */
int Strip_hardwareInit(void);

/* Apply a validated state; a PWM failure returns an error without forcing the channels off. */
int Strip_hardwareApply(const Strip_state_t *state); /**< Candidate light settings to apply. */

/* Start a fade from the last applied PWM frame, replacing any transition in progress. */
int Strip_hardwareTransition(const Strip_state_t *state, uint32_t durationMs, int64_t nowMs);
void Strip_hardwareUpdate(int64_t nowMs);

#endif
