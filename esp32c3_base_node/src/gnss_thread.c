#include <zephyr/kernel.h>
#include <zephyr/sys/printk.h>
#include <zephyr/device.h>
#include <zephyr/drivers/i2c.h>
#include <errno.h>
#include <string.h>
#include <stdlib.h>

#include "gnss_thread.h"

#define GNSS_STACKSIZE              4096
#define GNSS_PRIORITY               5     

#define REQUIRED_GOOD_FIXES         5
#define MIN_SATS                    4
#define MAX_HDOP_X100               300

#define SAM_M8Q_I2C_ADDR            0x42
#define SAM_M8Q_REG_BYTES_AVAIL     0xFD
#define SAM_M8Q_REG_STREAM          0xFF
#define GNSS_READ_CHUNK_SIZE 128
#define GNSS_MAX_BYTES_PER_POLL 2048
#define NMEA_SENTENCE_MAX_LEN 96

BaseLocation base_location = {
    .locked = true,

    .latitude_e7 = -274997000,     // -27.4997000
    .longitude_e7 = 1530147000,    // 153.0147000

    .geofence_radius_m = 500.0f,
    .warning_radius_m = 2000.0f,

    .danger_lookahead_s = 60.0f,
    .warning_lookahead_s = 120.0f
};


// GNSS base location state vars
static bool base_locked = false;

static int32_t locked_lat_e7 = 0;
static int32_t locked_lon_e7 = 0;
static int32_t locked_alt_mm = 0;

static int64_t sum_lat_e7 = 0;
static int64_t sum_lon_e7 = 0;
static int64_t sum_alt_mm = 0;
static uint8_t good_fix_count = 0;

static const struct device *i2c_dev = DEVICE_DT_GET(DT_NODELABEL(i2c0));

static bool nmea_is_gga(const char *sentence)
{
    if (sentence == NULL) {
        return false;
    }

    /*
     * Examples:
     * $GNGGA,...
     * $GPGGA,...
     *
     * sentence[0] = '$'
     * sentence[1..2] = talker ID, e.g. GN or GP
     * sentence[3..5] = message type, e.g. GGA
     */
    return sentence[0] == '$' &&
           sentence[3] == 'G' &&
           sentence[4] == 'G' &&
           sentence[5] == 'A';
}

static bool nmea_feed_byte(uint8_t byte, char *sentence_out, size_t out_size) {
    static char buffer[NMEA_SENTENCE_MAX_LEN];
    static size_t index = 0;
    static bool collecting = false;

    if (byte == '$') {
        collecting = true;
        index = 0;
        buffer[index++] = '$';
        return false;
    }

    if (!collecting) {
        return false;
    }

    if (byte == '\r') {
        return false;
    }

    if (byte == '\n') {
        buffer[index] = '\0';

        strncpy(sentence_out, buffer, out_size - 1);
        sentence_out[out_size - 1] = '\0';

        collecting = false;
        index = 0;

        return true;
    }

    if (index >= sizeof(buffer) - 1) {
        collecting = false;
        index = 0;
        return false;
    }

    buffer[index++] = (char)byte;
    return false;
}

static int sam_m8q_read_stream(uint8_t *buf, size_t len) {
    if (buf == NULL || len == 0) {
        return 0;
    }

    int ret = i2c_burst_read(i2c_dev, SAM_M8Q_I2C_ADDR, SAM_M8Q_REG_STREAM, buf, len);

    if (ret != 0) {
        return ret;
    }

    return (int)len;
}

static void scan_i2c_bus(void)
{
    printk("Scanning I2C bus...\n");

    for (uint8_t addr = 0x08; addr < 0x78; addr++) {
        uint8_t dummy = 0;
        int ret = i2c_write(i2c_dev, &dummy, 0, addr);

        if (ret == 0) {
            printk("Found I2C device at 0x%02x\n", addr);
        }
    }

    printk("I2C scan done\n");
}

static int sam_m8q_read_available_bytes(uint16_t *available) {

    uint8_t reg = SAM_M8Q_REG_BYTES_AVAIL;
    uint8_t buf[2];
    int ret;

    if (available == NULL) {
        return -EINVAL;
    }

    ret = i2c_write_read(i2c_dev,
                         SAM_M8Q_I2C_ADDR,
                         &reg,
                         sizeof(reg),
                         buf,
                         sizeof(buf));

    if (ret != 0) {
        return ret;
    }

    *available = ((uint16_t)buf[0] << 8) | buf[1];
    
    return 0;
}

bool gnss_base_is_locked(void)
{
    bool locked;

    // k_mutex_lock(&gnss_mutex, K_FOREVER);
    locked = base_locked;
    // k_mutex_unlock(&gnss_mutex);

    return locked;
}

