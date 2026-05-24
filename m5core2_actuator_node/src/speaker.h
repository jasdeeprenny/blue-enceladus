/*
 * speaker.h
 */

#ifndef SPEAKER_H
#define SPEAKER_H

#define SPEAKER_THREAD_STACK_SIZE  2048
#define SPEAKER_THREAD_PRIORITY    6

#define I2S_NODE   DT_NODELABEL(i2s0)
#define PMU_NODE   DT_NODELABEL(i2c0)
#define AXP192_ADDR 0x34

#include <zephyr/device.h>

int enable_speaker_pwr(const struct device *i2c_dev);

void speak(void);

#endif /* SPEAKER_H */