#ifndef AIRCRAFT_TRACKING_H
#define AIRCRAFT_TRACKING_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#define MAX_TRACKED_AIRCRAFT    16
#define AIRCRAFT_CALLSIGN_LEN   9   // 8 chars + '\0'

#define AIRCRAFT_VALID_CALLSIGN (1u << 0)
#define AIRCRAFT_VALID_POSITION (1u << 1)
#define AIRCRAFT_VALID_ALTITUDE  (1u << 2)
#define AIRCRAFT_VALID_SPEED     (1u << 3)
#define AIRCRAFT_VALID_TRACK     (1u << 4)
#define AIRCRAFT_VALID_VELOCITY  (AIRCRAFT_VALID_SPEED | AIRCRAFT_VALID_TRACK)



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

typedef struct {
    bool in_use;

    uint32_t hex_id;
    char callsign[AIRCRAFT_CALLSIGN_LEN];

    int32_t latitude_e7;
    int32_t longitude_e7;
    int32_t altitude_ft;

    uint16_t speed_kt_x10;
    uint16_t track_deg_x10;

    uint32_t valid_flags;

    uint32_t first_seen_ms;
    uint32_t last_seen_ms;
    uint32_t last_position_ms;
    uint32_t last_velocity_ms;
    uint32_t last_altitude_ms;

    uint32_t update_count;
} AircraftTrack;

typedef struct {
    AircraftTrack tracks[MAX_TRACKED_AIRCRAFT];
    uint8_t count;
} AircraftTrackingTable;

void aircraft_tracking_init(void);
int aircraft_tracking_update(const AircraftTelemetryMsg *msg, uint32_t now_ms);

extern struct k_mutex aircraft_tracking_table_mutex;
extern AircraftTrackingTable aircraft_tracking_table;

#endif