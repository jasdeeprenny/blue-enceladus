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
        int ret = k_msgq_get(&compute_queue, &item, K_FOREVER);

        if (ret != 0) {
            continue;
        }

        printk("Recieved aircraft JSON payload at %u ms: %s\n", item.rx_time_ms, item.payload);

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
        risk_engine_notify_table_update();
	}
}

K_THREAD_DEFINE(compute_tid,
		COMPUTE_THREAD_STACK_SIZE,
		compute_thread,
		NULL, NULL, NULL,
		COMPUTE_THREAD_PRIORITY,
		0,
		0);