/*
 * common.h
 *
 * Shared types, queue declarations, and configuration constants.
 */

#ifndef COMMON_H
#define COMMON_H

#include <stdint.h>
#include <zephyr/kernel.h>

/* String buffer lengths */
#define ADSB_HEX_LEN        10
#define ADSB_CALLSIGN_LEN   10
#define RISK_STR_LEN        8

/* Message queue depths */
#define COMPUTE_QUEUE_LEN           8
#define ACTUATOR_COMMAND_QUEUE_LEN  8

/* ADS-B aircraft state received over MQTT */
struct adsb_aircraft_data {
	char    hex[ADSB_HEX_LEN];
	char    callsign[ADSB_CALLSIGN_LEN];
	int32_t altitude;
	int32_t speed;
	float   latitude;
	float   longitude;
	int32_t track;
};

#define AIRCRAFT_JSON_MAX_LEN           256
typedef struct {
    char payload[AIRCRAFT_JSON_MAX_LEN];
    size_t len;
    uint32_t rx_time_ms;
} AircraftJsonQueueItem;


#define AIRCRAFT_CALLSIGN_LEN   9   // 8 chars + '\0'

typedef struct {
    uint32_t hex_id;

    char callsign[AIRCRAFT_CALLSIGN_LEN];

    int32_t latitude_e7;
    int32_t longitude_e7;
    int32_t altitude_ft;

    uint16_t speed_kt_x10;
    uint16_t track_deg_x10;

    uint32_t valid_flags;
} AircraftTelemetryMsg;


/* Command sent to the actuator over MQTT */
struct actuator_command {
	char    target_hex[ADSB_HEX_LEN];
	char    risk[RISK_STR_LEN];   /* "high", "medium", or "low" */
	int32_t track;
};

/* main → compute thread: decoded ADS-B frames */
extern struct k_msgq compute_queue;

/* compute thread → main: commands ready for MQTT publish */
extern struct k_msgq actuator_command_queue;

#endif /* COMMON_H */