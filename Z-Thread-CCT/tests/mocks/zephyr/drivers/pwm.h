#ifndef TEST_ZEPHYR_PWM_H
#define TEST_ZEPHYR_PWM_H

#include <stdbool.h>
#include <stdint.h>

struct pwm_dt_spec
{
    uint32_t period;
    unsigned int channel;
};

enum
{
    TEST_NODE_warm_output,
    TEST_NODE_cool_output,
    TEST_NODE_status_led,
};

#define DT_NODELABEL(name) TEST_NODE_##name
#define PWM_DT_SPEC_GET(node) { STRIP_PWM_PERIOD_NS, node }
#define BUILD_ASSERT(condition, message) _Static_assert(condition, message)

bool pwm_is_ready_dt(const struct pwm_dt_spec *spec);
int pwm_set_pulse_dt(const struct pwm_dt_spec *spec, uint32_t pulse);
int pwm_set_dt(const struct pwm_dt_spec *spec, uint32_t period, uint32_t pulse);

#endif
