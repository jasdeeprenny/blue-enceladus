/*
 * json_utils.h
 *
 * JSON decode helper for the actuator command message.
 */

#ifndef JSON_UTILS_H
#define JSON_UTILS_H

#include <stddef.h>
#include "common.h"

/**
 * @brief Decode an actuator command JSON string into a struct.
 *
 * @param json     Pointer to a mutable, NUL-terminated JSON string.
 *                 The Zephyr JSON parser writes NUL bytes into this buffer
 *                 to delimit string tokens, so it MUST NOT be read-only.
 * @param len      Length of the JSON string (excluding NUL terminator).
 * @param command  Output struct; zeroed before parsing begins.
 * @return 0 on success, negative errno on failure.
 */


int decode_actuator_command_json(char *json,
				 				 size_t len,
								 struct display_command *command);

#endif /* JSON_UTILS_H */