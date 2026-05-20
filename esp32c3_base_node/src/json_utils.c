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

static const struct json_obj_descr actuator_command_encode_descr[] = {
	JSON_OBJ_DESCR_PRIM(struct actuator_command_encode, target_hex, JSON_TOK_STRING),
	JSON_OBJ_DESCR_PRIM(struct actuator_command_encode, risk,       JSON_TOK_STRING),
	JSON_OBJ_DESCR_PRIM(struct actuator_command_encode, track,      JSON_TOK_NUMBER),
};

int encode_actuator_command_json(const struct actuator_command *cmd,
				 				 char *buffer,
				 				 size_t buf_size)
{
	int ret;
	struct actuator_command_encode enc;

	if (cmd == NULL || buffer == NULL || buf_size == 0) {
		return -EINVAL;
	}

	if (cmd->target_hex[0] == '\0') {
		LOG_ERR("actuator_command target_hex is empty");
		return -EINVAL;
	}

	/* Point the encode struct at the source arrays — no copy needed. */
	enc.target_hex = cmd->target_hex;
	enc.risk       = cmd->risk;
	enc.track      = cmd->track;

	ret = json_obj_encode_buf(actuator_command_encode_descr,
				  ARRAY_SIZE(actuator_command_encode_descr),
				  &enc,
				  buffer,
				  buf_size);
	if (ret < 0) {
		LOG_ERR("Failed to encode actuator command JSON: %d", ret);
		return ret;
	}

	return 0;
}