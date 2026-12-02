#ifndef STRIP_STATUS_DISPLAY_H
#define STRIP_STATUS_DISPLAY_H

#include <stdbool.h>
#include <stdint.h>

#define STRIP_DISPLAY_IP_CAPACITY 16

typedef struct
{
    char ipAddress[STRIP_DISPLAY_IP_CAPACITY];
    bool mqttUp;
    bool power;
    uint16_t brightness;
    uint16_t mireds;
} Strip_display_state_t;

int Strip_statusDisplayInit(void);
int Strip_statusDisplayUpdate(const Strip_display_state_t *state);

#endif
