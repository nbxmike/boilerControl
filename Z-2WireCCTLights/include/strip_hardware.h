#ifndef STRIP_HARDWARE_H /* Hardware PWM API. */
#define STRIP_HARDWARE_H /* Prevent repeated inclusion. */

#include "strip_control.h"

/* Initialize both PWM outputs and both unused gates inactive before starting networking. */
int Strip_hardwareInit(void);

/* Apply a validated state; a PWM failure forces both channels off and returns an error. */
int Strip_hardwareApply(const Strip_state_t *state); /**< Candidate light settings to apply. */

#endif
