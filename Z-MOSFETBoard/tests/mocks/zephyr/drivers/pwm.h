#ifndef TEST_ZEPHYR_PWM_H
#define TEST_ZEPHYR_PWM_H

#include <stdbool.h>
#include <stdint.h>

struct pwm_dt_spec
{
    uint32_t period;
};

#define DT_NODELABEL(name) 0
#define PWM_DT_SPEC_GET(node) { STRIP_PWM_PERIOD_NS }
#define BUILD_ASSERT(condition, message) _Static_assert(condition, message)

bool pwm_is_ready_dt(const struct pwm_dt_spec *spec);
int pwm_set_pulse_dt(const struct pwm_dt_spec *spec, uint32_t pulse);

#endif
