/*
 * mqtt_comm.c
 *
 * Reusable MQTT communication layer for Zephyr clients.
 *
 * Intended use:
 *   - ESP32 compute node
 *   - M5Core2 actuator/display node
 *   - Any Zephyr MQTT client that talks to the Raspberry Pi broker
 *
 * This file deliberately does NOT know about:
 *   - sensors
 *   - servos
 *   - ADS-B parsing
 *   - display drawing
 *
 * Those belong in app_logic.c or main.c.
 */

#include <errno.h>
#include <string.h>

#include <zephyr/kernel.h>
#include <zephyr/logging/log.h>
#include <zephyr/net/socket.h>
#include <zephyr/net/mqtt.h>
#include <zephyr/random/random.h>

#include "mqtt_comm.h"

LOG_MODULE_REGISTER(mqtt_comm, LOG_LEVEL_DBG);

/* -------------------------------------------------------------------------- */
/* Config compatibility                                                        */
/* -------------------------------------------------------------------------- */

/*
 * You can either define your own project-specific Kconfig symbols:
 *
 *   CONFIG_MQTT_COMM_BROKER_HOSTNAME
 *   CONFIG_MQTT_COMM_BROKER_PORT
 *   CONFIG_MQTT_COMM_PAYLOAD_SIZE
 *
 * Or keep using the sample ones from your original code:
 *
 *   CONFIG_NET_SAMPLE_MQTT_BROKER_HOSTNAME
 *   CONFIG_NET_SAMPLE_MQTT_BROKER_PORT
 *   CONFIG_NET_SAMPLE_MQTT_PAYLOAD_SIZE
 */

#if defined(CONFIG_MQTT_COMM_BROKER_HOSTNAME)
#define MQTT_BROKER_HOSTNAME CONFIG_MQTT_COMM_BROKER_HOSTNAME
#elif defined(CONFIG_NET_SAMPLE_MQTT_BROKER_HOSTNAME)
#define MQTT_BROKER_HOSTNAME CONFIG_NET_SAMPLE_MQTT_BROKER_HOSTNAME
#else
#error "Define CONFIG_MQTT_COMM_BROKER_HOSTNAME or CONFIG_NET_SAMPLE_MQTT_BROKER_HOSTNAME"
#endif

#if defined(CONFIG_MQTT_COMM_BROKER_PORT)
#define MQTT_BROKER_PORT CONFIG_MQTT_COMM_BROKER_PORT
#elif defined(CONFIG_NET_SAMPLE_MQTT_BROKER_PORT)
#define MQTT_BROKER_PORT CONFIG_NET_SAMPLE_MQTT_BROKER_PORT
#else
#error "Define CONFIG_MQTT_COMM_BROKER_PORT or CONFIG_NET_SAMPLE_MQTT_BROKER_PORT"
#endif

#if defined(CONFIG_MQTT_COMM_PAYLOAD_SIZE)
#define MQTT_COMM_PAYLOAD_SIZE CONFIG_MQTT_COMM_PAYLOAD_SIZE
#elif defined(CONFIG_NET_SAMPLE_MQTT_PAYLOAD_SIZE)
#define MQTT_COMM_PAYLOAD_SIZE CONFIG_NET_SAMPLE_MQTT_PAYLOAD_SIZE
#else
#define MQTT_COMM_PAYLOAD_SIZE 1024
#endif

#ifndef MQTT_COMM_MAX_TOPIC_LEN
#define MQTT_COMM_MAX_TOPIC_LEN 128
#endif

#ifndef MQTT_COMM_MAX_SUB_TOPICS
#define MQTT_COMM_MAX_SUB_TOPICS 8
#endif

#ifndef MQTT_COMM_RECONNECT_DELAY_MS
#define MQTT_COMM_RECONNECT_DELAY_MS 2000
#endif

#ifndef MQTT_COMM_CONNACK_TIMEOUT_MS
#define MQTT_COMM_CONNACK_TIMEOUT_MS 5000
#endif

/* -------------------------------------------------------------------------- */
/* Static storage                                                              */
/* -------------------------------------------------------------------------- */

static uint8_t rx_buffer[MQTT_COMM_PAYLOAD_SIZE];
static uint8_t tx_buffer[MQTT_COMM_PAYLOAD_SIZE];
static uint8_t payload_buffer[MQTT_COMM_PAYLOAD_SIZE + 1];

static struct sockaddr_storage broker;
static struct zsock_pollfd fds[1];
static int nfds;

static uint8_t client_id[64];

static bool mqtt_connected;
static mqtt_comm_message_cb_t message_callback;

