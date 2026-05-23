/*
 * json_utils.h
 *
 * JSON encode/decode helpers for ADS-B and actuator messages.
 */

#ifndef JSON_UTILS_H
#define JSON_UTILS_H

#include <stddef.h>
#include "common.h"

/**
 * @brief Decode an ADS-B aircraft JSON string into a struct.
 *
 * @param json      Pointer to a mutable, NUL-terminated JSON string.
 *                  The Zephyr JSON parser writes NUL bytes into this buffer
 *                  to delimit string tokens, so it MUST NOT be read-only.
 * @param len       Length of the JSON string (excluding NUL terminator).
 * @param aircraft  Output struct; zeroed before parsing begins.
 * @return 0 on success, negative errno on failure.
 */
int decode_adsb_aircraft_json(char *json_string,
			      			  size_t len,
			     			  struct adsb_aircraft_data *aircraft);

/**
 * @brief Encode an actuator command struct into a JSON string.
 *
 * @param cmd       Command to encode.
 * @param buffer    Output buffer.
 * @param buf_size  Size of @p buffer in bytes.
 * @return 0 on success, negative errno on failure.
 */
int encode_actuator_command_json(const struct actuator_command *cmd,
				 				 char *buffer,
				 				 size_t buf_size);

bool decode_aircraft_json(const char *payload,
                                 size_t len,
                                 AircraftTelemetryMsg *out_msg);

#endif /* JSON_UTILS_H */