static int split_nmea_fields(char *sentence, char *fields[], int max_fields)
{
    int count = 0;
    char *p = sentence;

    if (sentence == NULL || fields == NULL || max_fields <= 0) {
        return 0;
    }

    fields[count++] = p;

    while (*p != '\0' && count < max_fields) {
        if (*p == ',') {
            *p = '\0';
            fields[count++] = p + 1;
        }
        p++;
    }

    return count;
}

static bool gga_sentence_is_usable(const char *sentence)
{
    char copy[NMEA_SENTENCE_MAX_LEN];
    char *fields[16];
    int field_count;

    if (sentence == NULL) {
        return false;
    }

    strncpy(copy, sentence, sizeof(copy) - 1);
    copy[sizeof(copy) - 1] = '\0';

    char *star = strchr(copy, '*');
    if (star != NULL) {
        *star = '\0';
    }

    field_count = split_nmea_fields(copy, fields, 16);

    if (field_count < 9) {
        //printk("GGA parse failed: not enough fields, count=%d\n", field_count);
        return false;
    }

    int fix_quality = atoi(fields[6]);
    int num_sats = atoi(fields[7]);
    int hdop_x100 = (int)(atof(fields[8]) * 100.0f);

    
    // printk("GGA quality: fix=%d sats=%d hdop_x100=%d\n",
    //        fix_quality,
    //        num_sats,
    //        hdop_x100);

    if (fix_quality <= 0) {
        return false;
    }

    if (num_sats < MIN_SATS) {
        return false;
    }

    if (hdop_x100 > MAX_HDOP_X100) {
        return false;
    }

    return true;
}

static bool parse_nmea_coord_e7(const char *coord,
                                const char *hemisphere,
                                bool is_longitude,
                                int32_t *out_e7) {
    if (coord == NULL || hemisphere == NULL || out_e7 == NULL) {
        return false;
    }

    if (coord[0] == '\0' || hemisphere[0] == '\0') {
        return false;
    }

    /*
     * NMEA coordinate format:
     *
     * Latitude:  ddmm.mmmmm
     * Longitude: dddmm.mmmmm
     *
     * Example:
     *   2729.85012,S
     *   = 27 degrees + 29.85012 minutes South
     */
    double raw = atof(coord);

    int degrees;

    if (is_longitude) {
        degrees = (int)(raw / 100.0);
    } else {
        degrees = (int)(raw / 100.0);
    }

    double minutes = raw - ((double)degrees * 100.0);
    double decimal_degrees = (double)degrees + (minutes / 60.0);

    if (hemisphere[0] == 'S' || hemisphere[0] == 'W') {
        decimal_degrees = -decimal_degrees;
    } else if (hemisphere[0] != 'N' && hemisphere[0] != 'E') {
        return false;
    }

    double scaled = decimal_degrees * 10000000.0;

    if (scaled >= 0.0) {
        *out_e7 = (int32_t)(scaled + 0.5);
    } else {
        *out_e7 = (int32_t)(scaled - 0.5);
    }

    return true;
}

static bool parse_gga_position(const char *sentence,
                               int32_t *lat_e7,
                               int32_t *lon_e7,
                               int32_t *alt_mm)
{
    char copy[NMEA_SENTENCE_MAX_LEN];
    char *fields[16];
    int field_count;

    if (sentence == NULL || lat_e7 == NULL || lon_e7 == NULL || alt_mm == NULL) {
        return false;
    }

    strncpy(copy, sentence, sizeof(copy) - 1);
    copy[sizeof(copy) - 1] = '\0';

    /*
     * Remove checksum part so fields near the end do not contain *XX.
     */
    char *star = strchr(copy, '*');
    if (star != NULL) {
        *star = '\0';
    }

    field_count = split_nmea_fields(copy, fields, 16);

    /*
     * GGA fields:
     * 0: $GNGGA
     * 1: UTC time
     * 2: latitude
     * 3: N/S
     * 4: longitude
     * 5: E/W
     * 6: fix quality
     * 7: number of satellites
     * 8: HDOP
     * 9: altitude in metres
     */
    if (field_count < 10) {
        printk("GGA position parse failed: not enough fields, count=%d\n",
               field_count);
        return false;
    }

    if (!parse_nmea_coord_e7(fields[2], fields[3], false, lat_e7)) {
        printk("GGA position parse failed: bad latitude\n");
        return false;
    }

    if (!parse_nmea_coord_e7(fields[4], fields[5], true, lon_e7)) {
        printk("GGA position parse failed: bad longitude\n");
        return false;
    }

    double altitude_m = atof(fields[9]);
    double altitude_scaled = altitude_m * 1000.0;

    if (altitude_scaled >= 0.0) {
        *alt_mm = (int32_t)(altitude_scaled + 0.5);
    } else {
        *alt_mm = (int32_t)(altitude_scaled - 0.5);
    }

    return true;
}

