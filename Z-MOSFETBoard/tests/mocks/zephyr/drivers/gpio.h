#ifndef TEST_ZEPHYR_GPIO_H
#define TEST_ZEPHYR_GPIO_H

#include <stdbool.h>

struct gpio_dt_spec
{
    unsigned int pin;
};

#define GPIO_DT_SPEC_GET(node, property) { 0 }
#define GPIO_OUTPUT_INACTIVE 0
#define ARRAY_SIZE(array) (sizeof(array) / sizeof((array)[0]))

bool gpio_is_ready_dt(const struct gpio_dt_spec *spec);
int gpio_pin_configure_dt(const struct gpio_dt_spec *spec, int flags);

#endif
