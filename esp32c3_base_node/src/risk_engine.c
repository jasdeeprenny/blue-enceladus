#include <zephyr/kernel.h>
#include <zephyr/sys/printk.h>

#include <string.h>
#include <stdlib.h>
#include <stdio.h>
#include <math.h>
#include <stdint.h>
#include <limits.h>

#include "compute.h"
#include "aircraft_tracking.h"
#include "risk_engine.h"
#include "gnss_thread.h"
#include "common.h"

#define RISK_ENGINE_THREAD_STACK_SIZE   4096
#define RISK_ENGINE_THREAD_PRIORITY     5

#define EARTH_RADIUS_M      6371000.0f
#define DEG_TO_RAD_F        0.017453292519943295f
#define E7_TO_DEG_F         0.0000001f
#define KNOT_TO_MPS_F       0.514444f
#define FT_TO_M_F           0.3048f

#define RISK_MAX_COAST_MS   10000u
#define MIN_CPA_SPEED_MPS 1.0f

#define DISPLAY_INVALID_X10 INT32_MIN


K_SEM_DEFINE(risk_update_sem, 0, 1);

typedef struct {
    uint32_t hex_id;
    char callsign[AIRCRAFT_CALLSIGN_LEN];

    bool position_valid;
    bool velocity_valid;
    bool altitude_valid;

    float east_m;
    float north_m;

    float velocity_east_mps;
    float velocity_north_mps;

    float altitude_m;

    uint32_t position_age_ms;
    uint32_t velocity_age_ms;

} EstimatedAircraftState;

typedef struct {
    bool valid;

    float distance_m;
    float bearing_deg;
} AircraftGeometry;

typedef struct {
    bool valid;

    float time_s;
    float distance_m;

    float cpa_east_m;
    float cpa_north_m;
} AircraftCpa;

void risk_engine_notify_table_update(void) {
    k_sem_give(&risk_update_sem);
}

/**
 * Converts raw ADS-B data (lat/lon + speed/track) stored in AircraftTrackingTable to localised position + velocity
 * for the specified AircraftTrack with respect to the base location.
*/
static void raw_estimate_aircraft_state(const AircraftTrack *track, 
                                const BaseLocation *base,
                                int32_t now_ms, 
                                EstimatedAircraftState *out_state) 
{
    if ((track == NULL) || (base == NULL) || (out_state == NULL)) {
        return;
    }

    memset(out_state, 0, sizeof(*out_state));

    out_state->hex_id = track->hex_id;

    if ((track->valid_flags & AIRCRAFT_VALID_CALLSIGN) != 0) {
        strncpy(out_state->callsign, track->callsign, AIRCRAFT_CALLSIGN_LEN-1);
        out_state->callsign[AIRCRAFT_CALLSIGN_LEN-1] = '\0';
    }

    // convert aircraft lat/lon into local east/north metres relative to base location
    if ((track->valid_flags & AIRCRAFT_VALID_POSITION) != 0) {
        float aircraft_lat_deg = (float)track->latitude_e7 * E7_TO_DEG_F;
        float aircraft_lon_deg = (float)track->longitude_e7 * E7_TO_DEG_F;

        float base_lat_deg = (float)base->latitude_e7 * E7_TO_DEG_F;
        float base_lon_deg = (float)base->longitude_e7 * E7_TO_DEG_F;

        float delta_lat_rad = (aircraft_lat_deg - base_lat_deg) * DEG_TO_RAD_F;
        float delta_lon_rad = (aircraft_lon_deg - base_lon_deg) * DEG_TO_RAD_F;
        float base_lat_rad = base_lat_deg * DEG_TO_RAD_F;

        out_state->north_m = delta_lat_rad * EARTH_RADIUS_M;
        out_state->east_m = delta_lon_rad * EARTH_RADIUS_M * cosf(base_lat_rad);

        out_state->position_valid = true;
        out_state->position_age_ms = now_ms - track->last_position_ms;
    }

    // convert speed/track into north/east velocity
        // 0deg = north; 90deg = east; 180deg = south; 270deg = west
    if ((track->valid_flags & AIRCRAFT_VALID_VELOCITY) == AIRCRAFT_VALID_VELOCITY) {
        float speed_kt = (float)track->speed_kt_x10 / 10.0f;
        float speed_mps = speed_kt * KNOT_TO_MPS_F;

        float track_deg = (float)track->track_deg_x10 / 10.0f;
        float track_rad = track_deg * DEG_TO_RAD_F;

        out_state->velocity_north_mps = speed_mps * cosf(track_rad);
        out_state->velocity_east_mps = speed_mps * sinf(track_rad);

        out_state->velocity_valid = true;
        out_state->velocity_age_ms = now_ms - track->last_velocity_ms;
    }

     // Predict the position forward to "now"
     // This lets the risk engine keep estimating aircraft position between
     // ADS-B packets using constant velocity.
    if (out_state->position_valid && out_state->velocity_valid) {
        if (out_state->position_age_ms <= RISK_MAX_COAST_MS &&
            out_state->velocity_age_ms <= RISK_MAX_COAST_MS) {

            float dt_s = (float)out_state->position_age_ms / 1000.0f;

            out_state->east_m += out_state->velocity_east_mps * dt_s;
            out_state->north_m += out_state->velocity_north_mps * dt_s;
        }
    }

    // convert altitude relative to base location
    if ((track->valid_flags & AIRCRAFT_VALID_ALTITUDE) != 0) {
        out_state->altitude_m = (float)track->altitude_ft * FT_TO_M_F;
        out_state->altitude_valid = true;
    }

    return;
}

