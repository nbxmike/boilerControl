#ifndef STRIP_HARDWARE_H /* Hardware PWM API. */
#define STRIP_HARDWARE_H /* Prevent repeated inclusion. */

#include "strip_control.h"

/** Initializes both PWM outputs and unused gates inactive before networking starts. */
int Strip_hardwareInit(void);

/** Applies candidate light settings immediately and reports PWM failures. */
int Strip_hardwareApply(const Strip_state_t *state);

/** Starts a fade from the last applied frame, replacing any current transition. */
int Strip_hardwareTransition(const Strip_state_t *state, uint32_t durationMs, int64_t nowMs);
/** Advances an active PWM fade and handles failed output updates. */
void Strip_hardwareUpdate(int64_t nowMs);

#endif
