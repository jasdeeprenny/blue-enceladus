/*
 * common.c
 *
 * Shared message queue definitions for the M5Core2 actuator node.
 */

#include <zephyr/kernel.h>
#include "common.h"

K_MSGQ_DEFINE(display_command_queue,
	      sizeof(struct display_command),
	      ACTUATOR_COMMAND_QUEUE_LEN,
	      4);

K_MSGQ_DEFINE(vibrator_risk_queue,
              sizeof(uint8_t),
              RISK_QUEUE_LEN,
              4);

K_MSGQ_DEFINE(speaker_risk_queue,
              sizeof(uint8_t),
              RISK_QUEUE_LEN,
              4);