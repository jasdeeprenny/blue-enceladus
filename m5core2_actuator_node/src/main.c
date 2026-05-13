#include <zephyr/kernel.h>
#include <zephyr/net/net_if.h>
#include <zephyr/net/net_ip.h>
#include <zephyr/net/net_mgmt.h>
#include <zephyr/net/wifi_mgmt.h>
#include <zephyr/net/socket.h>
#include <zephyr/data/json.h>
#include <zephyr/drivers/display.h>

#include <lvgl.h>
#include <stdio.h>
#include <string.h>
#include <errno.h>
#include <stdlib.h>
#include <stdbool.h>

#define WIFI_SSID      "Simar"
#define WIFI_PASS      "Simar_Hotspot"
#define LISTEN_PORT    5005
#define RECV_BUF_SIZE  256

#define SCREEN_W       320
#define SCREEN_H       240

#define COORD_X_MIN    0.0
#define COORD_X_MAX    3.4
#define COORD_Y_MIN    0.0
#define COORD_Y_MAX    8.3

#define CANVAS_X       12
#define CANVAS_Y       12
#define CANVAS_W       (SCREEN_W - 24)
#define CANVAS_H       120

#define DOT_SIZE       10
#define MAX_BEACON_DOTS 13

struct position {
    int32_t x;
    int32_t y;
    int32_t x_k;
    int32_t y_k;
};

static const struct json_obj_descr position_descr[] = {
    JSON_OBJ_DESCR_PRIM(struct position, x, JSON_TOK_NUMBER),
    JSON_OBJ_DESCR_PRIM(struct position, y, JSON_TOK_NUMBER),
    JSON_OBJ_DESCR_PRIM(struct position, x_k, JSON_TOK_NUMBER),
    JSON_OBJ_DESCR_PRIM(struct position, y_k, JSON_TOK_NUMBER),
};

static lv_obj_t *dot;
static lv_obj_t *dot_k;
static lv_obj_t *label_mode;
static lv_obj_t *label_packet;
static lv_obj_t *label_wifi;
static lv_obj_t *label_ip;
static lv_obj_t *label_y_dim;
static lv_obj_t *label_corner_a;


static lv_obj_t *beacon_dots[MAX_BEACON_DOTS];
static int beacon_dot_count = 0;

static volatile bool ip_assigned = false;
static volatile bool wifi_connected = false;
static volatile bool reconnect_requested = false;
static struct net_mgmt_event_callback net_cb;

static int coord_to_screen_x(double y_val)
{
    double ratio = (y_val - COORD_Y_MIN) / (COORD_Y_MAX - COORD_Y_MIN);
    ratio = ratio < 0.0 ? 0.0 : ratio > 1.0 ? 1.0 : ratio;
    return CANVAS_X + (int)(ratio * CANVAS_W) - (DOT_SIZE / 2);
}

static int coord_to_screen_y(double x_val)
{
    double ratio = 1.0 - (x_val - COORD_X_MIN) / (COORD_X_MAX - COORD_X_MIN);
    ratio = ratio < 0.0 ? 0.0 : ratio > 1.0 ? 1.0 : ratio;
    return CANVAS_Y + (int)(ratio * CANVAS_H) - (DOT_SIZE / 2);
}

static void set_beacon_dots_visible(bool visible)
{
    for (int i = 0; i < beacon_dot_count; i++) {
        if (beacon_dots[i] == NULL) {
            continue;
        }

        if (visible) {
            lv_obj_clear_flag(beacon_dots[i], LV_OBJ_FLAG_HIDDEN);
        } else {
            lv_obj_add_flag(beacon_dots[i], LV_OBJ_FLAG_HIDDEN);
        }
    }
}