static uint16_t next_message_id = 1;

/* -------------------------------------------------------------------------- */
/* Optional TLS                                                                */
/* -------------------------------------------------------------------------- */

#if defined(CONFIG_MQTT_LIB_TLS)

#include <zephyr/net/tls_credentials.h>
#include "tls_config/cert.h"

#define TLS_SNI_HOSTNAME MQTT_BROKER_HOSTNAME
#define APP_CA_CERT_TAG  1

static const sec_tag_t m_sec_tags[] = {
	APP_CA_CERT_TAG,
};

static int tls_init(void)
{
	int rc;

	rc = tls_credential_add(APP_CA_CERT_TAG,
				TLS_CREDENTIAL_CA_CERTIFICATE,
				ca_certificate,
				sizeof(ca_certificate));
	if (rc < 0) {
		LOG_ERR("Failed to register TLS CA certificate: %d", rc);
		return rc;
	}

	return 0;
}

#endif /* CONFIG_MQTT_LIB_TLS */

/* -------------------------------------------------------------------------- */
/* Helpers                                                                     */
/* -------------------------------------------------------------------------- */

bool mqtt_comm_is_connected(void)
{
	return mqtt_connected;
}

static void init_client_id(void)
{
	snprintk((char *)client_id,
		 sizeof(client_id),
		 "%s_%08x",
		 CONFIG_BOARD,
		 sys_rand32_get());
}

static void prepare_fds(struct mqtt_client *client)
{
	if (client->transport.type == MQTT_TRANSPORT_NON_SECURE) {
		fds[0].fd = client->transport.tcp.sock;
	}
#if defined(CONFIG_MQTT_LIB_TLS)
	else if (client->transport.type == MQTT_TRANSPORT_SECURE) {
		fds[0].fd = client->transport.tls.sock;
	}
#endif
	else {
		nfds = 0;
		return;
	}

	fds[0].events = ZSOCK_POLLIN;
	fds[0].revents = 0;
	nfds = 1;
}

static void clear_fds(void)
{
	nfds = 0;
}

static int poll_mqtt_socket(struct mqtt_client *client, int timeout_ms)
{
	int rc;

	prepare_fds(client);

	if (nfds <= 0) {
		return -EINVAL;
	}

	rc = zsock_poll(fds, nfds, timeout_ms);
	if (rc < 0) {
		LOG_ERR("MQTT socket poll failed: %d", rc);
	}

	return rc;
}

static bool mqtt_topic_equals(const struct mqtt_topic *topic, const char *expected)
{
	size_t expected_len = strlen(expected);

	if (topic == NULL || topic->topic.utf8 == NULL || expected == NULL) {
		return false;
	}

	return topic->topic.size == expected_len &&
	       memcmp(topic->topic.utf8, expected, expected_len) == 0;
}

static int copy_topic_to_cstr(const struct mqtt_topic *topic,
			      char *dst,
			      size_t dst_size)
{
	if (topic == NULL || topic->topic.utf8 == NULL || dst == NULL) {
		return -EINVAL;
	}

	if (topic->topic.size >= dst_size) {
		return -EMSGSIZE;
	}

	memcpy(dst, topic->topic.utf8, topic->topic.size);
	dst[topic->topic.size] = '\0';

	return 0;
}

/*
 * Reads the full MQTT payload safely.
 *
 * Important:
 * MQTT payload may not be null-terminated.
 * MQTT topic may not be null-terminated.
 * Do not use strcmp() directly on MQTT topic pointers.
 */
static int read_publish_payload(struct mqtt_client *client,
				const struct mqtt_publish_message *msg,
				uint8_t *dst,
				size_t dst_size,
				size_t *out_len)
{
	int rc;
	size_t remaining;
	size_t copied = 0;
	bool truncated = false;
	uint8_t discard[64];

	if (client == NULL || msg == NULL || dst == NULL || out_len == NULL) {
		return -EINVAL;
	}

	if (dst_size == 0) {
		return -EINVAL;
	}

	remaining = msg->payload.len;

	while (remaining > 0) {
		uint8_t *target;
		size_t target_size;

		if (copied < dst_size - 1) {
			target = &dst[copied];
			target_size = MIN(remaining, (dst_size - 1) - copied);
		} else {
			target = discard;
			target_size = MIN(remaining, sizeof(discard));
			truncated = true;
		}

		rc = mqtt_read_publish_payload(client, target, target_size);
		if (rc < 0) {
			LOG_ERR("Failed to read MQTT payload: %d", rc);
			return rc;
		}

		if (rc == 0) {
			LOG_ERR("MQTT payload read returned 0 before payload was complete");
			return -EIO;
		}

		remaining -= rc;

		if (!truncated && copied < dst_size - 1) {
			copied += rc;
		}
	}

	dst[copied] = '\0';
	*out_len = copied;

	if (truncated) {
		LOG_ERR("MQTT payload too large. Truncated to %u bytes",
			(unsigned int)(dst_size - 1));
		return -EMSGSIZE;
	}

	return 0;
}

