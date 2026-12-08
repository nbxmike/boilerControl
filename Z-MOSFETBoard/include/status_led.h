#ifndef STRIP_STATUS_LED_H
#define STRIP_STATUS_LED_H

#include <stdbool.h>
#include <stdint.h>

int Strip_statusLedInit(void);
int Strip_statusLedUpdate(int64_t nowMs, bool hasIp);

#endif
