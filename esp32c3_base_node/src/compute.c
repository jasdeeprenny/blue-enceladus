#include <string.h>
#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>

#include "compute.h"
#include "common.h"

#define COMPUTE_THREAD_STACK_SIZE   4096
#define COMPUTE_THREAD_PRIORITY     5

LOG_MODULE_REGISTER(compute, LOG_LEVEL_DBG);

void compute_thread(void)
{
	struct adsb_aircraft_data aircraft;
	struct actuator_command   cmd;

	LOG_INF("Compute thread started");

	while (1) {
		/* Block until an ADS-B frame arrives from the MQTT handler. */
		k_msgq_get(&compute_queue, &aircraft, K_FOREVER);

		LOG_DBG("Compute: processing hex=%s track=%d",
			aircraft.hex, aircraft.track);

		memset(&cmd, 0, sizeof(cmd));

		strncpy(cmd.target_hex, aircraft.hex, sizeof(cmd.target_hex) - 1);
		cmd.target_hex[sizeof(cmd.target_hex) - 1] = '\0';

		/* Placeholder risk level — update with real logic. */
		strncpy(cmd.risk, "low", sizeof(cmd.risk) - 1);
		cmd.risk[sizeof(cmd.risk) - 1] = '\0';

		cmd.track = aircraft.track;

		if (k_msgq_put(&actuator_command_queue, &cmd, K_NO_WAIT) != 0) {
			LOG_WRN("actuator_command_queue full — purging oldest entry");
			k_msgq_purge(&actuator_command_queue);

			if (k_msgq_put(&actuator_command_queue,
				       &cmd, K_NO_WAIT) != 0) {
				LOG_ERR("Failed to enqueue actuator command after purge");
			}
		}
	}
}

K_THREAD_DEFINE(compute_tid,
		COMPUTE_THREAD_STACK_SIZE,
		compute_thread,
		NULL, NULL, NULL,
		COMPUTE_THREAD_PRIORITY,
		0,
		0);