static void set_dimension_labels_visible(bool visible)
{
    if (visible) {
        lv_obj_clear_flag(label_y_dim, LV_OBJ_FLAG_HIDDEN);
        lv_obj_clear_flag(label_corner_a, LV_OBJ_FLAG_HIDDEN);
    } else {
        lv_obj_add_flag(label_y_dim, LV_OBJ_FLAG_HIDDEN);
        lv_obj_add_flag(label_corner_a, LV_OBJ_FLAG_HIDDEN);
    }
}

static void show_xy_mode(double px, double py, double px_k, double py_k)
{
    char xy_str[128];

    snprintf(xy_str, sizeof(xy_str),
            "#ffff00 X:%d.%02dm|Y:%d.%02dm# | Xk:%d.%02dm|Yk:%d.%02dm",
            (int)px, abs((int)(px * 100) % 100),
            (int)py, abs((int)(py * 100) % 100),
            (int)px_k, abs((int)(px_k * 100) % 100),
            (int)py_k, abs((int)(py_k * 100) % 100));

    lv_label_set_text(label_mode, xy_str);

    set_beacon_dots_visible(true);
    set_dimension_labels_visible(true);
    lv_obj_clear_flag(dot, LV_OBJ_FLAG_HIDDEN);
    lv_obj_clear_flag(dot_k, LV_OBJ_FLAG_HIDDEN);
    lv_obj_add_flag(label_packet, LV_OBJ_FLAG_HIDDEN);

    lv_task_handler();
}

static void show_sniffer_mode(const char *src_ip, uint16_t src_port, const char *payload)
{
    char packet_text[512];

    lv_label_set_text(label_mode, "Sniffer Mode");

    snprintf(packet_text, sizeof(packet_text),
             "From: %s:%u\n%s",
             src_ip, src_port, payload);

    lv_label_set_text(label_packet, packet_text);

    set_beacon_dots_visible(false);
    set_dimension_labels_visible(false);
    lv_obj_add_flag(dot, LV_OBJ_FLAG_HIDDEN);
    lv_obj_add_flag(dot_k, LV_OBJ_FLAG_HIDDEN);    
    lv_obj_clear_flag(label_packet, LV_OBJ_FLAG_HIDDEN);

    lv_task_handler();
}

static void update_ip_label(void)
{
    struct net_if *iface = net_if_get_default();
    ip_assigned = false;

    if (iface && iface->config.ip.ipv4) {
        struct net_if_ipv4 *ipv4 = iface->config.ip.ipv4;
        for (int i = 0; i < NET_IF_MAX_IPV4_ADDR; i++) {
            if (ipv4->unicast[i].ipv4.is_used) {
                char buf[NET_IPV4_ADDR_LEN];
                char ip_str[64];

                net_addr_ntop(AF_INET,
                              &ipv4->unicast[i].ipv4.address.in_addr,
                              buf, sizeof(buf));

                snprintf(ip_str, sizeof(ip_str), "IP: %s", buf);
                lv_label_set_text(label_ip, ip_str);
                lv_label_set_text(label_wifi, "WiFi: Connected");
                printk("IP: %s\n", buf);

                ip_assigned = true;
                wifi_connected = true;
                break;
            }
        }
    }

    if (!ip_assigned) {
        lv_label_set_text(label_ip, "IP: Not assigned");
    }

    lv_task_handler();
}

static int wifi_request_connect(void)
{
    struct net_if *iface = net_if_get_default();

    if (!iface) {
        lv_label_set_text(label_wifi, "WiFi: No interface");
        lv_task_handler();
        return -ENODEV;
    }

    struct wifi_connect_req_params params = {
        .ssid        = WIFI_SSID,
        .ssid_length = strlen(WIFI_SSID),
        .psk         = WIFI_PASS,
        .psk_length  = strlen(WIFI_PASS),
        .security    = WIFI_SECURITY_TYPE_PSK,
        .channel     = WIFI_CHANNEL_ANY,
        .mfp         = WIFI_MFP_OPTIONAL,
    };

    lv_label_set_text(label_wifi, "WiFi: Connecting...");
    lv_task_handler();

    return net_mgmt(NET_REQUEST_WIFI_CONNECT, iface, &params, sizeof(params));
}

