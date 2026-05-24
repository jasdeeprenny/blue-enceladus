#include <string.h>
#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>
#include <zephyr/sys/printk.h>
#include <errno.h>

#include "compute.h"
#include "common.h"
#include "aircraft_tracking.h"
#include "json_utils.h"
#include "risk_engine.h"

#define COMPUTE_THREAD_STACK_SIZE   4096
#define COMPUTE_THREAD_PRIORITY     5

LOG_MODULE_REGISTER(compute, LOG_LEVEL_DBG);

void compute_thread(void)
{
	// struct adsb_aircraft_data aircraft;
	//struct actuator_command   cmd;

	AircraftJsonQueueItem item;

	LOG_INF("Compute thread started");

	while (1) {
		/* Block until an ADS-B frame arrives from the MQTT handler. */
		// k_msgq_get(&compute_queue, &aircraft, K_FOREVER);

        int ret = k_msgq_get(&compute_queue, &item, K_FOREVER);

        if (ret != 0) {
            continue;
        }

        printk("Recieved aircraft JSON payload at %u ms: %s\n", item.rx_time_ms, item.payload);

        // 1. decode JSON payload into AircraftTelemetryMsg
        // 2. update AircraftTrackingTable

        AircraftTelemetryMsg msg = {0};

        if (!decode_aircraft_json(item.payload, item.len, &msg)) {
            // error decoding aircraft json payload
            continue;
        }

        int update_ret = aircraft_tracking_update(&msg, item.rx_time_ms);

        if (update_ret != 0) {
            printk("Failed to update aircraft tracking table: %d\n", update_ret);
            continue;
        }
        risk_engine_notify_table_update();	// how to get risk engine's output info (highest risk aircraft) here?

		// LOG_DBG("Compute: processing hex=%s track=%d",
		// 	aircraft.hex, aircraft.track);

		// maps to tracking_thread_entry while loop
		// but aircraft's adsb data is already parsed into a struct (don't need to decode_aircraft_json)

		// call aircraft_tracking_update()
			// update aircraft_tracking_update to use adsb_aircraft_data instead of AircraftTelemetryMsg

		// call risk_engine_notify_table_update()... just gives risk_update_sem
		// risk engine takes sem ... nothing should change in logic of risk engine

		// risk engine should output to populate actuator_command (cmd)
			// find hex_id, risk, and track (?), of most dangerous aircraft

		// memset(&cmd, 0, sizeof(cmd));

		// strncpy(cmd.target_hex, aircraft.hex, sizeof(cmd.target_hex) - 1);
		// cmd.target_hex[sizeof(cmd.target_hex) - 1] = '\0';


		// /* Placeholder risk level — update with real logic. */
		// strncpy(cmd.risk, "low", sizeof(cmd.risk) - 1);
		// cmd.risk[sizeof(cmd.risk) - 1] = '\0';

		// cmd.track = aircraft.track;

		// if (k_msgq_put(&actuator_command_queue, &cmd, K_NO_WAIT) != 0) {
		// 	LOG_WRN("actuator_command_queue full — purging oldest entry");
		// 	k_msgq_purge(&actuator_command_queue);

		// 	if (k_msgq_put(&actuator_command_queue,
		// 		       &cmd, K_NO_WAIT) != 0) {
		// 		LOG_ERR("Failed to enqueue actuator command after purge");
		// 	}
		// }
	}
}

K_THREAD_DEFINE(compute_tid,
		COMPUTE_THREAD_STACK_SIZE,
		compute_thread,
		NULL, NULL, NULL,
		COMPUTE_THREAD_PRIORITY,
		0,
		0);