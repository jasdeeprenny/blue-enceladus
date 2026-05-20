/*
 * mqtt_client.h
 *
 * Reusable MQTT communication layer for Zephyr clients.
 */

#ifndef MQTT_CLIENT_H
#define MQTT_CLIENT_H

#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>
#include <zephyr/net/mqtt.h>

/** Maximum length of an MQTT topic string (including NUL terminator). */
#define MQTT_MAX_TOPIC_LEN       128

/** Maximum number of topics that can be subscribed to in a single call. */
#define MQTT_MAX_SUB_TOPICS      8

/** How long to wait for a CONNACK before declaring a connect attempt failed. */
#define MQTT_CONNACK_TIMEOUT_MS  5000

/** Delay between successive reconnect attempts. */
#define MQTT_RECONNECT_DELAY_MS  3000

/**
 * @brief Callback invoked whenever a subscribed MQTT message is received.
 *
 * @param topic       NUL-terminated topic string.
 * @param payload     Pointer to the (NUL-terminated) payload bytes.
 * @param payload_len Number of payload bytes (excludes the NUL terminator).
 */
typedef void (*mqtt_comm_message_cb_t)(const char   *topic,
                                       const uint8_t *payload,
                                       size_t         payload_len);
/**
 * @brief Initialise the MQTT client and resolve the broker address.
 *
 * @param client   Pointer to the mqtt_client struct to initialise.
 * @param callback Function called on every inbound MQTT message, or NULL.
 * @return 0 on success, negative errno on failure.
 */
int mqtt_comm_init(struct mqtt_client    *client,
                   mqtt_comm_message_cb_t callback);

/**
 * @brief Blocking call that establishes connectivity to the MQTT broker.
 *
 * @param client Pointer to an initialised mqtt_client struct.
 * @return 0 once connected.
 */
int mqtt_client_connect(struct mqtt_client *client);

/**
 * @brief Subscribe to one or more MQTT topics.
 *
 * @param client      Pointer to a connected mqtt_client struct.
 * @param topics      Array of NUL-terminated topic strings.
 * @param topic_count Number of entries in @p topics (max MQTT_MAX_SUB_TOPICS).
 * @param qos         QoS level to request for all topics.
 * @return 0 on success, negative errno on failure.
 */
int mqtt_client_subscribe(struct mqtt_client  *client,
                           const char *const  *topics,
                           size_t              topic_count,
                           enum mqtt_qos       qos);

/**
 * @brief Publish a NUL-terminated string payload to an MQTT topic.
 *
 * @param client       Pointer to a connected mqtt_client struct.
 * @param topic_name   NUL-terminated topic string.
 * @param payload_text NUL-terminated payload string.
 * @param qos          QoS level for this message.
 * @return 0 on success, negative errno on failure.
 */
int mqtt_client_publish(struct mqtt_client *client,
                         const char        *topic_name,
                         const char        *payload_text,
                         enum mqtt_qos      qos);

/**
 * @brief Service one iteration of the MQTT keep-alive / receive loop.
 *
 * @param client Pointer to a connected mqtt_client struct.
 * @return 0 on success, -ENOTCONN if not connected, negative errno otherwise.
 */
int mqtt_client_process(struct mqtt_client *client);

/**
 * @brief Blocking loop that processes MQTT events until the connection drops.
 *
 * @param client Pointer to a connected mqtt_client struct.
 * @return Negative errno on the error that caused the loop to exit.
 */
int mqtt_client_run(struct mqtt_client *client);

/**
 * @brief Gracefully disconnect from the MQTT broker.
 *
 * @param client Pointer to an mqtt_client struct.
 */
void mqtt_comm_disconnect(struct mqtt_client *client);

/**
 * @brief Query the current MQTT connection state.
 *
 * @return true if connected, false otherwise.
 */
bool mqtt_client_is_connected(void);

#endif /* MQTT_CLIENT_H */