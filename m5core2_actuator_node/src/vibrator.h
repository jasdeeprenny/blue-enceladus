/*
 * vibrator.h
 *
 * Vibration motor thread for the M5Core2 actuator node.
 */

#define VIB_MOTOR_NODE DT_NODELABEL(vib_motor)

#define VIBRATOR_THREAD_STACK_SIZE  2048
#define VIBRATOR_THREAD_PRIORITY    6

/* Motor on/off period per pulse in milliseconds. */
#define VIBRATE_PULSE_MS    100

/* Voltage levels in µV (3.3 V max). */
#define VOLTAGE_HIGH        3300000  /* 3.3 V */
#define VOLTAGE_MEDIUM      2800000  /* 2.8 V */
#define VOLTAGE_LOW         2300000  /* 2.3 V */

/* Number of pulses per risk-level alert. */
#define PULSES_HIGH         6
#define PULSES_MEDIUM       4   
#define PULSES_LOW          2