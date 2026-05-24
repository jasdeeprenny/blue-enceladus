/*
 * speaker.c
 *
 * Speaker thread for the M5Core2 actuator node.
 * Reads risk levels from risk_queue and plays a beep pattern over I2S.
 *
 * Hardware path:
 *   ESP32 I2S0  →  NS4168 amplifier  →  speaker
 *   AXP192 LDO  powers the amplifier via EXTEN/GPIO0
 */

#include <zephyr/kernel.h>
#include <zephyr/device.h>
#include <zephyr/drivers/i2s.h>
#include <zephyr/drivers/i2c.h>
#include <zephyr/logging/log.h>
#include <string.h>

#include "speaker.h"
#include "common.h"

LOG_MODULE_REGISTER(speaker, LOG_LEVEL_INF);

/* --------------------------------------------------------------------------
 * I2S audio configuration
 * -------------------------------------------------------------------------- */
#define SAMPLE_RATE         16000   /* Hz  */
#define SAMPLE_BIT_WIDTH    16      /* bits per sample */
#define NUM_CHANNELS        2       /* stereo (NS4168 expects stereo I2S) */
#define BYTES_PER_SAMPLE    (SAMPLE_BIT_WIDTH / 8)
#define BYTES_PER_FRAME     (BYTES_PER_SAMPLE * NUM_CHANNELS)

/* Each block holds 10 ms of audio. */
#define BLOCK_MS            10
#define SAMPLES_PER_BLOCK   (SAMPLE_RATE * BLOCK_MS / 1000)
#define BLOCK_SIZE          (SAMPLES_PER_BLOCK * BYTES_PER_FRAME)

/* Beep tone frequency (Hz) and duration per beep (ms). */
#define BEEP_FREQUENCY_HIGH   900
#define BEEP_FREQUENCY_MEDIUM 600
#define BEEP_FREQUENCY_LOW    300

#define NUM_BEEPS_HIGH   6
#define NUM_BEEPS_MEDIUM 4
#define NUM_BEEPS_LOW    2

#define BEEP_DURATION_MS 100
#define BEEP_GAP_MS      100

K_MEM_SLAB_DEFINE(audio_slab, BLOCK_SIZE, 8, 4);

int enable_speaker_pwr(const struct device *i2c_dev)
{
	int rc;
	uint8_t val;

	rc = i2c_reg_read_byte(i2c_dev, AXP192_ADDR, 0x12, &val);
	if (rc != 0) {
		LOG_ERR("AXP192 register read failed: %d", rc);
		return rc;
	}

	val |= 0x04; /* Enable EXTEN / LDO for speaker amplifier */

	rc = i2c_reg_write_byte(i2c_dev, AXP192_ADDR, 0x12, val);
	if (rc != 0) {
		LOG_ERR("AXP192 register write failed: %d", rc);
		return rc;
	}

	return 0;
}

/*
 * Fill a 16-bit PCM block with a square wave at the given frequency.
 * Both stereo channels carry the same signal.
 */
static void fill_square_wave(int16_t *buf,
			                 size_t   num_frames,
			                 uint32_t freq_hz,
			                 uint32_t *phase)
{
	uint32_t half_period = SAMPLE_RATE / (2 * freq_hz);

	for (size_t i = 0; i < num_frames; i++) {
		int16_t sample = (*phase < half_period) ? 8000 : -8000;
		*phase = (*phase + 1) % (2 * half_period);

		buf[i * NUM_CHANNELS]     = sample; /* left  */
		buf[i * NUM_CHANNELS + 1] = sample; /* right */
	}
}

/*
 * Transmit one beep of the given frequency and duration over I2S.
 */