/**
 * Calculates the distance and bearing with respect to the base location for the specified AircraftTrack.
*/
static void compute_geometry(const EstimatedAircraftState *state, AircraftGeometry *out_geometry) {

    if ((state == NULL) || (out_geometry == NULL)) {
        return;
    }

    memset(out_geometry, 0, sizeof(*out_geometry));

    if (!state->position_valid) {
        return;
    }

    // compute straight line distance of aircraft
    float east = state->east_m;
    float north = state->north_m;

    out_geometry->distance_m = sqrtf((east *east) + (north * north)); // simple straigh line distance formula

    // compute bearing of aircraft in degrees
    float bearing_rad = atan2f(east, north);
    float bearing_deg = bearing_rad / DEG_TO_RAD_F;

    if (bearing_deg < 0.0f) {   // normalise bearing to be positive
        bearing_deg += 360.0f;
    }

    out_geometry->bearing_deg = bearing_deg;
    out_geometry->valid = true;

    return;
}

static void compute_aircraft_cpa(const EstimatedAircraftState *state, AircraftCpa *out_cpa) {
    if ((state == NULL) || (out_cpa == NULL)) {
        return;
    }

    memset(out_cpa, 0, sizeof(*out_cpa));

    if ((!state->position_valid) || (!state->velocity_valid)) {
        return;
    }

    float px = state->east_m;
    float py = state->north_m;

    float vx = state->velocity_east_mps;
    float vy = state->velocity_north_mps;

    float speed_sq = (vx*vx) + (vy*vy);

    if (speed_sq < (MIN_CPA_SPEED_MPS * MIN_CPA_SPEED_MPS)) return;

    float dot_pv = (px * vx) + (py * vy);

    float t_cpa = -dot_pv / speed_sq;

    // if t_cpa < 0: closest point was in past (aircraft moving away... low risk) = SAFE!
    if (t_cpa < 0.0f) {
        return;
    }

    float cpa_x = px + (vx * t_cpa);
    float cpa_y = py + (vy * t_cpa);

    out_cpa->valid = true;
    out_cpa->time_s = t_cpa;
    out_cpa->cpa_east_m = cpa_x;
    out_cpa->cpa_north_m = cpa_y;
    out_cpa->distance_m = sqrtf((cpa_x * cpa_x) + (cpa_y * cpa_y));
    return;
}

static enum RiskLevel classify_aircraft_risk(const AircraftGeometry *geometry, 
                                        const AircraftCpa *cpa, 
                                        const BaseLocation *base) 
{
    if (geometry == NULL || cpa == NULL || base == NULL) {
        return RISK_LEVEL_SAFE;
    }

    if (!base->locked || !geometry->valid) {
        return RISK_LEVEL_SAFE;
    }

    // danger if aircraft is already within geofence
    if (geometry->distance_m <= base->geofence_radius_m) {
        return RISK_LEVEL_DANGER;
    }

    // danger if aircraft is predicted to enter the geofence soon
    if ((cpa->valid) && 
        (cpa->distance_m <= base->geofence_radius_m) && 
        (cpa->time_s <= base->danger_lookahead_s)) {
        return RISK_LEVEL_DANGER;
    }

    // warning if aircraft is within wider warning geofence radius
    if ((geometry->distance_m <= base->warning_radius_m)) {
        return RISK_LEVEL_WARNING;
    }

    // warning if aircraft is predicted to enter the warning radius
    if ((cpa->valid) && 
        (cpa->distance_m <= base->warning_radius_m) && 
        (cpa->time_s <= base->warning_lookahead_s)) {
        return RISK_LEVEL_WARNING;
    }

    return RISK_LEVEL_SAFE;
}

