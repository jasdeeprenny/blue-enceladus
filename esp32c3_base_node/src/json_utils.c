/*
 * json_utils.c
 *
 * JSON encode/decode helpers for ADS-B and actuator messages.
 */

#include <errno.h>
#include <string.h>
#include <stdlib.h>

#include <zephyr/data/json.h>
#include <zephyr/sys/util.h>
#include <zephyr/logging/log.h>

#include "common.h"
#include "json_utils.h"
#include "aircraft_tracking.h"

LOG_MODULE_REGISTER(json_utils, LOG_LEVEL_INF);

struct adsb_aircraft_parse {
	const char *hex;
	const char *callsign;
	int32_t     altitude;
	int32_t     speed;
	const char *latitude;
	const char *longitude;
	int32_t     track;
};

static const struct json_obj_descr adsb_aircraft_parse_descr[] = {
	JSON_OBJ_DESCR_PRIM(struct adsb_aircraft_parse, hex,       JSON_TOK_STRING),
	JSON_OBJ_DESCR_PRIM(struct adsb_aircraft_parse, callsign,  JSON_TOK_STRING),
	JSON_OBJ_DESCR_PRIM(struct adsb_aircraft_parse, altitude,  JSON_TOK_NUMBER),
	JSON_OBJ_DESCR_PRIM(struct adsb_aircraft_parse, speed,     JSON_TOK_NUMBER),
	JSON_OBJ_DESCR_PRIM(struct adsb_aircraft_parse, latitude,  JSON_TOK_FLOAT),
	JSON_OBJ_DESCR_PRIM(struct adsb_aircraft_parse, longitude, JSON_TOK_FLOAT),
	JSON_OBJ_DESCR_PRIM(struct adsb_aircraft_parse, track,     JSON_TOK_NUMBER),
};

int decode_adsb_aircraft_json(char *json,
			      			  size_t len,
			     			  struct adsb_aircraft_data *aircraft)
{
	int64_t ret;
	struct adsb_aircraft_parse parsed = { 0 };

	if (json == NULL || aircraft == NULL || len == 0) {
		return -EINVAL;
	}

	memset(aircraft, 0, sizeof(*aircraft));

	ret = json_obj_parse(json,
			     len,
			     adsb_aircraft_parse_descr,
			     ARRAY_SIZE(adsb_aircraft_parse_descr),
			     &parsed);

	if (ret < 0) {
		LOG_ERR("Failed to parse ADS-B JSON: %lld", ret);
		return (int)ret;
	}

	const int64_t expected_mask =
		BIT64(ARRAY_SIZE(adsb_aircraft_parse_descr)) - 1;

	if ((ret & expected_mask) != expected_mask) {
		LOG_ERR("ADS-B JSON missing fields. mask=0x%llx expected=0x%llx",
			ret, expected_mask);
		return -EINVAL;
	}

	if (parsed.hex == NULL || parsed.callsign == NULL) {
		LOG_ERR("ADS-B JSON string fields are NULL after parse");
		return -EINVAL;
	}

	strncpy(aircraft->hex,
		parsed.hex,
		sizeof(aircraft->hex) - 1);
	aircraft->hex[sizeof(aircraft->hex) - 1] = '\0';

	strncpy(aircraft->callsign,
		parsed.callsign,
		sizeof(aircraft->callsign) - 1);
	aircraft->callsign[sizeof(aircraft->callsign) - 1] = '\0';

	aircraft->altitude  = parsed.altitude;
	aircraft->speed     = parsed.speed;
	if (parsed.latitude == NULL || parsed.longitude == NULL) {
		LOG_ERR("ADS-B JSON float fields are NULL after parse");
		return -EINVAL;
	}
	aircraft->latitude  = strtof(parsed.latitude,  NULL);
	aircraft->longitude = strtof(parsed.longitude, NULL);
	aircraft->track     = parsed.track;

LOG_INF("Decoded ADS-B: hex=%s callsign=%s alt=%d speed=%d "
        "lat=%d.%03d lon=%d.%03d track=%d",
        aircraft->hex,
        aircraft->callsign,
        aircraft->altitude,
        aircraft->speed,
        (int)aircraft->latitude,
        abs((int)(aircraft->latitude * 1000) % 1000),
        (int)aircraft->longitude,
        abs((int)(aircraft->longitude * 1000) % 1000),
        aircraft->track);

