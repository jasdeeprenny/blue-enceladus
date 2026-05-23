#include <zephyr/kernel.h>
#include <zephyr/sys/printk.h>

#include <errno.h>
#include <string.h>
#include <stdlib.h>
#include <stdio.h>

#include "tracking_thread.h"
#include "aircraft_tracking.h"
#include "risk_engine.h"

#define AIRCRAFT_JSON_MAX_LEN           256
#define AIRCRAFT_JSON_QUEUE_LEN         8

#define TRACKING_THREAD_STACK_SIZE      4096
#define TRACKING_THREAD_PRIORITY        5

// define queue that tracking thread will recieve json payload through
typedef struct {
    char payload[AIRCRAFT_JSON_MAX_LEN];
    size_t len;
    uint32_t rx_time_ms;
} AircraftJsonQueueItem;

K_MSGQ_DEFINE(aircraft_json_msgq, sizeof(AircraftJsonQueueItem), AIRCRAFT_JSON_QUEUE_LEN, 4);

// function prototypes
static const char *find_json_value(const char *payload, const char *field_name);

static bool parse_json_string_field(const char *payload,
                                    const char *field_name,
                                    char *out_string,
                                    size_t out_size);

static bool parse_json_long_field(const char *payload,
                                  const char *field_name,
                                  long *out_value);

static bool parse_json_double_field(const char *payload,
                                    const char *field_name,
                                    double *out_value);

static bool decode_aircraft_json(const char *payload,
                                size_t len,
                                 AircraftTelemetryMsg *out_msg);

/**
 * Testing function that creates fake MQTT client JSON payloads.
*/
int aircraft_tracking_submit_json(const char *payload, size_t len)
{
    if (payload == NULL || len == 0) {
        return -EINVAL;
    }

    if (len >= AIRCRAFT_JSON_MAX_LEN) {
        return -EMSGSIZE;
    }

    AircraftJsonQueueItem item = {0};

    memcpy(item.payload, payload, len);
    item.payload[len] = '\0';
    item.len = len;
    item.rx_time_ms = k_uptime_get_32();

    int ret = k_msgq_put(&aircraft_json_msgq, &item, K_NO_WAIT);

    if (ret != 0) {
        /*
         * Queue is full. For aircraft telemetry, freshest data is usually
         * more useful than old backlog, so purge old items and keep newest.
         */
        k_msgq_purge(&aircraft_json_msgq);
        ret = k_msgq_put(&aircraft_json_msgq, &item, K_NO_WAIT);
    }

    return ret;
}

static const char *find_json_value(const char *payload, const char *field_name)
{
    char key[32];

    snprintf(key, sizeof(key), "\"%s\"", field_name);

    const char *field = strstr(payload, key);
    if (field == NULL) {
        return NULL;
    }

    const char *colon = strchr(field, ':');
    if (colon == NULL) {
        return NULL;
    }

    const char *value = colon + 1;

    while (*value == ' ' || *value == '\t' || *value == '\n' || *value == '\r') {
        value++;
    }

    if (strncmp(value, "null", 4) == 0) {
        return NULL;
    }

    return value;
}

static bool parse_json_string_field(const char *payload,
                                    const char *field_name,
                                    char *out_string,
                                    size_t out_size)
{
    const char *value = find_json_value(payload, field_name);

    if (value == NULL || out_string == NULL || out_size == 0) {
        return false;
    }

    if (*value != '"') {
        return false;
    }

    const char *start = value + 1;
    const char *end = strchr(start, '"');

    if (end == NULL) {
        return false;
    }

    size_t len = end - start;

    if (len >= out_size) {
        len = out_size - 1;
    }

    memcpy(out_string, start, len);
    out_string[len] = '\0';

    return true;
}

static bool parse_json_long_field(const char *payload,
                                  const char *field_name,
                                  long *out_value)
{
    const char *value = find_json_value(payload, field_name);

    if (value == NULL || out_value == NULL) {
        return false;
    }

    char *end_ptr = NULL;
    long parsed = strtol(value, &end_ptr, 10);

    if (end_ptr == value) {
        return false;
    }

    *out_value = parsed;
    return true;
}

static bool parse_json_double_field(const char *payload,
                                    const char *field_name,
                                    double *out_value)
{
    const char *value = find_json_value(payload, field_name);

    if (value == NULL || out_value == NULL) {
        return false;
    }

    char *end_ptr = NULL;
    double parsed = strtod(value, &end_ptr);

    if (end_ptr == value) {
        return false;
    }

    *out_value = parsed;
    return true;
}

