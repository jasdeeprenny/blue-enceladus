/*
 * common.c
 *
 * Shared types, queue declarations, and configuration constants.
 */

#include "common.h"
#include "aircraft_tracking.h"

/* main → compute thread */
// K_MSGQ_DEFINE(compute_queue,
// 	      sizeof(struct adsb_aircraft_data),
// 	      COMPUTE_QUEUE_LEN,
// 	      4);
K_MSGQ_DEFINE(compute_queue,
	      sizeof(AircraftJsonQueueItem),
	      COMPUTE_QUEUE_LEN,
	      4);


/* compute thread → main */
K_MSGQ_DEFINE(actuator_command_queue,
	      sizeof(display_cmd),
	      ACTUATOR_COMMAND_QUEUE_LEN,
	      4);

K_MSGQ_DEFINE(dashboard_command_queue,
	      sizeof(display_cmd),
	      ACTUATOR_COMMAND_QUEUE_LEN,
	      4);