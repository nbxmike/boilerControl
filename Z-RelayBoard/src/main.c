#include <errno.h>

#include <zephyr/drivers/gpio.h>
#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>
#include <zephyr/sys/reboot.h>

#include "app.h"
#include "display.h"

LOG_MODULE_REGISTER(es32a08, LOG_LEVEL_INF);

#define USER_NODE DT_PATH(zephyr_user)

static const struct gpio_dt_spec data = GPIO_DT_SPEC_GET(USER_NODE, shift_data_gpios);
static const struct gpio_dt_spec clock_pin = GPIO_DT_SPEC_GET(USER_NODE, shift_clock_gpios);
static const struct gpio_dt_spec latch = GPIO_DT_SPEC_GET(USER_NODE, shift_latch_gpios);
static const struct gpio_dt_spec enable = GPIO_DT_SPEC_GET(USER_NODE, shift_enable_gpios);
static struct router router;
static uint8_t relay_bits;
K_MUTEX_DEFINE(output_lock);
K_THREAD_STACK_DEFINE(display_stack, 2048);
static struct k_thread display_thread;
K_THREAD_STACK_DEFINE(status_display_stack, 3072);
static struct k_thread status_display_worker;

static int shift_byte(uint8_t value)
{
	for (int bit = 7; bit >= 0; --bit) {
		int result = gpio_pin_set_dt(&data, (value >> bit) & 1);

		if (result == 0) {
			result = gpio_pin_set_dt(&clock_pin, 1);
		}
		if (result == 0) {
			result = gpio_pin_set_dt(&clock_pin, 0);
		}
		if (result < 0) {
			return result;
		}
	}
	return 0;
}

static int write_frame(uint8_t relays, uint8_t select, uint8_t segments)
{
	int result = gpio_pin_set_dt(&latch, 0);

	if (result == 0) {
		result = shift_byte(relays);
	}
	if (result == 0) {
		result = shift_byte(select);
	}
	if (result == 0) {
		result = shift_byte(segments);
	}
	if (result == 0) {
		result = gpio_pin_set_dt(&latch, 1);
	}
	return result;
}

static void output_failure(int error)
{
	LOG_ERR("Shift-register write failed: %d; disabling outputs and rebooting", error);
	int result = gpio_pin_set_dt(&enable, 0);

	if (result < 0) {
		LOG_ERR("Failed to disable shift-register outputs: %d", result);
	}
	sys_reboot(SYS_REBOOT_COLD);
}

static int write_relay(unsigned int relay, bool energized, void *context)
{
	ARG_UNUSED(context);
	uint8_t bit = (uint8_t)(1U << relay);
	uint8_t next = energized ? relay_bits | bit : relay_bits & (uint8_t)~bit;
	int result = write_frame(next, 0xff, 0);

	if (result == 0) {
		relay_bits = next;
	}
	return result;
}

static void settle_relays(unsigned int milliseconds, void *context)
{
	ARG_UNUSED(context);
	k_sleep(K_MSEC(milliseconds));
}

int app_set_zone(unsigned int zone, enum zone_mode mode)
{
	const struct router_io io = {
		.write = write_relay,
		.settle = settle_relays,
	};

	k_mutex_lock(&output_lock, K_FOREVER);
	int result = router_apply(&router, zone, mode, &io);

	if (result < 0) {
		output_failure(result);
	}
	k_mutex_unlock(&output_lock);
	return result;
}

enum zone_mode app_zone_mode(unsigned int zone)
{
	k_mutex_lock(&output_lock, K_FOREVER);
	enum zone_mode mode = router.zones[zone];

	k_mutex_unlock(&output_lock);
	return mode;
}

void app_zone_modes(enum zone_mode modes[ROUTER_ZONE_COUNT])
{
	k_mutex_lock(&output_lock, K_FOREVER);
	for (unsigned int zone = 0; zone < ROUTER_ZONE_COUNT; ++zone) {
		modes[zone] = router.zones[zone];
	}
	k_mutex_unlock(&output_lock);
}

static void refresh_display(void *p1, void *p2, void *p3)
{
	ARG_UNUSED(p1);
	ARG_UNUSED(p2);
	ARG_UNUSED(p3);

	for (;;) {
		for (unsigned int digit = 0; digit < ROUTER_ZONE_COUNT; ++digit) {
			uint8_t select;
			uint8_t segments;

			k_mutex_lock(&output_lock, K_FOREVER);
			display_frame(router.zones[digit], digit, k_uptime_get(), &select, &segments);
			int result = write_frame(relay_bits, select, segments);

			if (result < 0) {
				output_failure(result);
			}
			k_mutex_unlock(&output_lock);
			k_sleep(K_MSEC(5));
		}
	}
}

static int initialize_outputs(void)
{
	const struct gpio_dt_spec *pins[] = {&enable, &data, &clock_pin, &latch};

	for (unsigned int i = 0; i < ARRAY_SIZE(pins); ++i) {
		if (!gpio_is_ready_dt(pins[i])) {
			LOG_ERR("Shift-register GPIO controller is not ready");
			return -ENODEV;
		}
		int result = gpio_pin_configure_dt(pins[i], GPIO_OUTPUT_INACTIVE);

		if (result < 0) {
			LOG_ERR("Shift-register GPIO initialization failed: %d", result);
			return result;
		}
	}
	int result = write_frame(0, 0xff, 0);

	if (result == 0) {
		result = gpio_pin_set_dt(&enable, 1);
	}
	if (result < 0) {
		LOG_ERR("Shift-register initialization failed: %d", result);
	}
	return result;
}

int main(void)
{
	int result = initialize_outputs();

	if (result < 0) {
		return result;
	}
	k_thread_create(&display_thread, display_stack, K_THREAD_STACK_SIZEOF(display_stack),
			refresh_display, NULL, NULL, NULL, 5, 0, K_NO_WAIT);
	k_thread_create(&status_display_worker, status_display_stack,
			K_THREAD_STACK_SIZEOF(status_display_stack),
			status_display_thread, NULL, NULL, NULL, 7, 0, K_NO_WAIT);
	LOG_INF("All four zones initialized in bypass");
	app_run_network();
	return 0;
}
