#include "status_led.h"
#include "board_pins.h"

#include <zephyr/drivers/pwm.h>
#include <zephyr/logging/log.h>
#include <errno.h>

LOG_MODULE_REGISTER(status_led, LOG_LEVEL_INF);

#define STRIP_STATUS_LED_NO_IP_TOGGLE_MS 250
#define STRIP_STATUS_LED_HAS_IP_TOGGLE_MS 500

BUILD_ASSERT((STRIP_STATUS_LED_DUTY_PERCENT >= 0) && (STRIP_STATUS_LED_DUTY_PERCENT <= 100),
             "Status LED duty must be between 0 and 100 percent");

static const struct pwm_dt_spec statusLed = PWM_DT_SPEC_GET(DT_NODELABEL(status_led));
static bool statusLedOn;
static bool statusLedHasIp;
static int64_t nextStatusLedToggleMs;

int Strip_statusLedInit(void)
{
    int result;

    if (!pwm_is_ready_dt(&statusLed))
    {
        LOG_ERR("Onboard status LED PWM is not ready");
        return -ENODEV;
    }
    result = pwm_set_pulse_dt(&statusLed, 0);
    if (result < 0)
    {
        LOG_ERR("Onboard status LED initialization failed: %d", result);
    }
    return result;
}

int Strip_statusLedUpdate(int64_t nowMs, bool hasIp)
{
    const int toggleMs = hasIp ? STRIP_STATUS_LED_HAS_IP_TOGGLE_MS : STRIP_STATUS_LED_NO_IP_TOGGLE_MS;
    int result;

    if (hasIp != statusLedHasIp)
    {
        statusLedHasIp = hasIp;
        nextStatusLedToggleMs = 0;
    }
    if (nowMs < nextStatusLedToggleMs)
    {
        return 0;
    }
    const uint32_t pulse =
        statusLedOn ? 0 : (uint32_t)(((uint64_t)statusLed.period * STRIP_STATUS_LED_DUTY_PERCENT) / 100U);
    result = pwm_set_pulse_dt(&statusLed, pulse);
    if (result < 0)
    {
        LOG_ERR("Onboard status LED update failed: %d", result);
        return result;
    }
    statusLedOn = !statusLedOn;
    nextStatusLedToggleMs = nowMs + toggleMs;
    return 0;
}