	return 0;
}

struct actuator_command_encode {
	const char *target_hex;
	const char *risk;
	int32_t     track;
};

// static const struct json_obj_descr actuator_command_encode_descr[] = {
// 	JSON_OBJ_DESCR_PRIM(struct actuator_command_encode, target_hex, JSON_TOK_STRING),
// 	JSON_OBJ_DESCR_PRIM(struct actuator_command_encode, risk,       JSON_TOK_STRING),
// 	JSON_OBJ_DESCR_PRIM(struct actuator_command_encode, track,      JSON_TOK_NUMBER),
// };

struct display_cmd_encode {
    uint32_t hex_id;
    const char *callsign;
    const char *risk;

    int32_t distance_m_x10;
    int32_t bearing_deg_x10;
    int32_t cpa_distance_m_x10;
    int32_t cpa_time_s_x10;

    int32_t latitude_e7;
    int32_t longitude_e7;

    int32_t altitude_m_x10;
    uint16_t speed_kt_x10;
};

static const struct json_obj_descr display_cmd_encode_descr[] = {
    JSON_OBJ_DESCR_PRIM(struct display_cmd_encode, hex_id, JSON_TOK_NUMBER),
    JSON_OBJ_DESCR_PRIM(struct display_cmd_encode, callsign, JSON_TOK_STRING),
    JSON_OBJ_DESCR_PRIM(struct display_cmd_encode, risk, JSON_TOK_STRING),

    JSON_OBJ_DESCR_PRIM(struct display_cmd_encode, distance_m_x10, JSON_TOK_NUMBER),
    JSON_OBJ_DESCR_PRIM(struct display_cmd_encode, bearing_deg_x10, JSON_TOK_NUMBER),
    JSON_OBJ_DESCR_PRIM(struct display_cmd_encode, cpa_distance_m_x10, JSON_TOK_NUMBER),
    JSON_OBJ_DESCR_PRIM(struct display_cmd_encode, cpa_time_s_x10, JSON_TOK_NUMBER),

    JSON_OBJ_DESCR_PRIM(struct display_cmd_encode, latitude_e7, JSON_TOK_NUMBER),
    JSON_OBJ_DESCR_PRIM(struct display_cmd_encode, longitude_e7, JSON_TOK_NUMBER),

    JSON_OBJ_DESCR_PRIM(struct display_cmd_encode, altitude_m_x10, JSON_TOK_NUMBER),
    JSON_OBJ_DESCR_PRIM(struct display_cmd_encode, speed_kt_x10, JSON_TOK_NUMBER),
};


// encode_dashboard_command_json

int encode_display_cmd_json(const display_cmd *cmd,
				 				 char *buffer,
				 				 size_t buf_size)
{
	int ret;
	struct display_cmd_encode enc;

	if (cmd == NULL || buffer == NULL || buf_size == 0) {
		return -EINVAL;
	}

	// if (cmd->callsign[0] == '\0') {
	// 	LOG_ERR("display_cmd callsign is empty");
	// 	return -EINVAL;
	// }

    if (cmd->risk[0] == '\0') {
        LOG_ERR("display_cmd risk is empty");
        return -EINVAL;
    }

    enc.hex_id = cmd->hex_id;
    enc.callsign = cmd->callsign;
    enc.risk = cmd->risk;

    enc.distance_m_x10 = cmd->distance_m_x10;
    enc.bearing_deg_x10 = cmd->bearing_deg_x10;
    enc.cpa_distance_m_x10 = cmd->cpa_distance_m_x10;
    enc.cpa_time_s_x10 = cmd->cpa_time_s_x10;

    enc.latitude_e7 = cmd->latitude_e7;
    enc.longitude_e7 = cmd->longitude_e7;

    enc.altitude_m_x10 = cmd->altitude_m_x10;
    enc.speed_kt_x10 = cmd->speed_kt_x10;

    ret = json_obj_encode_buf(display_cmd_encode_descr,
                              ARRAY_SIZE(display_cmd_encode_descr),
                              &enc,
                              buffer,
                              buf_size);
    if (ret < 0) {
        LOG_ERR("Failed to encode display command JSON: %d", ret);
        return ret;
    }

	return 0;
}

// ====== JAS JSON DECODING ======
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

bool decode_aircraft_json(const char *payload,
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