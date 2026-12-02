#include "strip_hardware.h"
#include "board_pins.h"

#include <zephyr/drivers/pwm.h>
#include <zephyr/logging/log.h>
#include <errno.h>

LOG_MODULE_REGISTER(strip_hardware, LOG_LEVEL_INF);

static const struct pwm_dt_spec warmOutput = PWM_DT_SPEC_GET(DT_NODELABEL(warm_output)); /**< Warm bridge IN PWM. */
static const struct pwm_dt_spec coolOutput = PWM_DT_SPEC_GET(DT_NODELABEL(cool_output)); /**< Cool bridge IN PWM. */
static bool hardwareReady; /**< Both active channels have initialized successfully. */

BUILD_ASSERT(STRIP_WARM_GPIO != STRIP_COOL_GPIO, "Bridge inputs must use different GPIOs");
BUILD_ASSERT((STRIP_WARM_CHANNEL < STRIP_MCPWM_OUTPUT_CHANNELS) &&
                 (STRIP_COOL_CHANNEL < STRIP_MCPWM_OUTPUT_CHANNELS) && (STRIP_WARM_CHANNEL != STRIP_COOL_CHANNEL),
             "Use distinct MCPWM generator outputs");

/* Try both off operations even when one fails; never leave the second channel unattempted. */
static int outputsOff(void)
{
    int warmResult = pwm_set_dt(&warmOutput, warmOutput.period, 0); /**< Warm IN low drives its bridge low. */
    int coolResult = pwm_set_dt(&coolOutput, coolOutput.period, coolOutput.period); /**< Inverted cool IN low. */

    if ((warmResult < 0) || (coolResult < 0))
    {
        LOG_ERR("PWM shutdown failed: warm=%d cool=%d", warmResult, coolResult);
    }
    return (warmResult < 0) ? warmResult : coolResult;
}

int Strip_hardwareInit(void)
{
    int result = 0; /**< Device initialization status. */

    if (!pwm_is_ready_dt(&warmOutput) || !pwm_is_ready_dt(&coolOutput))
    {
        LOG_ERR("MCPWM controller is not ready");
        return -ENODEV;
    }
    result = outputsOff();
    if (result < 0)
    {
        return result;
    }
    hardwareReady = true;
    return 0;
}

int Strip_hardwareApply(const Strip_state_t *state) /**< Validated light settings. */
{
    Strip_pwm_t pulses = { 0 }; /**< Requested warm/cool pulse widths. */
    uint32_t coolInputPulseNs = 0; /**< Inverted input duty producing a trailing cool pulse. */
    int result = 0; /**< PWM driver result. */

    if (!hardwareReady || (state == NULL))
    {
        return -ENODEV;
    }
    if ((state->brightness < STRIP_BRIGHTNESS_MIN) || (state->brightness > STRIP_BRIGHTNESS_MAX) ||
        (state->colorTemp < STRIP_COLOR_TEMP_MIN) || (state->colorTemp > STRIP_COLOR_TEMP_MAX))
    {
        LOG_ERR("Invalid CCT state supplied to PWM hardware");
        return -EINVAL;
    }
    pulses = Strip_computePwm(state, warmOutput.period);
    /* The inverted MCPWM pulse is low first; complement its width to put cool high at frame end. */
    coolInputPulseNs = coolOutput.period - pulses.coolNs;
    /* Shrink warm first when it falls; otherwise update cool before warm can grow. */
    static uint32_t previousWarmNs; /**< Last successful warm pulse for safe update ordering. */
    if (pulses.warmNs <= previousWarmNs)
    {
        result = pwm_set_dt(&warmOutput, warmOutput.period, pulses.warmNs);
        if (result == 0)
        {
            result = pwm_set_dt(&coolOutput, coolOutput.period, coolInputPulseNs);
        }
    }
    else
    {
        result = pwm_set_dt(&coolOutput, coolOutput.period, coolInputPulseNs);
        if (result == 0)
        {
            result = pwm_set_dt(&warmOutput, warmOutput.period, pulses.warmNs);
        }
    }
    if (result < 0)
    {
        LOG_ERR("PWM update failed: %d; disabling both white channels", result);
        int shutdownResult = outputsOff(); /**< Emergency shutdown result. */
        hardwareReady = false;
        if (shutdownResult < 0)
        {
            LOG_ERR("Hardware fault requires inspection before restart");
        }
        return result;
    }
    previousWarmNs = pulses.warmNs;
    return 0;
}
