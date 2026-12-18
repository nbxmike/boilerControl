#ifndef STRIP_STATUS_DISPLAY_H
#define STRIP_STATUS_DISPLAY_H /* Prevent repeated inclusion. */

#include <stdbool.h>
#include <stdint.h>

#define STRIP_DISPLAY_IP_CAPACITY 16 /* IPv4 text buffer including its terminator. */

typedef struct
{
    char ipAddress[STRIP_DISPLAY_IP_CAPACITY];
    bool mqttUp;
    bool power;
    uint16_t brightness;
    uint16_t mireds;
} Strip_display_state_t;

/** Initializes the OLED framebuffer and text rendering configuration. */
int Strip_statusDisplayInit(void);
/** Draws changed or periodically refreshed network and light status. */
int Strip_statusDisplayUpdate(const Strip_display_state_t *state);

#endif
