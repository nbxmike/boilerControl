#include <errno.h>
#include <stdio.h>
#include <string.h>

#include "display.h"

static const char *status_mode_name(enum zone_mode mode)
{
	switch (mode) {
	case ZONE_BYPASS: return "byp";
	case ZONE_ON: return "on";
	case ZONE_OFF: return "off";
	default: return "?";
	}
}

void status_display_format(const struct app_network_status *network,
			   const enum zone_mode modes[ROUTER_ZONE_COUNT],
			   char lines[STATUS_DISPLAY_LINES][STATUS_DISPLAY_LINE_SIZE])
{
	if (network->wifi_up) {
		snprintf(lines[0], STATUS_DISPLAY_LINE_SIZE, "%u.%u.%u.%u",
			 (unsigned int)network->ipv4[0], (unsigned int)network->ipv4[1],
			 (unsigned int)network->ipv4[2], (unsigned int)network->ipv4[3]);
	} else {
		snprintf(lines[0], STATUS_DISPLAY_LINE_SIZE, "Wi-Fi Down");
	}
	snprintf(lines[1], STATUS_DISPLAY_LINE_SIZE, "MQTT %s",
		 network->wifi_up && network->mqtt_up ? "Up" : "Down");
	snprintf(lines[2], STATUS_DISPLAY_LINE_SIZE, "Z1:%s Z2:%s",
		 status_mode_name(modes[0]), status_mode_name(modes[1]));
	snprintf(lines[3], STATUS_DISPLAY_LINE_SIZE, "Z3:%s Z4:%s",
		 status_mode_name(modes[2]), status_mode_name(modes[3]));
}

int status_display_fit_horizontal_offset(
	const char lines[STATUS_DISPLAY_LINES][STATUS_DISPLAY_LINE_SIZE],
	unsigned int proposed_offset)
{
	size_t max_width = 0;

	for (unsigned int row = 0; row < STATUS_DISPLAY_LINES; ++row) {
		const size_t length = strlen(lines[row]);
		const size_t width = length == 0 ? 0 :
			(length - 1) * STATUS_DISPLAY_CHARACTER_ADVANCE + STATUS_DISPLAY_FONT_WIDTH;

		if (width > max_width) {
			max_width = width;
		}
	}
	if (max_width > STATUS_DISPLAY_WIDTH) {
		return -ENOSPC;
	}
	return proposed_offset > STATUS_DISPLAY_WIDTH - max_width ? 0 : (int)proposed_offset;
}

void display_frame(enum zone_mode mode, unsigned int digit, int64_t uptime_ms,
		   uint8_t *select, uint8_t *segments)
{
	*select = (uint8_t)~(1U << digit);
	if (uptime_ms % 25000 < 5000) {
		*segments = 0x40;
	} else {
		switch (mode) {
		case ZONE_ON:
			*segments = 0x06;
			break;
		case ZONE_OFF:
			*segments = 0x3f;
			break;
		case ZONE_BYPASS:
		default:
			*segments = 0x7c;
			break;
		}
	}
}
