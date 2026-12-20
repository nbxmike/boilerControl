#ifndef STRIP_LIGHT_H
#define STRIP_LIGHT_H

#include "strip_control.h"

typedef struct
{
    Strip_state_t state;
    uint32_t revision;
    uint32_t manualRevision[Strip_fieldCount];
    int64_t manualTouchedMs[Strip_fieldCount];
} Strip_light_status_t;

/** Initializes all outputs inactive before configuration validation. */
int Strip_lightInit(void);
/** Applies startup settings and starts the sole runtime output owner. */
void Strip_lightStart(void);
/** Copies the accepted target and manual-field change counters. */
void Strip_lightGetStatus(Strip_light_status_t *status);
/** Queues a web command without waiting for hardware or network operations. */
int Strip_lightSubmitWeb(uint32_t id, const Strip_state_t *state);
/** Single MQTT caller: waits at most five seconds for setup, not fade completion.
 * A timeout does not cancel a hardware operation already in progress.
 */
int Strip_lightExecuteMqtt(const char *canonical, const char *payload, size_t length,
                          Strip_light_status_t *status, bool *rejected);
/** Updates the network indication consumed by the light thread. */
void Strip_lightSetNetworkReady(bool ready);

#endif
