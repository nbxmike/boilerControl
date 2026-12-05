#ifndef ROUTER_DISPLAY_H
#define ROUTER_DISPLAY_H

#include <stdint.h>

#include "app.h"
#include "router.h"

#define STATUS_DISPLAY_LINES 4
#define STATUS_DISPLAY_LINE_SIZE 20

void display_frame(enum zone_mode mode, unsigned int digit, int64_t uptime_ms,
		   uint8_t *select, uint8_t *segments);
void status_display_format(const struct app_network_status *network,
			   const enum zone_mode modes[ROUTER_ZONE_COUNT],
			   char lines[STATUS_DISPLAY_LINES][STATUS_DISPLAY_LINE_SIZE]);
void status_display_thread(void *p1, void *p2, void *p3);

#endif
