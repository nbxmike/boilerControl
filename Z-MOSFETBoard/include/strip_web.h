#ifndef STRIP_WEB_H
#define STRIP_WEB_H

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

int Strip_webStart(void);
void Strip_webSetStatus(const Strip_web_status_t *status);
bool Strip_webTakeCommand(Strip_web_command_t *command);
void Strip_webCompleteCommand(uint32_t id, int result);

#endif