static bool decode_aircraft_json(const char *payload,
                                 size_t len,
                                 AircraftTelemetryMsg *out_msg)
{
    ARG_UNUSED(len);
    memset(out_msg, 0, sizeof(*out_msg));

    char hex_string[7] = {0};

    if (!parse_json_string_field(payload, "hex", hex_string, sizeof(hex_string))) {
        printk("JSON missing or invalid hex field\n");
        return false;
    }

    if (strlen(hex_string) != 6) {
        printk("Invalid hex field length\n");
        return false;
    }

    char *end_ptr = NULL;
    unsigned long hex_value = strtoul(hex_string, &end_ptr, 16);

    if (end_ptr == hex_string || *end_ptr != '\0') {
        printk("Invalid hex value: %s\n", hex_string);
        return false;
    }

    out_msg->hex_id = (uint32_t)hex_value;

    if (parse_json_string_field(payload,
                                "callsign",
                                out_msg->callsign,
                                AIRCRAFT_CALLSIGN_LEN)) {
        out_msg->valid_flags |= AIRCRAFT_VALID_CALLSIGN;
    }

    long altitude = 0;
    if (parse_json_long_field(payload, "altitude", &altitude)) {
        out_msg->altitude_ft = (int32_t)altitude;
        out_msg->valid_flags |= AIRCRAFT_VALID_ALTITUDE;
    }

    long speed = 0;
    if (parse_json_long_field(payload, "speed", &speed)) {
        if (speed >= 0 && speed <= 2000) {
            out_msg->speed_kt_x10 = (uint16_t)(speed * 10);
            out_msg->valid_flags |= AIRCRAFT_VALID_SPEED;
        } else {
            printk("Speed out of range: %ld\n", speed);
        }
    }

    long track = 0;
    if (parse_json_long_field(payload, "track", &track)) {
        if (track >= 0 && track < 360) {
            out_msg->track_deg_x10 = (uint16_t)(track * 10);
            out_msg->valid_flags |= AIRCRAFT_VALID_TRACK;
        } else {
            printk("Track out of range: %ld\n", track);
        }
    }

    double latitude = 0.0;
    double longitude = 0.0;

    bool has_latitude = parse_json_double_field(payload, "latitude", &latitude);
    bool has_longitude = parse_json_double_field(payload, "longitude", &longitude);

    if (has_latitude && has_longitude) {
        if (latitude >= -90.0 && latitude <= 90.0 &&
            longitude >= -180.0 && longitude <= 180.0) {

            out_msg->latitude_e7 = (int32_t)(latitude * 10000000.0);
            out_msg->longitude_e7 = (int32_t)(longitude * 10000000.0);
            out_msg->valid_flags |= AIRCRAFT_VALID_POSITION;
        } else {
            printk("Position out of range\n");
        }
    }

    printk("Decoded aircraft: hex=0x%06x callsign=%s altitude=%d "
            "speed_x10=%u track_x10=%u lat_e7=%d lon_e7=%d flags=0x%08x\n",
            out_msg->hex_id,
            (out_msg->valid_flags & AIRCRAFT_VALID_CALLSIGN) ? out_msg->callsign : "<unknown>",
            (out_msg->valid_flags & AIRCRAFT_VALID_ALTITUDE) ? out_msg->altitude_ft : 0,
            (out_msg->valid_flags & AIRCRAFT_VALID_SPEED) ? out_msg->speed_kt_x10 : 0,
            (out_msg->valid_flags & AIRCRAFT_VALID_TRACK) ? out_msg->track_deg_x10 : 0,
            (out_msg->valid_flags & AIRCRAFT_VALID_POSITION) ? out_msg->latitude_e7 : 0,
            (out_msg->valid_flags & AIRCRAFT_VALID_POSITION) ? out_msg->longitude_e7 : 0,
            out_msg->valid_flags);

    return true;
}

static void tracking_thread_entry(void *p1, void *p2, void *p3) {
    ARG_UNUSED(p1);
    ARG_UNUSED(p2);
    ARG_UNUSED(p3);

    AircraftJsonQueueItem item;

    while (1) {
        int ret = k_msgq_get(&aircraft_json_msgq, &item, K_FOREVER);

        if (ret != 0) {
            continue;
        }

        printk("Recieved aircraft JSON payload at %u ms: %s\n", item.rx_time_ms, item.payload);

        // 1. decode JSON payload into AircraftTelemetryMsg
        // 2. update AircraftTrackingTable

        AircraftTelemetryMsg msg = {0};

        if (!decode_aircraft_json(&item, item.len, &msg)) {
            // error decoding aircraft json payload
            continue;
        }

        // === fake decoded message ===
        // AircraftTelemetryMsg msg = {0};

        // msg.hex_id = 0x7c6de4;
        // strncpy(msg.callsign, "JST884", AIRCRAFT_CALLSIGN_LEN - 1);

        // msg.altitude_ft = 37000;
        // msg.speed_kt_x10 = 4710;
        // msg.latitude_e7 = -278540000;
        // msg.longitude_e7 = 1533730000;
        // msg.track_deg_x10 = 180;

        // msg.valid_flags =
        //     AIRCRAFT_VALID_CALLSIGN |
        //     AIRCRAFT_VALID_POSITION |
        //     AIRCRAFT_VALID_ALTITUDE |
        //     AIRCRAFT_VALID_SPEED |
        //     AIRCRAFT_VALID_TRACK;

        int update_ret = aircraft_tracking_update(&msg, item.rx_time_ms);

        if (update_ret != 0) {
            printk("Failed to update aircraft tracking table: %d\n", update_ret);
            continue;
        }
        risk_engine_notify_table_update();

    }
}

K_THREAD_DEFINE(tracking_thread_id, 
                TRACKING_THREAD_STACK_SIZE, 
                tracking_thread_entry,
                NULL,
                NULL,
                NULL,
                TRACKING_THREAD_PRIORITY,
                0,
                0);