static void on_mqtt_connect(void)
{
	mqtt_connected = true;

	LOG_INF("Connected to MQTT broker");
	LOG_INF("Broker: %s:%s", MQTT_BROKER_HOSTNAME, MQTT_BROKER_PORT);
	LOG_INF("Client ID: %s", client_id);
	LOG_INF("TLS: %s", IS_ENABLED(CONFIG_MQTT_LIB_TLS) ? "enabled" : "disabled");
}

static void on_mqtt_disconnect(void)
{
	mqtt_connected = false;
	clear_fds();

	LOG_INF("Disconnected from MQTT broker");
}

/* -------------------------------------------------------------------------- */
/* MQTT event handling                                                         */
/* -------------------------------------------------------------------------- */

static void handle_publish_event(struct mqtt_client *client,
				 const struct mqtt_evt *evt)
{
	int rc;
	size_t payload_len = 0;
	char topic_buf[MQTT_COMM_MAX_TOPIC_LEN];

	const struct mqtt_publish_param *publish = &evt->param.publish;
	const struct mqtt_publish_message *msg = &publish->message;

	rc = copy_topic_to_cstr(&msg->topic, topic_buf, sizeof(topic_buf));
	if (rc != 0) {
		LOG_ERR("Received MQTT topic is too long or invalid");
		return;
	}

	rc = read_publish_payload(client,
				  msg,
				  payload_buffer,
				  sizeof(payload_buffer),
				  &payload_len);
	if (rc != 0) {
		/*
		 * Payload has already been drained if it was oversized.
		 * Do not call the application callback with incomplete data.
		 */
		return;
	}

	LOG_INF("MQTT RX topic='%s', payload='%s'", topic_buf, payload_buffer);

	if (message_callback != NULL) {
		message_callback(topic_buf, payload_buffer, payload_len);
	}
}

static void mqtt_event_handler(struct mqtt_client *const client,
			       const struct mqtt_evt *evt)
{
	switch (evt->type) {
	case MQTT_EVT_CONNACK:
		if (evt->result != 0) {
			LOG_ERR("MQTT connect failed: %d", evt->result);
			break;
		}

		on_mqtt_connect();
		break;

	case MQTT_EVT_DISCONNECT:
		on_mqtt_disconnect();
		break;

	case MQTT_EVT_PINGRESP:
		LOG_DBG("MQTT PINGRESP");
		break;

	case MQTT_EVT_PUBACK:
		if (evt->result != 0) {
			LOG_ERR("MQTT PUBACK error: %d", evt->result);
			break;
		}

		LOG_DBG("MQTT PUBACK message_id=%u",
			evt->param.puback.message_id);
		break;

	case MQTT_EVT_PUBREC:
	{
		const struct mqtt_pubrel_param rel_param = {
			.message_id = evt->param.pubrec.message_id,
		};

		if (evt->result != 0) {
			LOG_ERR("MQTT PUBREC error: %d", evt->result);
			break;
		}

		LOG_DBG("MQTT PUBREC message_id=%u",
			evt->param.pubrec.message_id);

		mqtt_publish_qos2_release(client, &rel_param);
		break;
	}

	case MQTT_EVT_PUBREL:
	{
		const struct mqtt_pubcomp_param comp_param = {
			.message_id = evt->param.pubrel.message_id,
		};

		if (evt->result != 0) {
			LOG_ERR("MQTT PUBREL error: %d", evt->result);
			break;
		}

		LOG_DBG("MQTT PUBREL message_id=%u",
			evt->param.pubrel.message_id);

		mqtt_publish_qos2_complete(client, &comp_param);
		break;
	}

	case MQTT_EVT_PUBCOMP:
		if (evt->result != 0) {
			LOG_ERR("MQTT PUBCOMP error: %d", evt->result);
			break;
		}

		LOG_DBG("MQTT PUBCOMP message_id=%u",
			evt->param.pubcomp.message_id);
		break;

	case MQTT_EVT_SUBACK:
		if (evt->result == MQTT_SUBACK_FAILURE) {
			LOG_ERR("MQTT subscribe failed: %d", evt->result);
			break;
		}

		LOG_INF("MQTT SUBACK message_id=%u",
			evt->param.suback.message_id);
		break;

	case MQTT_EVT_PUBLISH:
	{
		const struct mqtt_publish_param *publish = &evt->param.publish;

		if (publish->message.topic.qos == MQTT_QOS_1_AT_LEAST_ONCE) {
			const struct mqtt_puback_param ack_param = {
				.message_id = publish->message_id,
			};

			mqtt_publish_qos1_ack(client, &ack_param);
		} else if (publish->message.topic.qos == MQTT_QOS_2_EXACTLY_ONCE) {
			const struct mqtt_pubrec_param rec_param = {
				.message_id = publish->message_id,
			};

			mqtt_publish_qos2_receive(client, &rec_param);
		}

		handle_publish_event(client, evt);
		break;
	}

	default:
		LOG_DBG("Unhandled MQTT event: %d", evt->type);
		break;
	}
}

