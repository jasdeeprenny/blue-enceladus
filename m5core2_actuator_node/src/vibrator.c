/*
 * vibrator.c
 *
 * Vibration motor thread for the M5Core2 actuator node.
 * Reads risk levels from risk_queue and drives the motor via the
 * regulator API, scaling voltage to match the severity.
 */

#include <zephyr/kernel.h>
#include <zephyr/device.h>
#include <zephyr/drivers/regulator.h>
#include <zephyr/logging/log.h>

#include "vibrator.h"
#include "common.h"

LOG_MODULE_REGISTER(vibrator, LOG_LEVEL_INF);

void vibrate(void)
{
	const struct device *vib_dev = DEVICE_DT_GET(VIB_MOTOR_NODE);

	if (!device_is_ready(vib_dev)) {
		LOG_ERR("Vibration motor regulator not ready");
		return;
	}

	LOG_INF("Vibrator thread started");

	while (1) {
		uint8_t risk_level;
		int pulses;
		int ret;

        uint32_t voltage;

		k_msgq_get(&vibrator_risk_queue, &risk_level, K_FOREVER);

		switch (risk_level) {
		case RISK_LEVEL_DANGER:
			voltage = VOLTAGE_HIGH;
			pulses  = PULSES_HIGH;
			break;
		case RISK_LEVEL_WARNING:
			voltage = VOLTAGE_MEDIUM;
			pulses  = PULSES_MEDIUM;
			break;
		case RISK_LEVEL_SAFE:
			voltage = VOLTAGE_LOW;
			pulses  = PULSES_LOW;
			break;
		default:
			LOG_WRN("Unknown risk level %u — skipping", risk_level);
			continue;
		}

		ret = regulator_set_voltage(vib_dev, voltage, voltage);
		if (ret != 0) {
			LOG_ERR("Failed to set motor voltage: %d", ret);
			continue;
		}

		LOG_INF("Vibrating: risk=%u voltage=%d pulses=%u",
			risk_level, voltage, pulses);

		for (int i = 0; i < pulses; i++) {
			regulator_enable(vib_dev);
			k_msleep(VIBRATE_PULSE_MS);
			regulator_disable(vib_dev);
			k_msleep(VIBRATE_PULSE_MS);
		}
	}
}

K_THREAD_DEFINE(vibrate_id, VIBRATOR_THREAD_STACK_SIZE, vibrate,
		        NULL, NULL, NULL, VIBRATOR_THREAD_PRIORITY, 0, 0);