static int play_beep(const struct device *i2s_dev,
                     uint32_t freq_hz,
                     uint32_t duration_ms)
{
    uint32_t total_frames = SAMPLE_RATE * duration_ms / 1000;
    uint32_t frames_sent  = 0;
    uint32_t phase        = 0;
    bool     started      = false;
    int      rc;

    while (frames_sent < total_frames) {
        void  *block;
        size_t block_frames = MIN(SAMPLES_PER_BLOCK,
                                  total_frames - frames_sent);
        size_t block_bytes  = block_frames * BYTES_PER_FRAME;

        rc = k_mem_slab_alloc(&audio_slab, &block, K_MSEC(200));
        if (rc != 0) {
            LOG_ERR("Audio block alloc failed: %d", rc);
            if (started) {
                i2s_trigger(i2s_dev, I2S_DIR_TX, I2S_TRIGGER_DROP);
            }
            return rc;
        }

        fill_square_wave((int16_t *)block, block_frames, freq_hz, &phase);

        rc = i2s_write(i2s_dev, block, block_bytes);
        if (rc != 0) {
            LOG_ERR("i2s_write failed: %d", rc);
            k_mem_slab_free(&audio_slab, block);
            i2s_trigger(i2s_dev, I2S_DIR_TX, I2S_TRIGGER_DROP);
            return rc;
        }

        frames_sent += block_frames;

        /* Start DMA after the first block is queued */
        if (!started) {
            rc = i2s_trigger(i2s_dev, I2S_DIR_TX, I2S_TRIGGER_START);
            if (rc != 0) {
                LOG_ERR("I2S trigger start failed: %d", rc);
                i2s_trigger(i2s_dev, I2S_DIR_TX, I2S_TRIGGER_DROP);
                return rc;
            }
            started = true;
        }
    }

    /* Wait for TX queue to drain before returning */
    i2s_trigger(i2s_dev, I2S_DIR_TX, I2S_TRIGGER_DRAIN);
    return 0;
}

/*
 * Play N beeps separated by a short gap.
 */
static void play_beeps(const struct device *i2s_dev,
		               uint32_t freq_hz,
		               uint32_t count)
{
	for (uint32_t i = 0; i < count; i++) {
		play_beep(i2s_dev, freq_hz, BEEP_DURATION_MS);
		k_msleep(BEEP_GAP_MS);
	}
}

void speak(void)
{
	int rc;

	const struct device *i2s_dev = DEVICE_DT_GET(I2S_NODE);
	const struct device *pmu_dev = DEVICE_DT_GET(PMU_NODE);

	if (!device_is_ready(i2s_dev)) {
		LOG_ERR("I2S device not ready");
		return;
	}

	if (!device_is_ready(pmu_dev)) {
		LOG_ERR("PMU I2C device not ready");
		return;
	}

	/* Power the amplifier before configuring I2S. */
	rc = enable_speaker_pwr(pmu_dev);
	if (rc != 0) {
		LOG_ERR("Failed to enable speaker power: %d", rc);
		return;
	}

	/* Configure I2S TX. */
	struct i2s_config cfg = {
		.word_size    = SAMPLE_BIT_WIDTH,
		.channels     = NUM_CHANNELS,
		.format       = I2S_FMT_DATA_FORMAT_I2S,
		.options      = I2S_OPT_BIT_CLK_MASTER | I2S_OPT_FRAME_CLK_MASTER,
		.frame_clk_freq = SAMPLE_RATE,
		.block_size   = BLOCK_SIZE,
		.timeout      = 1000,
		.mem_slab     = &audio_slab,
	};

	rc = i2s_configure(i2s_dev, I2S_DIR_TX, &cfg);
	if (rc != 0) {
		LOG_ERR("i2s_configure failed: %d", rc);
		return;
	}

	LOG_INF("Speaker thread started");

	while (1) {
		uint8_t risk_level;

		k_msgq_get(&speaker_risk_queue, &risk_level, K_FOREVER);

		switch (risk_level) {
		case RISK_LEVEL_DANGER:
			LOG_INF("Speaker: HIGH — 6 beeps at %d Hz",
				BEEP_FREQUENCY_HIGH);
			play_beeps(i2s_dev, BEEP_FREQUENCY_HIGH, NUM_BEEPS_HIGH);
			break;
		case RISK_LEVEL_WARNING:
			LOG_INF("Speaker: MEDIUM — 4 beeps at %d Hz",
				BEEP_FREQUENCY_MEDIUM);
			play_beeps(i2s_dev, BEEP_FREQUENCY_MEDIUM, NUM_BEEPS_MEDIUM);
			break;
		case RISK_LEVEL_SAFE:
			LOG_INF("Speaker: LOW — 2 beeps at %d Hz",
				BEEP_FREQUENCY_LOW);
			play_beeps(i2s_dev, BEEP_FREQUENCY_LOW, NUM_BEEPS_LOW);
			break;
		default:
			LOG_WRN("Unknown risk level %u — skipping", risk_level);
			continue;
		}
	}
}

K_THREAD_DEFINE(speak_id, SPEAKER_THREAD_STACK_SIZE, speak, NULL, NULL, NULL,
		        SPEAKER_THREAD_PRIORITY, 0, 0);