/* -------------------------------------------------------------------------- */
/* Public API                                                                  */
/* -------------------------------------------------------------------------- */

int mqtt_comm_init(struct mqtt_client *client,
		   mqtt_comm_message_cb_t callback)
{
	int rc;
	struct addrinfo *result = NULL;
	struct sockaddr_in *broker4;
	char broker_ip[NET_IPV4_ADDR_LEN];

	const struct addrinfo hints = {
		.ai_family = AF_INET,
		.ai_socktype = SOCK_STREAM,
	};

	if (client == NULL) {
		return -EINVAL;
	}

	message_callback = callback;
	mqtt_connected = false;

	rc = getaddrinfo(MQTT_BROKER_HOSTNAME,
			 MQTT_BROKER_PORT,
			 &hints,
			 &result);
	if (rc != 0) {
		LOG_ERR("Failed to resolve MQTT broker '%s': %s",
			MQTT_BROKER_HOSTNAME,
			gai_strerror(rc));
		return -EIO;
	}

	if (result == NULL) {
		LOG_ERR("MQTT broker address not found");
		return -ENOENT;
	}

	memset(&broker, 0, sizeof(broker));

	broker4 = (struct sockaddr_in *)&broker;
	broker4->sin_family = AF_INET;
	broker4->sin_port = ((struct sockaddr_in *)result->ai_addr)->sin_port;
	broker4->sin_addr.s_addr =
		((struct sockaddr_in *)result->ai_addr)->sin_addr.s_addr;

	freeaddrinfo(result);

	inet_ntop(AF_INET,
		  &broker4->sin_addr.s_addr,
		  broker_ip,
		  sizeof(broker_ip));

	LOG_INF("MQTT broker resolved: %s:%s -> %s",
		MQTT_BROKER_HOSTNAME,
		MQTT_BROKER_PORT,
		broker_ip);

	init_client_id();

	mqtt_client_init(client);

	client->broker = &broker;
	client->evt_cb = mqtt_event_handler;

	client->client_id.utf8 = client_id;
	client->client_id.size = strlen((char *)client_id);

	client->password = NULL;
	client->user_name = NULL;
	client->protocol_version = MQTT_VERSION_3_1_1;

	client->rx_buf = rx_buffer;
	client->rx_buf_size = sizeof(rx_buffer);
	client->tx_buf = tx_buffer;
	client->tx_buf_size = sizeof(tx_buffer);

#if defined(CONFIG_MQTT_LIB_TLS)
	{
		struct mqtt_sec_config *tls_config;

		client->transport.type = MQTT_TRANSPORT_SECURE;

		rc = tls_init();
		if (rc != 0) {
			LOG_ERR("TLS init failed: %d", rc);
			return rc;
		}

		tls_config = &client->transport.tls.config;
		tls_config->peer_verify = TLS_PEER_VERIFY_REQUIRED;
		tls_config->cipher_list = NULL;
		tls_config->sec_tag_list = m_sec_tags;
		tls_config->sec_tag_count = ARRAY_SIZE(m_sec_tags);

#if defined(CONFIG_MBEDTLS_SERVER_NAME_INDICATION)
		tls_config->hostname = TLS_SNI_HOSTNAME;
#else
		tls_config->hostname = NULL;
#endif
	}
#else
	client->transport.type = MQTT_TRANSPORT_NON_SECURE;
#endif

	return 0;
}