static void net_event_handler(struct net_mgmt_event_callback *cb,
                              uint64_t event, struct net_if *iface)
{
    ARG_UNUSED(iface);

    if (event == NET_EVENT_WIFI_CONNECT_RESULT) {
        const struct wifi_status *s = (const struct wifi_status *)cb->info;

        if (s && s->status == 0) {
            wifi_connected = true;
            reconnect_requested = false;
            lv_label_set_text(label_wifi, "WiFi: Connected");
            printk("WiFi connected\n");
        } else {
            wifi_connected = false;
            ip_assigned = false;
            reconnect_requested = true;
            lv_label_set_text(label_wifi, "WiFi: Failed, retrying...");
            lv_label_set_text(label_ip, "IP: Not assigned");
            printk("WiFi connection failed\n");
        }
    } else if (event == NET_EVENT_WIFI_DISCONNECT_RESULT) {
        wifi_connected = false;
        ip_assigned = false;
        reconnect_requested = true;
        lv_label_set_text(label_wifi, "WiFi: Disconnected, retrying...");
        lv_label_set_text(label_ip, "IP: Not assigned");
        printk("WiFi disconnected\n");
    } else if (event == NET_EVENT_IPV4_ADDR_ADD ||
               event == NET_EVENT_IPV4_DHCP_BOUND) {
        update_ip_label();
    }

    lv_task_handler();
}

static void wifi_init_events(void)
{
    net_mgmt_init_event_callback(&net_cb, net_event_handler,
                                 NET_EVENT_WIFI_CONNECT_RESULT |
                                 NET_EVENT_WIFI_DISCONNECT_RESULT |
                                 NET_EVENT_IPV4_ADDR_ADD |
                                 NET_EVENT_IPV4_DHCP_BOUND);
    net_mgmt_add_event_callback(&net_cb);
}

