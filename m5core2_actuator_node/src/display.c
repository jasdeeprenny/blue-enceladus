/*
 * display.c
 *
 * Display thread for the M5Core2 actuator node.
 *
 * Reads actuator_command structs from actuator_command_queue and renders
 * aircraft state on the 320x240 IPS LCD via LVGL.
 *
 * Expected actuator_command fields are display-ready strings:
 *
 *   hex_id
 *   callsign
 *   risk
 *   distance_m
 *   bearing_deg
 *   cpa_distance_m
 *   cpa_time_s
 *   latitude
 *   longitude
 *   altitude_m
 *   speed_kts
 */

#include <zephyr/kernel.h>
#include <zephyr/device.h>
#include <zephyr/drivers/display.h>
#include <zephyr/logging/log.h>
#include <lvgl.h>
#include <string.h>

#include "common.h"
#include "display.h"

LOG_MODULE_REGISTER(display_thread, LOG_LEVEL_INF);

#define DISPLAY_NODE DT_CHOSEN(zephyr_display)

/* Screen dimensions for M5Core2 */
#define SCREEN_W  320
#define SCREEN_H  240

/* Banner height at top of screen */
#define BANNER_H  50

/* Left margin and row height for info labels */
#define LABEL_X       12
#define LABEL_COL2_X  130
#define LABEL_Y_START (BANNER_H + 8)
#define LABEL_ROW_H   26

/* Colours */
#define COL_BG          lv_color_hex(0x0A0A0F)
#define COL_RISK_HIGH   lv_color_hex(0xCC2200)
#define COL_RISK_MEDIUM lv_color_hex(0xDD6600)
#define COL_RISK_LOW    lv_color_hex(0x1A8C3A)
#define COL_RISK_NONE   lv_color_hex(0x333344)
#define COL_LABEL_KEY   lv_color_hex(0x6677AA)
#define COL_LABEL_VAL   lv_color_hex(0xEEEEFF)
#define COL_BANNER_TXT  lv_color_hex(0xFFFFFF)

/* --------------------------------------------------------------------------
 * LVGL widget handles
 * -------------------------------------------------------------------------- */

static lv_obj_t *banner;
static lv_obj_t *banner_label;

static lv_obj_t *val_callsign;
static lv_obj_t *val_hex;
static lv_obj_t *val_altitude;
static lv_obj_t *val_speed;
static lv_obj_t *val_distance;
static lv_obj_t *val_cpa_dist;
static lv_obj_t *val_cpa_time;

/* --------------------------------------------------------------------------
 * Helpers
 * -------------------------------------------------------------------------- */

static const char *safe_text(const char *s)
{
	if (s == NULL || s[0] == '\0') {
		return "---";
	}

	return s;
}

/* --------------------------------------------------------------------------
 * UI construction — called once at thread startup
 * -------------------------------------------------------------------------- */

static lv_obj_t *make_key_label(lv_obj_t *parent, int y, const char *text)
{
	lv_obj_t *lbl = lv_label_create(parent);

	lv_label_set_text(lbl, text);
	lv_obj_set_style_text_color(lbl, COL_LABEL_KEY, LV_PART_MAIN);
	lv_obj_set_style_text_font(lbl, &lv_font_montserrat_14, LV_PART_MAIN);
	lv_obj_set_pos(lbl, LABEL_X, y);

	return lbl;
}

static lv_obj_t *make_val_label(lv_obj_t *parent, int y)
{
	lv_obj_t *lbl = lv_label_create(parent);

	lv_label_set_text(lbl, "---");
	lv_obj_set_style_text_color(lbl, COL_LABEL_VAL, LV_PART_MAIN);
	lv_obj_set_style_text_font(lbl, &lv_font_montserrat_14, LV_PART_MAIN);
	lv_obj_set_pos(lbl, LABEL_COL2_X, y);

	return lbl;
}

