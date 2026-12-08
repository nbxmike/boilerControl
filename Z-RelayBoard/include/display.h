#ifndef ROUTER_DISPLAY_H
#define ROUTER_DISPLAY_H

#include <stdint.h>

#include "app.h"
#include "router.h"

#define STATUS_DISPLAY_LINES 4
#define STATUS_DISPLAY_LINE_SIZE 20
#define STATUS_DISPLAY_WIDTH 128
#define STATUS_DISPLAY_FONT_WIDTH 5
#define STATUS_DISPLAY_FONT_HEIGHT 7
#define STATUS_DISPLAY_KERNING 1
#define STATUS_DISPLAY_CHARACTER_ADVANCE (STATUS_DISPLAY_FONT_WIDTH + STATUS_DISPLAY_KERNING)

void display_frame(enum zone_mode mode, unsigned int digit, int64_t uptime_ms,
		   uint8_t *select, uint8_t *segments);
void status_display_format(const struct app_network_status *network,
			   const enum zone_mode modes[ROUTER_ZONE_COUNT],
			   char lines[STATUS_DISPLAY_LINES][STATUS_DISPLAY_LINE_SIZE]);
int status_display_fit_horizontal_offset(
	const char lines[STATUS_DISPLAY_LINES][STATUS_DISPLAY_LINE_SIZE],
	unsigned int proposed_offset);
void status_display_thread(void *p1, void *p2, void *p3);

#endif
