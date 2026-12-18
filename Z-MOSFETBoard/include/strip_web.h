#ifndef STRIP_WEB_H
#define STRIP_WEB_H /* Prevent repeated inclusion. */

#include "strip_control.h"

typedef struct
{
    char ip[16];
    char mask[16];
    char gateway[16];
    char broker[16];
    char root[STRIP_TOPIC_ROOT_CAPACITY];
    char configuredRoot[STRIP_TOPIC_ROOT_CAPACITY];
    bool configuredRootAvailable;
    char utcJson[32];
    uint16_t port;
    bool mqttUp;
    Strip_state_t light;
    int ntpResult;
    uint32_t completedId;
    int commandResult;
} Strip_web_status_t;

typedef struct
{
    uint32_t id;
    Strip_state_t state;
} Strip_web_command_t;

/** Starts the embedded HTTP service and its registered resources. */
int Strip_webStart(void);
/** Replaces the web status snapshot while preserving the command result. */
void Strip_webSetStatus(const Strip_web_status_t *status);
/** Takes a pending light command without blocking the caller. */
bool Strip_webTakeCommand(Strip_web_command_t *command);
/** Records the completion result for a queued light command. */
void Strip_webCompleteCommand(uint32_t id, int result);

#endif
