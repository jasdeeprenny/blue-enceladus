#ifndef GNSS_THREAD_H
#define GNSS_THREAD_H

#include <stdint.h>
#include <stdbool.h>

typedef struct {
    bool base_locked;

    int32_t lat_e7;      // decimal degrees * 1e7
    int32_t lon_e7;      // decimal degrees * 1e7
    int32_t alt_mm;      // altitude in mm
} gnss_base_snapshot_t;

bool gnss_base_is_locked(void);
void gnss_get_base_snapshot(gnss_base_snapshot_t *out);
void gnss_reset_base_lock(void);

typedef struct {
    bool locked;

    int32_t latitude_e7;
    int32_t longitude_e7;

    float geofence_radius_m;
    float warning_radius_m;

    float danger_lookahead_s;
    float warning_lookahead_s;
} BaseLocation;
extern BaseLocation base_location;

#endif