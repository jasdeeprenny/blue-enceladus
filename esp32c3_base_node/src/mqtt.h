#ifndef MQTT_H
#define MQTT_H

#include <stddef.h>
#include <stdint.h>
#include <stdbool.h>

#include <zephyr/net/mqtt.h>

typedef void (*mqtt_comm_message_cb_t)(const char *topic,
				       const uint8_t *payload,
				       size_t payload_len);

/**
 *  @brief Initialise the MQTT client & broker configuration
 */
int mqtt_init(struct mqtt_client *client,
		   mqtt_comm_message_cb_t callback);

/**
 *  @brief Blocking function that establishes connectivity to the MQTT broker
 */
int mqtt_connect(struct mqtt_client *client);

/**
 *  @brief Subscribe to user-defined MQTT topics
 */
int mqtt_comm_subscribe(struct mqtt_client *client,
			const char *const *topics,
			size_t topic_count,
			enum mqtt_qos qos);

/**
 *  @brief Publish MQTT payload
 */            
int mqtt_publish(struct mqtt_client *client,
		      const char *topic_name,
		      const char *payload_text,
		      enum mqtt_qos qos);

/**
 *  @brief Subscribes to user-defined MQTT topics and continuously
 *          processes incoming data while the MQTT connection is active
 */              
int mqtt_run(struct mqtt_client *client);

void mqtt_comm_disconnect(struct mqtt_client *client);

bool mqtt_comm_is_connected(void);

#endif /* MQTT_H */