int mqtt_comm_connect(struct mqtt_client *client)
{
	int rc;

	if (client == NULL) {
		return -EINVAL;
	}

	mqtt_connected = false;

	while (!mqtt_connected) {
		LOG_INF("Connecting to MQTT broker...");

		rc = mqtt_connect(client);
		if (rc != 0) {
			LOG_ERR("mqtt_connect failed: %d", rc);
			k_msleep(MQTT_COMM_RECONNECT_DELAY_MS);
			continue;
		}

		rc = poll_mqtt_socket(client, MQTT_COMM_CONNACK_TIMEOUT_MS);
		if (rc > 0) {
			rc = mqtt_input(client);
			if (rc != 0) {
				LOG_ERR("mqtt_input during connect failed: %d", rc);
			}
		} else if (rc == 0) {
			LOG_ERR("Timed out waiting for MQTT CONNACK");
		}

		if (!mqtt_connected) {
			mqtt_abort(client);
			k_msleep(MQTT_COMM_RECONNECT_DELAY_MS);
		}
	}

	return 0;
}

int mqtt_comm_subscribe(struct mqtt_client *client,
			const char *const *topics,
			size_t topic_count,
			enum mqtt_qos qos)
{
	int rc;
	struct mqtt_topic sub_topics[MQTT_COMM_MAX_SUB_TOPICS];

	if (client == NULL || topics == NULL || topic_count == 0) {
		return -EINVAL;
	}

	if (topic_count > MQTT_COMM_MAX_SUB_TOPICS) {
		LOG_ERR("Too many MQTT subscribe topics. Max=%d",
			MQTT_COMM_MAX_SUB_TOPICS);
		return -EINVAL;
	}

	for (size_t i = 0; i < topic_count; i++) {
		if (topics[i] == NULL) {
			return -EINVAL;
		}

		sub_topics[i].topic.utf8 = (uint8_t *)topics[i];
		sub_topics[i].topic.size = strlen(topics[i]);
		sub_topics[i].qos = qos;

		LOG_INF("Subscribing to topic '%s'", topics[i]);
	}

	const struct mqtt_subscription_list sub_list = {
		.list = sub_topics,
		.list_count = topic_count,
		.message_id = next_message_id++,
	};

	rc = mqtt_subscribe(client, &sub_list);
	if (rc != 0) {
		LOG_ERR("mqtt_subscribe failed: %d", rc);
		return rc;
	}

	return 0;
}

int mqtt_comm_publish(struct mqtt_client *client,
		      const char *topic_name,
		      const char *payload_text,
		      enum mqtt_qos qos)
{
	int rc;

	if (client == NULL || topic_name == NULL || payload_text == NULL) {
		return -EINVAL;
	}

	if (!mqtt_connected) {
		LOG_ERR("Cannot publish. MQTT is not connected.");
		return -ENOTCONN;
	}

	struct mqtt_topic topic = {
		.topic = {
			.utf8 = (uint8_t *)topic_name,
			.size = strlen(topic_name),
		},
		.qos = qos,
	};

	struct mqtt_publish_param param = {
		.message = {
			.topic = topic,
			.payload = {
				.data = (uint8_t *)payload_text,
				.len = strlen(payload_text),
			},
		},
		.message_id = next_message_id++,
		.dup_flag = 0,
		.retain_flag = 0,
	};

	rc = mqtt_publish(client, &param);
	if (rc != 0) {
		LOG_ERR("mqtt_publish failed: %d", rc);
		return rc;
	}

	LOG_INF("MQTT TX topic='%s', payload='%s'", topic_name, payload_text);

	return 0;
}

int mqtt_comm_process(struct mqtt_client *client)
{
	int rc;

	if (client == NULL) {
		return -EINVAL;
	}

	if (!mqtt_connected) {
		return -ENOTCONN;
	}

	rc = poll_mqtt_socket(client, mqtt_keepalive_time_left(client));

	if (rc < 0) {
		return rc;
	}

	if (rc == 0) {
		rc = mqtt_live(client);
		if (rc != 0) {
			LOG_ERR("mqtt_live failed: %d", rc);
			return rc;
		}

		return 0;
	}

	if (fds[0].revents & (ZSOCK_POLLHUP | ZSOCK_POLLERR)) {
		LOG_ERR("MQTT socket closed or errored");
		return -ENOTCONN;
	}

	if (fds[0].revents & ZSOCK_POLLIN) {
		rc = mqtt_input(client);
		if (rc != 0) {
			LOG_ERR("mqtt_input failed: %d", rc);
			return rc;
		}
	}

	return 0;
}

void mqtt_comm_disconnect(struct mqtt_client *client)
{
	if (client == NULL) {
		return;
	}

	if (mqtt_connected) {
		mqtt_disconnect(client, NULL);
	}

	mqtt_connected = false;
	clear_fds();
}