#ifndef STRIP_HARDWARE_H /* Hardware PWM API. */
#define STRIP_HARDWARE_H /* Prevent repeated inclusion. */

#include "strip_control.h"

/* Initialize both bridge inputs inactive before starting networking. */
int Strip_hardwareInit(void);

/* Apply a validated state; a PWM failure forces both channels off and returns an error. */
int Strip_hardwareApply(const Strip_state_t *state); /**< Candidate light settings to apply. */

int Strip_hardwareTransition(const Strip_state_t *state, uint32_t durationMs, int64_t nowMs);
int Strip_hardwareUpdate(int64_t nowMs);

#endif