static const char *risk_level_to_string(enum RiskLevel level)
{
    switch (level) {
    case RISK_LEVEL_SAFE:
        return "SAFE";
    case RISK_LEVEL_WARNING:
        return "WARNING";
    case RISK_LEVEL_DANGER:
        return "DANGER";
    default:
        return "UNKNOWN";
    }
}



static int32_t float_to_x10_i32(float value)
{
    // NaN check without needing math.h / isnan()
    if (value != value) {
        return DISPLAY_INVALID_X10;
    }

    // Clamp before scaling to avoid int32_t overflow
    if (value > ((float)INT32_MAX / 10.0f)) {
        return INT32_MAX;
    }

    if (value < ((float)(INT32_MIN + 1) / 10.0f)) {
        return INT32_MIN + 1;
    }

    float scaled = value * 10.0f;

    // Round to nearest integer
    if (scaled >= 0.0f) {
        return (int32_t)(scaled + 0.5f);
    } else {
        return (int32_t)(scaled - 0.5f);
    }
}

void risk_engine_entry(void *p1, void *p2, void *p3) {
    ARG_UNUSED(p1);
    ARG_UNUSED(p2);
    ARG_UNUSED(p3);

    // do we need to store distance and bearing from base node, cpa, risk classification globally or re-calc for table each time?
    while (1) {     
        // this thread should wake/run risk engine when AircraftTrackingTable has been updated or every 1 second (timeout)
        k_sem_take(&risk_update_sem, K_MSEC(1000));

        uint32_t now_ms = k_uptime_get_32();
        printk("Risk engine running at %u ms\n", now_ms);

        k_mutex_lock(&aircraft_tracking_table_mutex, K_FOREVER);

        // max risk aircraft information (actuator node info)
        enum RiskLevel max_risk_lvl = RISK_LEVEL_SAFE;
        EstimatedAircraftState max_risk_state;
        AircraftGeometry max_risk_geometry;
        AircraftCpa max_risk_cpa;
        AircraftTrack *max_risk_track;
        

        for (int i = 0; i < MAX_TRACKED_AIRCRAFT; i++) {
            AircraftTrack *track = &aircraft_tracking_table.tracks[i];

            EstimatedAircraftState state;
            AircraftGeometry geometry;
            AircraftCpa cpa;
            display_cmd dashboard_cmd;
            memset(&dashboard_cmd, 0, sizeof(dashboard_cmd));


            if (!track->in_use) {
                continue;
            }

            raw_estimate_aircraft_state(track, &base_location, now_ms, &state);

            printk("Estimate hex=0x%06x callsign=%s "
                    "pos_valid=%d vel_valid=%d "
                    "east=%.1f north=%.1f "
                    "ve=%.1f vn=%.1f "
                    "pos_age=%u vel_age=%u\n",
                    state.hex_id,
                    state.callsign[0] ? state.callsign : "<unknown>",
                    state.position_valid,
                    state.velocity_valid,
                    (double)state.east_m,
                    (double)state.north_m,
                    (double)state.velocity_east_mps,
                    (double)state.velocity_north_mps,
                    state.position_age_ms,
                    state.velocity_age_ms);    
            
            compute_geometry(&state, &geometry);

            if (geometry.valid) {
                printk("Geometry hex=0x%06x distance=%.1f m bearing=%.1f deg\n",
                        state.hex_id,
                        (double)geometry.distance_m,
                        (double)geometry.bearing_deg);
            } else {
                printk("Geometry hex=0x%06x invalid position\n", state.hex_id);
            }

            compute_aircraft_cpa(&state, &cpa);

            if (cpa.valid) {
                printk("CPA hex=0x%06x time=%.1f s distance=%.1f m cpa_e=%.1f cpa_n=%.1f\n",
                        state.hex_id,
                        (double)cpa.time_s,
                        (double)cpa.distance_m,
                        (double)cpa.cpa_east_m,
                        (double)cpa.cpa_north_m);
            } else {
                printk("CPA hex=0x%06x invalid/not approaching\n", state.hex_id);
            }

            enum RiskLevel risk = classify_aircraft_risk(&geometry, &cpa, &base_location);

            printk("Risk hex=0x%06x callsign=%s level=%s\n",
                    state.hex_id,
                    state.callsign[0] ? state.callsign : "<unknown>",
                    risk_level_to_string(risk));
            
            // add to dashboard mqtt queue

            dashboard_cmd.hex_id = state.hex_id;
            strncpy(dashboard_cmd.callsign, state.callsign, sizeof(dashboard_cmd.callsign));
            strcpy(dashboard_cmd.risk ,risk_level_to_string(risk));
            dashboard_cmd.distance_m_x10 = float_to_x10_i32(geometry.distance_m);
            dashboard_cmd.bearing_deg_x10 = float_to_x10_i32(geometry.bearing_deg);
            dashboard_cmd.cpa_distance_m_x10 = float_to_x10_i32(cpa.distance_m);
            dashboard_cmd.cpa_time_s_x10 = float_to_x10_i32(cpa.time_s);
            dashboard_cmd.latitude_e7 = track->latitude_e7;
            dashboard_cmd.longitude_e7 = track->longitude_e7;
            dashboard_cmd.altitude_m_x10 = float_to_x10_i32(state.altitude_m);
            dashboard_cmd.speed_kt_x10 = track->speed_kt_x10;

            if (k_msgq_put(&dashboard_command_queue, &dashboard_cmd, K_NO_WAIT) != 0) {
                LOG_WRN("dashboard command queue full — purging oldest entry");
                k_msgq_purge(&dashboard_command_queue);

                if (k_msgq_put(&dashboard_command_queue,
                        &dashboard_cmd, K_NO_WAIT) != 0) {
                    LOG_ERR("Failed to enqueue dashboard command after purge");
                }
            }

            if (risk > max_risk_lvl) {
                // new highest risk aircraft 
                // store the information we need to give to actuator command queue here so 
                // we don't have to search and find for information after loop.
                    // hex_id
                    // callsign
                    // risk_lvl
                    // altitude
                    // speed
                    // cpa north_m
                    // cpa east_m
                    // cpa time
                
                max_risk_lvl = risk;
                max_risk_state = state;
                max_risk_geometry = geometry;
                max_risk_cpa = cpa;
                max_risk_track = track;
            }

        }

        // send max risk aircraft to actuator node
        display_cmd cmd;
        memset(&cmd, 0, sizeof(cmd));

        cmd.hex_id = max_risk_state.hex_id;
		strncpy(cmd.callsign, max_risk_state.callsign, sizeof(cmd.callsign));
        strcpy(cmd.risk ,risk_level_to_string(max_risk_lvl));
        cmd.distance_m_x10 = float_to_x10_i32(max_risk_geometry.distance_m);
        cmd.bearing_deg_x10 = float_to_x10_i32(max_risk_geometry.bearing_deg);
        cmd.cpa_distance_m_x10 = float_to_x10_i32(max_risk_cpa.distance_m);
        cmd.cpa_time_s_x10 = float_to_x10_i32(max_risk_cpa.time_s);
        cmd.latitude_e7 = max_risk_track->latitude_e7;
        cmd.longitude_e7 = max_risk_track->longitude_e7;
        cmd.altitude_m_x10 = float_to_x10_i32(max_risk_state.altitude_m);
        cmd.speed_kt_x10 = max_risk_track->speed_kt_x10;

		if (k_msgq_put(&actuator_command_queue, &cmd, K_NO_WAIT) != 0) {
			LOG_WRN("actuator_command_queue full — purging oldest entry");
			k_msgq_purge(&actuator_command_queue);

			if (k_msgq_put(&actuator_command_queue,
				       &cmd, K_NO_WAIT) != 0) {
				LOG_ERR("Failed to enqueue actuator command after purge");
			}
		}


        k_mutex_unlock(&aircraft_tracking_table_mutex);



        // for each AircraftTrack in AircraftTrackingTable:
            // estimate_aircraft_state(...): find relative position and velocity wrt base location (or kalman implemented in this step)
            // compute_geometry(...): find distance and bearing from base node (using relative pos and velocity)
            // compute_cpa(...): calculate closest point of approach -> CPA time and CPA distance
            // classify_risk(...): risk rating (HIGH, MED, LOW)
        
        

        // talk to rest of system with our results
        k_sleep(K_MSEC(1000));



    }
}


K_THREAD_DEFINE(risk_engine, 
                RISK_ENGINE_THREAD_STACK_SIZE, 
                risk_engine_entry,
                NULL,
                NULL,
                NULL,
                RISK_ENGINE_THREAD_PRIORITY,
                0,
                0);