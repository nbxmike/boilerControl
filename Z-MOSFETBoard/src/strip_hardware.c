#include "strip_hardware.h"
#include "board_pins.h"

#include <zephyr/drivers/gpio.h>
#include <zephyr/drivers/pwm.h>
#include <zephyr/logging/log.h>
#include <errno.h>

LOG_MODULE_REGISTER(strip_hardware, LOG_LEVEL_INF);

static const struct pwm_dt_spec warmOutput = PWM_DT_SPEC_GET(DT_NODELABEL(warm_output)); /**< Warm gate PWM. */
static const struct pwm_dt_spec coolOutput = PWM_DT_SPEC_GET(DT_NODELABEL(cool_output)); /**< Cool gate PWM. */
static const struct gpio_dt_spec unusedOutputs[] = /**< Unused gates explicitly configured inactive. */
    {
        GPIO_DT_SPEC_GET(DT_NODELABEL(unused_output_3), gpios),
        GPIO_DT_SPEC_GET(DT_NODELABEL(unused_output_4), gpios),
    };
static bool hardwareReady; /**< Both active channels and unused gates have initialized successfully. */
static Strip_pwm_t appliedPulses;
static Strip_fade_t outputFade;
static bool fading;

BUILD_ASSERT((ARRAY_SIZE(unusedOutputs) + STRIP_ACTIVE_OUTPUT_COUNT) == STRIP_NUMBER_OF_MOSFETS,
             "X4 gate mapping is incomplete");
BUILD_ASSERT(STRIP_WARM_GPIO != STRIP_COOL_GPIO, "White channels must use different GPIOs");
BUILD_ASSERT((STRIP_UNUSED_3_GPIO != STRIP_UNUSED_4_GPIO) && (STRIP_WARM_GPIO != STRIP_UNUSED_3_GPIO) &&
                 (STRIP_WARM_GPIO != STRIP_UNUSED_4_GPIO) && (STRIP_COOL_GPIO != STRIP_UNUSED_3_GPIO) &&
                 (STRIP_COOL_GPIO != STRIP_UNUSED_4_GPIO),
             "Unused outputs must not share GPIOs");
BUILD_ASSERT((STRIP_WARM_CHANNEL < STRIP_LEDC_LOW_SPEED_CHANNELS) &&
                 (STRIP_COOL_CHANNEL < STRIP_LEDC_LOW_SPEED_CHANNELS) && (STRIP_WARM_CHANNEL != STRIP_COOL_CHANNEL),
             "Use distinct low-speed LEDC channels");
BUILD_ASSERT((STRIP_STATUS_LED_CHANNEL < STRIP_LEDC_LOW_SPEED_CHANNELS) &&
                 (STRIP_STATUS_LED_CHANNEL != STRIP_WARM_CHANNEL) &&
                 (STRIP_STATUS_LED_CHANNEL != STRIP_COOL_CHANNEL),
             "Status LED needs a distinct low-speed LEDC channel");
BUILD_ASSERT((STRIP_STATUS_LED_GPIO != STRIP_WARM_GPIO) && (STRIP_STATUS_LED_GPIO != STRIP_COOL_GPIO) &&
                 (STRIP_STATUS_LED_GPIO != STRIP_UNUSED_3_GPIO) && (STRIP_STATUS_LED_GPIO != STRIP_UNUSED_4_GPIO),
             "Status LED must not share a MOSFET GPIO");

/* Try both off operations even when one fails; never leave the second channel unattempted. */
static int outputsOff(void)
{
    int warmResult = pwm_set_dt(&warmOutput, warmOutput.period, 0); /**< Warm gate shutdown result. */
    int coolResult = pwm_set_dt(&coolOutput, coolOutput.period, 0); /**< Cool gate shutdown result. */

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
        LOG_ERR("LEDC controller is not ready");
        return -ENODEV;
    }
    result = outputsOff();
    if (result < 0)
    {
        return result;
    }
    for (size_t i = 0; i < ARRAY_SIZE(unusedOutputs); ++i) /**< Unused gate initialization index. */
    {
        if (!gpio_is_ready_dt(&unusedOutputs[i]))
        {
            LOG_ERR("Unused gate GPIO device is not ready");
            return -ENODEV;
        }
        result = gpio_pin_configure_dt(&unusedOutputs[i], GPIO_OUTPUT_INACTIVE);
        if (result < 0)
        {
            LOG_ERR("Unused gate initialization failed: %d", result);
            return result;
        }
    }
    hardwareReady = true;
    return 0;
}

static int applyPwm(Strip_pwm_t pulses)
{
    int result = 0; /**< PWM driver result. */

    if (!hardwareReady)
    {
        return -ENODEV;
    }
    /* Reduce the decreasing channel first to avoid a transient total-duty overshoot when mixing. */
    if (pulses.warmNs <= appliedPulses.warmNs)
    {
        result = pwm_set_dt(&warmOutput, warmOutput.period, pulses.warmNs);
        if (result == 0)
        {
            result = pwm_set_dt(&coolOutput, coolOutput.period, pulses.coolNs);
        }
    }
    else
    {
        result = pwm_set_dt(&coolOutput, coolOutput.period, pulses.coolNs);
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
