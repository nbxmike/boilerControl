#include "strip_hardware.h"
#include "board_pins.h"

#include <zephyr/drivers/pwm.h>
#include <zephyr/logging/log.h>
#include <errno.h>

LOG_MODULE_REGISTER(strip_hardware, LOG_LEVEL_INF);

static const struct pwm_dt_spec warmOutput = PWM_DT_SPEC_GET(DT_NODELABEL(warm_output)); /**< Warm bridge IN PWM. */
static const struct pwm_dt_spec coolOutput = PWM_DT_SPEC_GET(DT_NODELABEL(cool_output)); /**< Cool bridge IN PWM. */
static bool hardwareReady; /**< Both active channels have initialized successfully. */
static Strip_pwm_t appliedPulses;
static Strip_fade_t outputFade;
static bool fading;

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

    hardwareReady = false;
    fading = false;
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
    appliedPulses = (Strip_pwm_t){ 0 };
    return 0;
}

static int applyPwm(Strip_pwm_t pulses)
{
    uint32_t coolInputPulseNs = 0; /**< Inverted input duty producing a trailing cool pulse. */
    int result = 0; /**< PWM driver result. */

    if (!hardwareReady)
    {
        return -ENODEV;
    }
    /* The inverted MCPWM pulse is low first; complement its width to put cool high at frame end. */
    coolInputPulseNs = coolOutput.period - pulses.coolNs;
    /* Shrink warm first when it falls; otherwise update cool before warm can grow. */
    if (pulses.warmNs <= appliedPulses.warmNs)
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
        fading = false;
        if (shutdownResult < 0)
        {
            LOG_ERR("Hardware fault requires inspection before restart");
        }
        return result;
    }
    appliedPulses = pulses;
    return 0;
}

int Strip_hardwareTransition(const Strip_state_t *state, uint32_t durationMs, int64_t nowMs)
{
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
    outputFade.start = appliedPulses;
    outputFade.target = Strip_computePwm(state, warmOutput.period);
    outputFade.startedMs = nowMs;
    outputFade.durationMs = durationMs;
    fading = durationMs != 0;
    return applyPwm(Strip_fadePwm(&outputFade, nowMs));
}

int Strip_hardwareApply(const Strip_state_t *state)
{
    return Strip_hardwareTransition(state, 0, 0);
}

int Strip_hardwareUpdate(int64_t nowMs)
{
    if (!hardwareReady)
    {
        return -ENODEV;
    }
    if (!fading)
    {
        return 0;
    }
    if ((nowMs - outputFade.startedMs) >= outputFade.durationMs)
    {
        fading = false;
    }
    return applyPwm(Strip_fadePwm(&outputFade, nowMs));
}
