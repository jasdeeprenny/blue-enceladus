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

#define RISK_LEVEL_LEN	8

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

// {"hex", 
// "callsign", 
// "risk_level", 
// "distance", 
// "bearing", 
// "cpa_distance", 
// "cpa_time", 
// "latitude", 
// "longitude", 
// "altitude", 
// "speed"}

/* Command sent to the actuator over MQTT */

typedef struct {
    uint32_t hex_id;
    char callsign[AIRCRAFT_CALLSIGN_LEN];
    char risk[RISK_LEVEL_LEN];

    int32_t distance_m_x10;
    int32_t bearing_deg_x10;
    int32_t cpa_distance_m_x10;
    int32_t cpa_time_s_x10;

    int32_t latitude_e7;
    int32_t longitude_e7;

    int32_t altitude_m_x10;
    uint16_t speed_kt_x10;
} display_cmd;

/* main → compute thread: decoded ADS-B frames */
extern struct k_msgq compute_queue;

/* compute thread → main: commands ready for MQTT publish */
extern struct k_msgq actuator_command_queue;

extern struct k_msgq dashboard_command_queue;

#endif /* COMMON_H */