static void ui_init(void)
{
	lv_obj_t *scr = lv_scr_act();

	/* Background */
	lv_obj_set_style_bg_color(scr, COL_BG, LV_PART_MAIN);
	lv_obj_set_style_bg_opa(scr, LV_OPA_COVER, LV_PART_MAIN);

	/* ---- Banner ---- */
	banner = lv_obj_create(scr);
	lv_obj_set_size(banner, SCREEN_W, BANNER_H);
	lv_obj_set_pos(banner, 0, 0);
	lv_obj_set_style_bg_color(banner, COL_RISK_NONE, LV_PART_MAIN);
	lv_obj_set_style_bg_opa(banner, LV_OPA_COVER, LV_PART_MAIN);
	lv_obj_set_style_border_width(banner, 0, LV_PART_MAIN);
	lv_obj_set_style_radius(banner, 0, LV_PART_MAIN);
	lv_obj_set_style_pad_all(banner, 0, LV_PART_MAIN);

	banner_label = lv_label_create(banner);
	lv_label_set_text(banner_label, "AWAITING DATA");
	lv_obj_set_style_text_color(banner_label, COL_BANNER_TXT, LV_PART_MAIN);
	lv_obj_set_style_text_font(banner_label, &lv_font_montserrat_20, LV_PART_MAIN);
	lv_obj_align(banner_label, LV_ALIGN_CENTER, 0, 0);

	/* ---- Divider line ---- */
	lv_obj_t *line = lv_obj_create(scr);

	lv_obj_set_size(line, SCREEN_W, 1);
	lv_obj_set_pos(line, 0, BANNER_H);
	lv_obj_set_style_bg_color(line, COL_LABEL_KEY, LV_PART_MAIN);
	lv_obj_set_style_border_width(line, 0, LV_PART_MAIN);
	lv_obj_set_style_radius(line, 0, LV_PART_MAIN);

	/* ---- Info rows ---- */
	int y = LABEL_Y_START;

	make_key_label(scr, y, "CALLSIGN");
	val_callsign = make_val_label(scr, y);
	y += LABEL_ROW_H;

	make_key_label(scr, y, "HEX");
	val_hex = make_val_label(scr, y);
	y += LABEL_ROW_H;

	make_key_label(scr, y, "ALTITUDE");
	val_altitude = make_val_label(scr, y);
	y += LABEL_ROW_H;

	make_key_label(scr, y, "SPEED");
	val_speed = make_val_label(scr, y);
	y += LABEL_ROW_H;

	make_key_label(scr, y, "DISTANCE");
	val_distance = make_val_label(scr, y);
	y += LABEL_ROW_H;

	make_key_label(scr, y, "CPA_DIST");
	val_cpa_dist = make_val_label(scr, y);
	y += LABEL_ROW_H;

	make_key_label(scr, y, "CPA_TIME");
	val_cpa_time = make_val_label(scr, y);
}

/* --------------------------------------------------------------------------
 * UI update — called each time a new command arrives
 * -------------------------------------------------------------------------- */

static void ui_update(const struct display_command *cmd)
{
	lv_color_t banner_color;
	const char *risk_text;

	if (cmd == NULL) {
		return;
	}

	/* Do not silently show SAFE for unknown risk. That hides bad data. */
	if (strcmp(cmd->risk, "DANGER") == 0) {
		banner_color = COL_RISK_HIGH;
		risk_text = "DANGER";
	} else if (strcmp(cmd->risk, "WARNING") == 0) {
		banner_color = COL_RISK_MEDIUM;
		risk_text = "WARNING";
	} else if (strcmp(cmd->risk, "SAFE") == 0) {
		banner_color = COL_RISK_LOW;
		risk_text = "SAFE";
	} else {
		banner_color = COL_RISK_NONE;
		risk_text = "UNKNOWN";
	}

	lv_obj_set_style_bg_color(banner, banner_color, LV_PART_MAIN);
	lv_label_set_text(banner_label, risk_text);

	lv_label_set_text(val_callsign, safe_text(cmd->callsign));
	lv_label_set_text(val_hex, safe_text(cmd->hex_id));

	lv_label_set_text_fmt(val_altitude, "%s m", safe_text(cmd->altitude_m));
	lv_label_set_text_fmt(val_speed, "%s kts", safe_text(cmd->speed_kts));
	lv_label_set_text_fmt(val_distance, "%s m", safe_text(cmd->distance_m));
	lv_label_set_text_fmt(val_cpa_dist, "%s m", safe_text(cmd->cpa_distance_m));
	lv_label_set_text_fmt(val_cpa_time, "%s s", safe_text(cmd->cpa_time_s));
}

void display_thread(void)
{
	const struct device *display_dev = DEVICE_DT_GET(DISPLAY_NODE);

	if (!device_is_ready(display_dev)) {
		LOG_ERR("Display device not ready");
		return;
	}

	display_blanking_off(display_dev);

	lv_init();

	ui_init();
	lv_task_handler();

	LOG_INF("Display thread started");

	while (1) {
		struct display_command cmd;

		if (k_msgq_get(&display_command_queue, &cmd, K_MSEC(20)) == 0) {
			LOG_INF("Display: updating for hex=%s risk=%s",
				cmd.hex_id,
				cmd.risk);

			ui_update(&cmd);
		}

		lv_task_handler();
	}
}

K_THREAD_DEFINE(display_tid,
		DISPLAY_THREAD_STACK_SIZE,
		display_thread,
		NULL, NULL, NULL,
		DISPLAY_THREAD_PRIORITY,
		0,
		0);

