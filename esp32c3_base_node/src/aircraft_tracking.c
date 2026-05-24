#include <zephyr/kernel.h>
#include <zephyr/sys/printk.h>

#include <errno.h>
#include <string.h>

#include "aircraft_tracking.h"

AircraftTrackingTable aircraft_tracking_table;
struct k_mutex aircraft_tracking_table_mutex;

void aircraft_tracking_init(void)
{
    memset(&aircraft_tracking_table, 0, sizeof(aircraft_tracking_table));
    k_mutex_init(&aircraft_tracking_table_mutex);

}

/**
 * Searches for aircraft by hex_id in the aircraft tracking table.
 * Returns pointer to aircraft track if found, NULL otherwise.
*/
static AircraftTrack *find_track_by_hex(uint32_t hex_id) {
    
    // iterate through static aircraft tracking table 
    for (int i = 0; i < MAX_TRACKED_AIRCRAFT; i++) {
        AircraftTrack *track = &aircraft_tracking_table.tracks[i];

        if (track->in_use && (track->hex_id == hex_id)) {
            return track;
        }
    }

    return NULL;
}

/**
 * Searches for an empty row in the aircraft tracking table.
 * Returns pointer to aircraft track if empty row found, NULL otherwise.
*/
static AircraftTrack *find_free_track(void) {
    for (int i = 0; i < MAX_TRACKED_AIRCRAFT; i++) {
        AircraftTrack *track = &aircraft_tracking_table.tracks[i];

        if (!track->in_use) {
            return track;
        }
    }

    return NULL;
}

/**
 * Searches for the oldest aircraft track stored in the aircraft tracking table.
 * Returns a pointer to the oldest AircraftTrack if found, NULL if aircraft tracking table is empty.
*/
static AircraftTrack *find_oldest_track(void) {
    AircraftTrack *oldest = NULL;

    for (int i = 0; i < MAX_TRACKED_AIRCRAFT; i++) {
        AircraftTrack *track = &aircraft_tracking_table.tracks[i];

        if (!track->in_use) {
            continue;
        }

        if ((oldest == NULL) || (track->last_seen_ms < oldest->last_seen_ms)) {
            oldest = track;
        }
    }

    return oldest;
}

/**
 * Returns a pointer to the aircraft track (found or created) for aircraft identified by hex_id in the 
 * aircraft tracking table.
*/
static AircraftTrack *get_or_create_track(uint32_t hex_id, uint32_t now_ms) {
    AircraftTrack *track = find_track_by_hex(hex_id);

    if (track != NULL) {    // aircraft with hex_id already exists in aircraft tracking table
        return track;
    }

    track = find_free_track();

    if (track == NULL) {    // no empty rows found in aircraft tracking table
        track = find_oldest_track();

        if (track != NULL) {
            // aircraft tracking table is full, so we are removing oldest aircraft track
            printk("Tracking table full, evicting aircraft 0x%06x\n", track->hex_id);
            memset(track, 0, sizeof(*track));
        }
    } else {
        // we found a empty row in the aircraft tracking table
        aircraft_tracking_table.count++;
    }

    if (track == NULL) {    // i think this case is logically impossible
        return NULL;
    }

    memset(track, 0, sizeof(*track));

    track->in_use = true;
    track->hex_id = hex_id;
    track->first_seen_ms = now_ms;
    track->last_seen_ms = now_ms;

    return track;
}

/**
 * Update the aircraft tracking table with the latest aircraft telemetry message.
 * 
 * The aircraft tracking table with either create a new row, or update the existing
 * row for the same aircraft (identified by their unique hex_id)
*/
int aircraft_tracking_update(const AircraftTelemetryMsg *msg, uint32_t now_ms)
{
    if (msg == NULL) {
        return -EINVAL;
    }

    if (msg->hex_id == 0) {
        return -EINVAL;
    }

    k_mutex_lock(&aircraft_tracking_table_mutex, K_FOREVER);

    AircraftTrack *track = get_or_create_track(msg->hex_id, now_ms);

    if (track == NULL) {    // logical error has occured... this case should be impossible
        k_mutex_unlock(&aircraft_tracking_table_mutex);
        return 0;
    }

    track->last_seen_ms = now_ms;   // in case the aircraft track already exists
    track->update_count++;

    if ((msg->valid_flags & AIRCRAFT_VALID_CALLSIGN) != 0) {
        strncpy(track->callsign, msg->callsign, AIRCRAFT_CALLSIGN_LEN - 1);
        track->callsign[AIRCRAFT_CALLSIGN_LEN-1] = '\0';
        track->valid_flags |= AIRCRAFT_VALID_CALLSIGN;
    }

    if ((msg->valid_flags & AIRCRAFT_VALID_POSITION) != 0) {
        track->latitude_e7 = msg->latitude_e7;
        track->longitude_e7 = msg->longitude_e7;
        track->last_position_ms = now_ms;
        track->valid_flags |= AIRCRAFT_VALID_POSITION;
    }

    if ((msg->valid_flags & AIRCRAFT_VALID_ALTITUDE) != 0) {
        track->altitude_ft = msg->altitude_ft;
        track->last_altitude_ms = now_ms;
        track->valid_flags |= AIRCRAFT_VALID_ALTITUDE;
    }

    if ((msg->valid_flags & AIRCRAFT_VALID_SPEED) != 0) {
        track->speed_kt_x10 = msg->speed_kt_x10;
        track->valid_flags |= AIRCRAFT_VALID_SPEED;
    }

    if ((msg->valid_flags & AIRCRAFT_VALID_TRACK) != 0) {
        track->track_deg_x10 = msg->track_deg_x10;
        track->valid_flags |= AIRCRAFT_VALID_TRACK;
    }

    if ((msg->valid_flags & AIRCRAFT_VALID_VELOCITY) == AIRCRAFT_VALID_VELOCITY) {
        track->last_velocity_ms = now_ms;
        // update velocity? this will take more work
    }

    printk("Track updated: hex=0x%06x callsign=%s flags=0x%08x "
            "alt=%d speed_x10=%u track_x10=%u lat_e7=%d lon_e7=%d "
            "updates=%u table_count=%u\n",
            track->hex_id,
            (track->valid_flags & AIRCRAFT_VALID_CALLSIGN) ? track->callsign : "<unknown>",
            track->valid_flags,
            (track->valid_flags & AIRCRAFT_VALID_ALTITUDE) ? track->altitude_ft : 0,
            (track->valid_flags & AIRCRAFT_VALID_SPEED) ? track->speed_kt_x10 : 0,
            (track->valid_flags & AIRCRAFT_VALID_TRACK) ? track->track_deg_x10 : 0,
            (track->valid_flags & AIRCRAFT_VALID_POSITION) ? track->latitude_e7 : 0,
            (track->valid_flags & AIRCRAFT_VALID_POSITION) ? track->longitude_e7 : 0,
            track->update_count,
            aircraft_tracking_table.count);

    // search for existing aircraft with hex id
    // if found -> update said row
    // if not found -> allocate a free row
    // store only fields marked valid (?)
    // update timestamps
    // increment update_count

    k_mutex_unlock(&aircraft_tracking_table_mutex);

    return 0;
}
