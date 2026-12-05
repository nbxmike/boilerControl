#ifndef THERMOSTAT_APP_H
#define THERMOSTAT_APP_H

#include "router.h"

struct app_network_status {
	bool wifi_up;
	bool mqtt_up;
	uint8_t ipv4[4];
};

int app_set_zone(unsigned int zone, enum zone_mode mode);
enum zone_mode app_zone_mode(unsigned int zone);
void app_zone_modes(enum zone_mode modes[ROUTER_ZONE_COUNT]);
struct app_network_status app_network_status(void);
void app_run_network(void);

#endif