static void create_beacon_dot(lv_obj_t *parent, int x, int y)
{
    lv_obj_t *d = lv_obj_create(parent);
    lv_obj_set_size(d, 8, 8);
    lv_obj_set_style_bg_color(d, lv_color_make(0, 0, 255), 0);
    lv_obj_set_style_radius(d, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_border_width(d, 0, 0);
    lv_obj_set_pos(d, x - 4, y - 4);

    if (beacon_dot_count < MAX_BEACON_DOTS) {
        beacon_dots[beacon_dot_count++] = d;
    }
}

static void udp_receive_loop(void)
{
    int sock = -1;
    char buf[RECV_BUF_SIZE];

    while (1) {
        if (reconnect_requested || (!wifi_connected && !ip_assigned)) {
            int ret = wifi_request_connect();
            if (ret) {
                printk("WiFi connect request failed: %d\n", ret);
            }

            reconnect_requested = false;

            for (int i = 0; i < 20; i++) {
                update_ip_label();
                if (ip_assigned) {
                    break;
                }
                k_msleep(250);
            }
        }

        if (!ip_assigned) {
            lv_task_handler();
            k_msleep(200);
            continue;
        }

        if (sock < 0) {
            sock = zsock_socket(AF_INET, SOCK_DGRAM, IPPROTO_UDP);
            if (sock < 0) {
                lv_label_set_text(label_wifi, "UDP: Socket error");
                lv_task_handler();
                k_msleep(1000);
                continue;
            }

            struct timeval timeout = {
                .tv_sec = 0,
                .tv_usec = 200000
            };

            zsock_setsockopt(sock, SOL_SOCKET, SO_RCVTIMEO,
                             &timeout, sizeof(timeout));

            struct sockaddr_in addr = {
                .sin_family      = AF_INET,
                .sin_port        = htons(LISTEN_PORT),
                .sin_addr.s_addr = htonl(INADDR_ANY),
            };

            if (zsock_bind(sock, (struct sockaddr *)&addr, sizeof(addr)) < 0) {
                lv_label_set_text(label_wifi, "UDP: Bind error");
                lv_task_handler();
                zsock_close(sock);
                sock = -1;
                k_msleep(1000);
                continue;
            }

            printk("Listening on port %d\n", LISTEN_PORT);
        }

        struct sockaddr_in src;
        socklen_t srclen = sizeof(src);
        int len = zsock_recvfrom(sock, buf, sizeof(buf) - 1, 0,
                                 (struct sockaddr *)&src, &srclen);

        if (len < 0) {
            if (!ip_assigned || !wifi_connected) {
                zsock_close(sock);
                sock = -1;
            }
            lv_task_handler();
            k_msleep(50);
            continue;
        }

        if (len == 0) {
            continue;
        }

        buf[len] = '\0';

        char src_ip[NET_IPV4_ADDR_LEN] = {0};
        net_addr_ntop(AF_INET, &src.sin_addr, src_ip, sizeof(src_ip));
        uint16_t src_port = ntohs(src.sin_port);

        struct position pos = {0};
        int parse_ret = json_obj_parse(buf, len, position_descr,
                                       ARRAY_SIZE(position_descr), &pos);

        if (parse_ret >= 0) {
            double px = pos.x / 1000.0;
            double py = pos.y / 1000.0;
            double px_k = pos.x_k / 1000.0;
            double py_k = pos.y_k / 1000.0;

            printk("packet from %s:%u -> x=%d.%03d y=%d.%03d x_k=%d.%03d y_k=%d.%03d\n",
                   src_ip, src_port,
                   (int)px, abs((int)(px * 1000) % 1000),
                   (int)py, abs((int)(py * 1000) % 1000),
                   (int)px_k, abs((int)(px_k * 1000) % 1000),
                   (int)py_k, abs((int)(py_k * 1000) % 1000));

            lv_obj_set_pos(dot, coord_to_screen_x(py), coord_to_screen_y(px));
            lv_obj_set_pos(dot_k, coord_to_screen_x(py_k), coord_to_screen_y(px_k));
            show_xy_mode(px, py, px_k, py_k);
        } else {
            printk("[SNIFFER] %s:%u -> %s\n", src_ip, src_port, buf);
            show_sniffer_mode(src_ip, src_port, buf);
        }

        lv_task_handler();
    }
}

int main(void)
{
    const struct device *display = DEVICE_DT_GET(DT_CHOSEN(zephyr_display));
    if (display) {
        display_blanking_off(display);
    }

    lv_init();

    lv_obj_t *screen = lv_scr_act();
    lv_obj_set_style_bg_color(screen, lv_color_black(), 0);

    static lv_point_precise_t border[5] = {
        {CANVAS_X,            CANVAS_Y},
        {CANVAS_X + CANVAS_W, CANVAS_Y},
        {CANVAS_X + CANVAS_W, CANVAS_Y + CANVAS_H},
        {CANVAS_X,            CANVAS_Y + CANVAS_H},
        {CANVAS_X,            CANVAS_Y},
    };

    lv_obj_t *border_line = lv_line_create(screen);
    lv_line_set_points(border_line, border, 5);
    lv_obj_set_style_line_color(border_line, lv_color_white(), 0);
    lv_obj_set_style_line_width(border_line, 2, 0);

    for (int c = 0; c < 5; c++) {
        int px = CANVAS_X + (c * CANVAS_W) / 4;
        create_beacon_dot(screen, px, CANVAS_Y);
        create_beacon_dot(screen, px, CANVAS_Y + CANVAS_H);
    }

    create_beacon_dot(screen, CANVAS_X, CANVAS_Y + CANVAS_H / 2);
    create_beacon_dot(screen, CANVAS_X + CANVAS_W, CANVAS_Y + CANVAS_H / 2);
    create_beacon_dot(screen, CANVAS_X + CANVAS_W / 2, CANVAS_Y + CANVAS_H / 2);

    label_y_dim = lv_label_create(screen);
    lv_label_set_text(label_y_dim, "8.3 m x 3.4 m");
    lv_obj_set_style_text_color(label_y_dim, lv_color_white(), 0);
    lv_obj_align_to(label_y_dim, border_line, LV_ALIGN_OUT_BOTTOM_MID, 0, 6);

    label_corner_a = lv_label_create(screen);
    lv_label_set_text(label_corner_a, "A");
    lv_obj_set_style_text_color(label_corner_a, lv_color_make(255, 255, 0), 0);
    lv_obj_set_pos(label_corner_a, CANVAS_X + 2, CANVAS_Y + CANVAS_H - 18);

    dot = lv_obj_create(screen);
    lv_obj_set_size(dot, DOT_SIZE, DOT_SIZE);
    lv_obj_set_style_bg_color(dot, lv_color_make(255, 255, 0), 0); // yellow
    lv_obj_set_style_radius(dot, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_border_width(dot, 0, 0);
    lv_obj_set_pos(dot, coord_to_screen_x(0.0), coord_to_screen_y(0.0));

    dot_k = lv_obj_create(screen);
    lv_obj_set_size(dot_k, DOT_SIZE, DOT_SIZE);
    lv_obj_set_style_bg_color(dot_k, lv_color_make(255, 0, 0), 0); // red
    lv_obj_set_style_radius(dot_k, LV_RADIUS_CIRCLE, 0);
    lv_obj_set_style_border_width(dot_k, 0, 0);
    lv_obj_set_pos(dot_k, coord_to_screen_x(0.0), coord_to_screen_y(0.0));

    label_mode = lv_label_create(screen);
    lv_label_set_text(label_mode, "#ffff00 X:--m|Y:--m# | Xk:--m|Yk:--m");
    lv_label_set_recolor(label_mode, true);
    lv_obj_set_style_text_color(label_mode, lv_color_make(255, 0, 0), 0);
    lv_obj_set_width(label_mode, 300);
    lv_obj_set_style_text_align(label_mode, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_align(label_mode, LV_ALIGN_TOP_MID, 0, 165);

    label_packet = lv_label_create(screen);
    lv_label_set_text(label_packet, "");
    lv_obj_set_style_text_color(label_packet, lv_color_white(), 0);
    lv_obj_set_width(label_packet, CANVAS_W - 10);
    lv_label_set_long_mode(label_packet, LV_LABEL_LONG_WRAP);
    lv_obj_set_style_text_align(label_packet, LV_TEXT_ALIGN_LEFT, 0);
    lv_obj_set_pos(label_packet, CANVAS_X + 5, CANVAS_Y + 5);
    lv_obj_add_flag(label_packet, LV_OBJ_FLAG_HIDDEN);

    label_wifi = lv_label_create(screen);
    lv_label_set_text(label_wifi, "WiFi: Initialising...");
    lv_obj_set_style_text_color(label_wifi, lv_color_make(180, 220, 0), 0);
    lv_obj_set_width(label_wifi, 300);
    lv_obj_set_style_text_align(label_wifi, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_align(label_wifi, LV_ALIGN_TOP_MID, 0, 185);

    label_ip = lv_label_create(screen);
    lv_label_set_text(label_ip, "IP: Not assigned");
    lv_obj_set_style_text_color(label_ip, lv_color_make(0, 180, 255), 0);
    lv_obj_set_width(label_ip, 300);
    lv_obj_set_style_text_align(label_ip, LV_TEXT_ALIGN_CENTER, 0);
    lv_obj_align(label_ip, LV_ALIGN_TOP_MID, 0, 205);

    lv_task_handler();

    wifi_init_events();
    reconnect_requested = true;
    udp_receive_loop();

    return 0;
}