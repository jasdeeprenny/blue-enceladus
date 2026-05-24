/*
 * json_utils.c
 *
 * JSON decode helper for the actuator command message.
 */

#include <errno.h>
#include <string.h>
#include <stdlib.h>
#include <stdint.h>
#include <stdio.h>

#include <zephyr/data/json.h>
#include <zephyr/sys/util.h>
#include <zephyr/logging/log.h>

#include "common.h"
#include "json_utils.h"

LOG_MODULE_REGISTER(json_utils, LOG_LEVEL_INF);

struct actuator_command_parse {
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

static const struct json_obj_descr actuator_command_parse_descr[] = {
    JSON_OBJ_DESCR_PRIM(struct actuator_command_parse, hex_id,             JSON_TOK_NUMBER),
    JSON_OBJ_DESCR_PRIM(struct actuator_command_parse, callsign,           JSON_TOK_STRING),
    JSON_OBJ_DESCR_PRIM(struct actuator_command_parse, risk,               JSON_TOK_STRING),

    JSON_OBJ_DESCR_PRIM(struct actuator_command_parse, distance_m_x10,     JSON_TOK_NUMBER),
    JSON_OBJ_DESCR_PRIM(struct actuator_command_parse, bearing_deg_x10,    JSON_TOK_NUMBER),
    JSON_OBJ_DESCR_PRIM(struct actuator_command_parse, cpa_distance_m_x10, JSON_TOK_NUMBER),
    JSON_OBJ_DESCR_PRIM(struct actuator_command_parse, cpa_time_s_x10,     JSON_TOK_NUMBER),

    JSON_OBJ_DESCR_PRIM(struct actuator_command_parse, latitude_e7,        JSON_TOK_NUMBER),
    JSON_OBJ_DESCR_PRIM(struct actuator_command_parse, longitude_e7,       JSON_TOK_NUMBER),
    JSON_OBJ_DESCR_PRIM(struct actuator_command_parse, altitude_m_x10,     JSON_TOK_NUMBER),
    JSON_OBJ_DESCR_PRIM(struct actuator_command_parse, speed_kt_x10,      JSON_TOK_NUMBER),
};

static void format_x10(char *buf, size_t buf_len, int32_t value_x10)
{
    // 1. Intercept the massive "invalid/NA" placeholder
    if (value_x10 == INT32_MIN) {
        snprintf(buf, buf_len, "N/A");
        return;
    }

    int32_t whole = value_x10 / 10;
    int32_t frac = abs(value_x10 % 10);

    // 2. Catch the missing negative sign for values between 0 and -9
    if (value_x10 < 0 && whole == 0) {
        snprintf(buf, buf_len, "-0.%d", frac);
    } else {
        // 3. Normal formatting for everything else
        snprintf(buf, buf_len, "%d.%d", whole, frac);
    }
	LOG_DBG("Formatted raw value %d to string: %s", value_x10, buf);
}

static void format_e7(char *buf, size_t buf_len, int32_t value_e7)
{
	int32_t whole = value_e7 / 10000000;
	int32_t frac = abs(value_e7 % 10000000);

	snprintf(buf, buf_len, "%d.%07d", whole, frac);
}

int decode_actuator_command_json(char *json,
                 size_t len,
                 struct display_command *command)
{
    int64_t ret;
    struct actuator_command_parse parsed = { 0 }; // Corrected struct name

    if (json == NULL || command == NULL || len == 0) {
        return -EINVAL;
    }

    memset(command, 0, sizeof(*command));

    ret = json_obj_parse(json,
                 len,
                 actuator_command_parse_descr,
                 ARRAY_SIZE(actuator_command_parse_descr),
                 &parsed);

    if (ret < 0) {
        LOG_ERR("Failed to parse actuator command JSON: %lld", ret);
        return (int)ret;
    }

    const int64_t expected_mask =
        BIT64(ARRAY_SIZE(actuator_command_parse_descr)) - 1;

    if ((ret & expected_mask) != expected_mask) {
        LOG_ERR("Actuator command JSON missing fields. mask=0x%llx expected=0x%llx",
            ret, expected_mask);
        return -EINVAL;
    }

    // Safely copy the strings now that they are pointers
    if (parsed.callsign != NULL) {
        strncpy(command->callsign,
            parsed.callsign,
            sizeof(command->callsign) - 1);
        command->callsign[sizeof(command->callsign) - 1] = '\0';
    }

    if (parsed.risk != NULL) {
        strncpy(command->risk,
            parsed.risk,
            sizeof(command->risk) - 1);
        command->risk[sizeof(command->risk) - 1] = '\0';
    }

    snprintf(command->hex_id,
         sizeof(command->hex_id),
         "%06X",
         parsed.hex_id);

    format_x10(command->distance_m,
           sizeof(command->distance_m),
           parsed.distance_m_x10);

	format_x10(command->bearing_deg,
		   sizeof(command->bearing_deg),
		   parsed.bearing_deg_x10);

	format_x10(command->cpa_distance_m,
		   sizeof(command->cpa_distance_m),
		   parsed.cpa_distance_m_x10);

	format_x10(command->cpa_time_s,
		   sizeof(command->cpa_time_s),
		   parsed.cpa_time_s_x10);

	format_e7(command->latitude,
		  sizeof(command->latitude),
		  parsed.latitude_e7);

	format_e7(command->longitude,
		  sizeof(command->longitude),
		  parsed.longitude_e7);

	format_x10(command->altitude_m,
		   sizeof(command->altitude_m),
		   parsed.altitude_m_x10);

	format_x10(command->speed_kts,
		   sizeof(command->speed_kts),
		   parsed.speed_kt_x10);
	
	return 0;
}