static void process_base_candidate(int32_t lat_e7,
                                   int32_t lon_e7,
                                   int32_t alt_mm)
{

    sum_lat_e7 += lat_e7;
    sum_lon_e7 += lon_e7;
    sum_alt_mm += alt_mm;
    good_fix_count++;

    printk("GNSS base acquiring: %u/%u good fixes\n",
           good_fix_count,
           REQUIRED_GOOD_FIXES);

    if (good_fix_count >= REQUIRED_GOOD_FIXES) {
        locked_lat_e7 = (int32_t)(sum_lat_e7 / good_fix_count);
        locked_lon_e7 = (int32_t)(sum_lon_e7 / good_fix_count);
        locked_alt_mm = (int32_t)(sum_alt_mm / good_fix_count);

        base_locked = true;

        printk("GNSS base locked!\n");
        printk("Base lat_e7=%d lon_e7=%d alt_mm=%d\n",
               locked_lat_e7,
               locked_lon_e7,
               locked_alt_mm);
    }
}

static void handle_nmea_sentence(const char *sentence)
{
    if (!nmea_is_gga(sentence)) {
        return;
    }

    //printk("GGA sentence: %s\n", sentence);

    if (!gga_sentence_is_usable(sentence)) {
        //printk("GGA sentence is not usable yet\n");
        return;
    }

    int32_t lat_e7;
    int32_t lon_e7;
    int32_t alt_mm;

    if (!parse_gga_position(sentence, &lat_e7, &lon_e7, &alt_mm)) {
        printk("GGA position parse failed\n");
        return;
    }

    // printk("GGA position: lat_e7=%d lon_e7=%d alt_mm=%d\n",
    //        lat_e7,
    //        lon_e7,
    //        alt_mm);

    process_base_candidate(lat_e7, lon_e7, alt_mm);
}

static void gnss_drain_sam_stream(void)
{
    uint8_t buf[GNSS_READ_CHUNK_SIZE];
    char sentence[NMEA_SENTENCE_MAX_LEN];

    uint32_t total_read = 0;

    while (total_read < GNSS_MAX_BYTES_PER_POLL) {
        uint16_t available = 0;

        int ret = sam_m8q_read_available_bytes(&available);

        if (ret != 0) {
            printk("SAM-M8Q available read failed: %d\n", ret);
            return;
        }

        if (available == 0) {
            return;
        }

        size_t to_read = available;

        if (to_read > sizeof(buf)) {
            to_read = sizeof(buf);
        }

        if ((total_read + to_read) > GNSS_MAX_BYTES_PER_POLL) {
            to_read = GNSS_MAX_BYTES_PER_POLL - total_read;
        }

        ret = sam_m8q_read_stream(buf, to_read);

        if (ret < 0) {
            printk("SAM-M8Q stream read failed: %d\n", ret);
            return;
        }

        if (ret == 0) {
            return;
        }

        for (int i = 0; i < ret; i++) {
            if (nmea_feed_byte(buf[i], sentence, sizeof(sentence))) {
                handle_nmea_sentence(sentence);
            }
        }

        total_read += ret;
    }
}


static void gnss_thread(void *p1, void *p2, void *p3) {
    ARG_UNUSED(p1);
    ARG_UNUSED(p2);
    ARG_UNUSED(p3);

    if (!device_is_ready(i2c_dev)) {
        printk("GNSS: I2C bus is not ready.\n");
        return;
    }

    printk("GNSS: I2C bus is ready\n");

    while (1) {
        
        gnss_drain_sam_stream();

        if (!gnss_base_is_locked()) {
            // before base location is locked:
                // poll SAM every 100ms
                // read NMEA bytes
                // parse GNSS fixes
                // lock base location if 'reliable'
            
            uint16_t available = 0;
            int ret = sam_m8q_read_available_bytes(&available);

            if (ret != 0) {
                //printk("SAM-M8Q read available failed: %d\n", ret);
                k_sleep(K_MSEC(100));
                continue;
            }

            //printk("SAM-M8Q available bytes: %u\n", available);
            
            //printk("GNSS: base not locked, polling fast\n");
            k_sleep(K_MSEC(100));
        } else {
            // after base location is locked (polling SAM for heartbeat)
                // poll SAM every 1s
                // DON't update base location
            
            //printk("GNSS: base locked, polling slow\n");
            k_sleep(K_MSEC(1000));
        }
    }
}

// K_MUTEX_DEFINE(gnss_mutex);

K_THREAD_DEFINE(gnss_thread_id, GNSS_STACKSIZE, 
                gnss_thread, NULL, NULL, NULL, 
                GNSS_PRIORITY, 
                0, 
                0);