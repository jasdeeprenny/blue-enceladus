/*
 * main.c — M5Core2 actuator node
 *
 * Subscribes to actuator/cmd, decodes each command, and fans the result
 * out to two queues:
 *   actuator_command_queue  → display thread (full struct)
 *   risk_queue              → speaker + vibrator threads (uint32_t level)
 */

#include <errno.h>
#include <string.h>
#include <stdbool.h>

#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>
#include <zephyr/net/mqtt.h>
#include <zephyr/net/net_if.h>
#include <zephyr/net/net_mgmt.h>
#include <zephyr/net/wifi_mgmt.h>
#include <zephyr/net/net_event.h>
#include <zephyr/drivers/display.h>

#include "common.h"
#include "mqtt_client.h"
#include "json_utils.h"

LOG_MODULE_REGISTER(app_main, LOG_LEVEL_DBG);

#define ACTUATOR_TOPIC "skyguard/actuator/command"

#define WIFI_SSID "iPhone"
#define WIFI_PSK  "Ks201106"

static struct mqtt_client client_ctx;

static struct net_mgmt_event_callback wifi_cb;
static struct net_mgmt_event_callback ipv4_cb;

K_SEM_DEFINE(wifi_connected_sem, 0, 1);
K_SEM_DEFINE(ipv4_bound_sem,     0, 1);

static volatile bool wifi_connected;
static volatile bool ipv4_ready;

static void wifi_event_handler(struct net_mgmt_event_callback *cb,
			       uint64_t mgmt_event,
			       struct net_if *iface)
{
	switch (mgmt_event) {
	case NET_EVENT_WIFI_CONNECT_RESULT:
		LOG_INF("Wi-Fi connected");
		wifi_connected = true;
		k_sem_give(&wifi_connected_sem);
		break;

	case NET_EVENT_WIFI_DISCONNECT_RESULT:
		LOG_INF("Wi-Fi disconnected");
		wifi_connected = false;
		ipv4_ready = false;
		k_sem_reset(&wifi_connected_sem);
        k_sem_reset(&ipv4_bound_sem);
		break;

	default:
		break;
	}
}

static void ipv4_event_handler(struct net_mgmt_event_callback *cb,
			       uint64_t mgmt_event,
			       struct net_if *iface)
{
	char addr[NET_IPV4_ADDR_LEN];
	struct net_if_ipv4 *ipv4 = iface->config.ip.ipv4;

	if (mgmt_event != NET_EVENT_IPV4_DHCP_BOUND) {
		return;
	}

	if (ipv4 == NULL) {
		return;
	}

	net_addr_ntop(AF_INET,
		      &ipv4->unicast[0].ipv4.address.in_addr,
		      addr,
		      sizeof(addr));

	LOG_INF("DHCP bound, IPv4 address: %s", addr);
	ipv4_ready = true;
	k_sem_give(&ipv4_bound_sem);
}

static int wifi_connect_blocking(void)
{
	int rc;
	struct net_if *iface = net_if_get_default();

	if (iface == NULL) {
		LOG_ERR("No default network interface");
		return -ENODEV;
	}

	k_sem_reset(&wifi_connected_sem);
    k_sem_reset(&ipv4_bound_sem);

	struct wifi_connect_req_params wifi_params = {
		.ssid        = WIFI_SSID,
		.ssid_length = strlen(WIFI_SSID),
		.psk         = WIFI_PSK,
		.psk_length  = strlen(WIFI_PSK),
		.channel     = WIFI_CHANNEL_ANY,
		.security    = WIFI_SECURITY_TYPE_PSK,
		.band        = WIFI_FREQ_BAND_2_4_GHZ,
	};

	LOG_INF("Connecting to Wi-Fi SSID: %s", WIFI_SSID);

	rc = net_mgmt(NET_REQUEST_WIFI_CONNECT,
		      iface,
		      &wifi_params,
		      sizeof(wifi_params));
	if (rc != 0) {
		LOG_ERR("Wi-Fi connect request failed: %d", rc);
		return rc;
	}

	rc = k_sem_take(&wifi_connected_sem, K_SECONDS(20));
	if (rc != 0) {
		LOG_ERR("Timed out waiting for Wi-Fi connection");
		return -ETIMEDOUT;
	}

	rc = k_sem_take(&ipv4_bound_sem, K_SECONDS(20));
	if (rc != 0) {
		LOG_ERR("Timed out waiting for DHCP IPv4 address");
		return -ETIMEDOUT;
	}

	return 0;
}

static int wifi_reconnect_blocking(void)
{
    struct net_if *iface = net_if_get_default();

    net_mgmt(NET_REQUEST_WIFI_DISCONNECT, iface, NULL, 0);
    k_sleep(K_SECONDS(5));

    return wifi_connect_blocking();
}

static int mqtt_connect_and_subscribe(const char *const *topics, size_t topic_count)
{
	int rc;

	rc = mqtt_client_connect(&client_ctx);
	if (rc != 0) {
		LOG_ERR("mqtt_client_connect failed: %d", rc);
		return rc;
	}

	rc = mqtt_client_subscribe(&client_ctx,
				   topics,
				   topic_count,
				   MQTT_QOS_0_AT_MOST_ONCE);
	if (rc != 0) {
		LOG_ERR("mqtt_client_subscribe failed: %d", rc);
		mqtt_comm_disconnect(&client_ctx);
		return rc;
	}

	LOG_INF("MQTT connected and subscribed");
	return 0;
}

