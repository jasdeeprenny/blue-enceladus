/*
 * common.h
 *
 * Shared types, queue declarations, and configuration constants
 * for the M5Core2 actuator node.
 */

#ifndef COMMON_H
#define COMMON_H

#include <stdint.h>
#include <zephyr/kernel.h>

/* String buffer lengths */

#define AIRCRAFT_HEX_ID_STR_LEN 9
#define AIRCRAFT_CALLSIGN_LEN   10
#define RISK_LEVEL_LEN          8   /* fits "safe\0", "warning\0", "danger\0" */

#define COMMAND_VALUE_STR_LEN   16

/* Message queue depths */
#define ACTUATOR_COMMAND_QUEUE_LEN  8
#define RISK_QUEUE_LEN              8

/* Risk levels */
#define RISK_LEVEL_SAFE     1
#define RISK_LEVEL_WARNING  2
#define RISK_LEVEL_DANGER   3

struct display_command {
	char hex_id[AIRCRAFT_HEX_ID_STR_LEN];
	char callsign[AIRCRAFT_CALLSIGN_LEN];
	char risk[RISK_LEVEL_LEN];

	char distance_m[COMMAND_VALUE_STR_LEN];
	char bearing_deg[COMMAND_VALUE_STR_LEN];
	char cpa_distance_m[COMMAND_VALUE_STR_LEN];
	char cpa_time_s[COMMAND_VALUE_STR_LEN];

	char latitude[COMMAND_VALUE_STR_LEN];
	char longitude[COMMAND_VALUE_STR_LEN];
	char altitude_m[COMMAND_VALUE_STR_LEN];
	char speed_kts[COMMAND_VALUE_STR_LEN];
};

/* main → display/speaker/vibrator threads: full decoded command */
extern struct k_msgq display_command_queue;

/* main → speaker/vibrator threads: pre-computed risk level (uint32_t) */
extern struct k_msgq vibrator_risk_queue;

extern struct k_msgq speaker_risk_queue;

#endif /* COMMON_H */