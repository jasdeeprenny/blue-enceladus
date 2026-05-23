#include <errno.h>
#include <string.h>

#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>
#include <zephyr/net/mqtt.h>
#include <zephyr/net/net_if.h>
#include <zephyr/net/net_mgmt.h>
#include <zephyr/net/wifi_mgmt.h>
#include <zephyr/net/net_event.h>

#include "common.h"
#include "mqtt_client.h"
#include "json_utils.h"
#include "tracking_thread.h"

LOG_MODULE_REGISTER(app_main, LOG_LEVEL_DBG);

#define ADSB_TOPIC "adsb/aircraft"
#define ACTUATOR_TOPIC  "actuator/cmd"

#define WIFI_SSID "Linksys"
#define WIFI_PSK  "Kotk@pur@"

#define CMD_JSON_BUF_SIZE 128

static struct mqtt_client client_ctx;

static struct net_mgmt_event_callback wifi_cb;
static struct net_mgmt_event_callback ipv4_cb;

K_SEM_DEFINE(wifi_connected_sem, 0, 1);
K_SEM_DEFINE(ipv4_bound_sem, 0, 1);

static void wifi_event_handler(struct net_mgmt_event_callback *cb,
			       uint64_t mgmt_event,
			       struct net_if *iface)
{
	switch (mgmt_event) {
	case NET_EVENT_WIFI_CONNECT_RESULT:
		LOG_INF("Wi-Fi connected");
		k_sem_give(&wifi_connected_sem);
		break;
 
	case NET_EVENT_WIFI_DISCONNECT_RESULT:
		LOG_INF("Wi-Fi disconnected");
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
	k_sem_give(&ipv4_bound_sem);
}

static int wifi_connect_blocking(void)
{
	struct net_if *iface = net_if_get_default();

	if (iface == NULL) {
		LOG_ERR("No default network interface");
		return -ENODEV;
	}

	struct wifi_connect_req_params wifi_params = {
		.ssid = WIFI_SSID,
		.ssid_length = strlen(WIFI_SSID),
		.psk = WIFI_PSK,
		.psk_length = strlen(WIFI_PSK),
		.channel = WIFI_CHANNEL_ANY,
		.security = WIFI_SECURITY_TYPE_PSK,
		.band = WIFI_FREQ_BAND_2_4_GHZ,
	};

	LOG_INF("Connecting to Wi-Fi SSID: %s", WIFI_SSID);

	int rc = net_mgmt(NET_REQUEST_WIFI_CONNECT,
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

static void mqtt_message_handler(const char *topic,
				 const uint8_t *payload,
				 size_t payload_len)
{
	int rc;
	struct adsb_aircraft_data aircraft_data;
    AircraftTelemetryMsg msg = {0};
 
	if (strcmp(topic, ADSB_TOPIC) != 0) {
		return;
	}

	LOG_INF("========== MQTT MESSAGE RECEIVED ==========");
	LOG_INF("Topic: %s", topic);
	LOG_INF("Payload: %s", payload);
	LOG_INF("===========================================");

	// Populate AircraftJsonQueueItem
	AircraftJsonQueueItem item;
	char json_buf[CONFIG_MQTT_PAYLOAD_SIZE + 1];

	if (payload_len >= sizeof(json_buf)) {
		LOG_ERR("Payload too large for json_buf (%zu bytes)", payload_len);
		return;
	}

	memcpy(json_buf, payload, payload_len);
	json_buf[payload_len] = '\0';

    memcpy(item.payload, json_buf, payload_len + 1);
    item.len = payload_len;
    item.rx_time_ms = k_uptime_get_32();

    int ret = k_msgq_put(&compute_queue, &item, K_NO_WAIT);

    if (ret != 0) {
        /*
         * Queue is full. For aircraft telemetry, freshest data is usually
         * more useful than old backlog, so purge old items and keep newest.
         */
		printk("compute_queue full - purging queue for fresh data\n");
        k_msgq_purge(&compute_queue);
        k_msgq_put(&compute_queue, &item, K_NO_WAIT);
    }

	
	// rc = decode_adsb_aircraft_json(json_buf, payload_len, &aircraft_data);
	// if (rc != 0) {
	// 	LOG_ERR("ADS-B decode failed: %d", rc);
	// 	return;
	// }

	// if (!decode_aircraft_json(&item, item.len, &msg)) {
	// 	// error decoding aircraft json payload
	// 	continue;
	// }

	// if (k_msgq_put(&compute_queue, &aircraft_data, K_NO_WAIT) != 0) {
	// 	LOG_WRN("compute_queue full — dropping ADS-B frame for %s",
	// 		aircraft_data.hex);
	// }
}

int main(void)
{
	aircraft_tracking_init();

	int rc;
	char cmd_json[CMD_JSON_BUF_SIZE];
	struct actuator_command cmd;

	const char *topics[] = {
		ADSB_TOPIC,
	};

	LOG_INF("ADS-B MQTT client starting");

	net_mgmt_init_event_callback(&wifi_cb,
				     wifi_event_handler,
				     NET_EVENT_WIFI_CONNECT_RESULT |
				     NET_EVENT_WIFI_DISCONNECT_RESULT);
	net_mgmt_add_event_callback(&wifi_cb);

	net_mgmt_init_event_callback(&ipv4_cb,
				     ipv4_event_handler,
				     NET_EVENT_IPV4_DHCP_BOUND);
	net_mgmt_add_event_callback(&ipv4_cb);

	rc = wifi_connect_blocking();
	if (rc != 0) {
		LOG_ERR("Wi-Fi failed: %d", rc);
		return 0;
	}

	LOG_INF("Wi-Fi ready. Starting MQTT.");

	rc = mqtt_comm_init(&client_ctx, mqtt_message_handler);
	if (rc != 0) {
		LOG_ERR("mqtt_comm_init failed: %d", rc);
		return 0;
	}

	rc = mqtt_client_connect(&client_ctx);
	if (rc != 0) {
		LOG_ERR("mqtt_client_connect failed: %d", rc);
		return 0;
	}

	rc = mqtt_client_subscribe(&client_ctx,
				   topics,
				   ARRAY_SIZE(topics),
				   MQTT_QOS_0_AT_MOST_ONCE);
	if (rc != 0) {
		LOG_ERR("mqtt_client_subscribe failed: %d", rc);
		return 0;
	}

	LOG_INF("Subscribed to %s", ADSB_TOPIC);

	while (1) {

		rc = mqtt_client_process(&client_ctx);
		if (rc != 0) {
			LOG_ERR("MQTT process error %d — reconnecting", rc);
			mqtt_comm_disconnect(&client_ctx);

			rc = mqtt_client_connect(&client_ctx);
			if (rc != 0) {
				LOG_ERR("Reconnect failed: %d", rc);
				k_sleep(K_SECONDS(3));
				continue;
			}

			rc = mqtt_client_subscribe(&client_ctx,
									topics,
									ARRAY_SIZE(topics),
									MQTT_QOS_0_AT_MOST_ONCE);
			if (rc != 0) {
				LOG_ERR("Re-subscribe failed: %d", rc);
			} else {
				LOG_INF("Reconnected and re-subscribed");
			}

			continue;
		}

		while (k_msgq_get(&actuator_command_queue, &cmd, K_NO_WAIT) == 0) {
			
			rc = encode_actuator_command_json(&cmd, cmd_json, sizeof(cmd_json));
			if (rc != 0) {
				LOG_ERR("Failed to encode actuator command: %d", rc);
				continue;
			}

			rc = mqtt_client_publish(&client_ctx,
									ACTUATOR_TOPIC,
									cmd_json,
									MQTT_QOS_1_AT_LEAST_ONCE);
			if (rc != 0) {
				LOG_ERR("mqtt_client_publish failed: %d", rc);
			}
		}
	}
}