static void mqtt_message_handler(const char    *topic,
				 const uint8_t *payload,
				 size_t         payload_len)
{
	int rc;
	struct display_command cmd;
	uint8_t risk_level;

	if (strcmp(topic, ACTUATOR_TOPIC) != 0) {
		return;
	}

	LOG_INF("========== MQTT MESSAGE RECEIVED ==========");
	LOG_INF("Topic:   %s", topic);
	LOG_INF("Payload: %s", payload);
	LOG_INF("===========================================");

	char json_buf[CONFIG_MQTT_PAYLOAD_SIZE + 1];

	if (payload_len >= sizeof(json_buf)) {
		LOG_ERR("Payload too large for json_buf (%zu bytes)", payload_len);
		return;
	}

	memcpy(json_buf, payload, payload_len);
	json_buf[payload_len] = '\0';

	rc = decode_actuator_command_json(json_buf, payload_len, &cmd);
	if (rc != 0) {
		LOG_ERR("Actuator command decode failed: %d", rc);
		return;
	}

	if (strcmp(cmd.risk, "DANGER") == 0) {
		risk_level = RISK_LEVEL_DANGER;
	} else if (strcmp(cmd.risk, "WARNING") == 0) {
		risk_level = RISK_LEVEL_WARNING;
	} else {
		risk_level = RISK_LEVEL_SAFE;
	}

	if (k_msgq_put(&display_command_queue, &cmd, K_NO_WAIT) != 0) {
		LOG_WRN("display_command_queue full — dropping frame for %s",
			cmd.hex_id);
	}
 
	if (k_msgq_put(&vibrator_risk_queue, &risk_level, K_NO_WAIT) != 0) {
		LOG_WRN("vibrator_risk_queue full — dropping risk for %s", cmd.hex_id);
	}

	if (k_msgq_put(&speaker_risk_queue, &risk_level, K_NO_WAIT) != 0) {
		LOG_WRN("speaker_risk_queue full — dropping risk for %s", cmd.hex_id);
	}
}

int main(void)
{
	int rc;

	const char *topics[] = {
		ACTUATOR_TOPIC,
	};

	LOG_INF("Actuator MQTT client starting");

	net_mgmt_init_event_callback(&wifi_cb,
				     wifi_event_handler,
				     NET_EVENT_WIFI_CONNECT_RESULT |
				     NET_EVENT_WIFI_DISCONNECT_RESULT);
	net_mgmt_add_event_callback(&wifi_cb);

	net_mgmt_init_event_callback(&ipv4_cb,
				     ipv4_event_handler,
				     NET_EVENT_IPV4_DHCP_BOUND);
	net_mgmt_add_event_callback(&ipv4_cb);

	/* Connect Wi-Fi forever until successful */
	while (wifi_connect_blocking() != 0) {
		LOG_ERR("Wi-Fi failed — retrying in 5 seconds");
		k_sleep(K_SECONDS(5));
	}

	LOG_INF("Wi-Fi ready. Starting MQTT.");

    rc = mqtt_comm_init(&client_ctx, mqtt_message_handler);
    if (rc != 0) {
        LOG_ERR("mqtt_comm_init failed: %d", rc);
        return 0;
    }

	/* Connect MQTT forever until successful */
	while (mqtt_connect_and_subscribe(topics, ARRAY_SIZE(topics)) != 0) {
		LOG_ERR("MQTT setup failed — retrying in 5 seconds");
		k_sleep(K_SECONDS(5));
	}

	LOG_INF("Subscribed to %s", ACTUATOR_TOPIC);

    while (1) {

		if (!wifi_connected || !ipv4_ready) {
			LOG_ERR("Wi-Fi/IP down — reconnecting");

			mqtt_comm_disconnect(&client_ctx);

			while (wifi_reconnect_blocking() != 0) {
				LOG_ERR("Wi-Fi reconnect failed — retrying");
				k_sleep(K_SECONDS(5));
			}

			while (mqtt_connect_and_subscribe(topics, ARRAY_SIZE(topics)) != 0) {
				LOG_ERR("MQTT reconnect failed — retrying");
				k_sleep(K_SECONDS(5));
			}

			continue;
		}

		if (!mqtt_client_is_connected()) {
			LOG_ERR("MQTT disconnected — reconnecting");

			mqtt_comm_disconnect(&client_ctx);

			while (mqtt_connect_and_subscribe(topics, ARRAY_SIZE(topics)) != 0) {
				LOG_ERR("MQTT reconnect failed — retrying");
				k_sleep(K_SECONDS(5));
			}

			continue;
		}

		rc = mqtt_client_process(&client_ctx);
		if (rc != 0) {
			LOG_ERR("MQTT process error %d", rc);
			mqtt_comm_disconnect(&client_ctx);
			continue;
		}
	}
	return 0;
}