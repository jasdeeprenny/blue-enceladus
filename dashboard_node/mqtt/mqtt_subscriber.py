import paho.mqtt.client as mqtt
import json
from influx.influx_client import send_raw, send_processed

BROKER_IP = "172.20.10.13"
BROKER_PORT = 8883
MQTT_CLIENT_ID = "PC"
MQTT_TOPIC_RAW = "skyguard/gateway/aircraft"
MQTT_TOPIC_PROCESSED = "skyguard/dashboard/info"
CA_CERT_PATH = "./mqtt/ca.crt"

# Callback when connected to the MQTT broker
def on_connect(client, userdata, flags, reason_code, properties):
    if reason_code == 0:
        print("Connected to broker")

        client.subscribe(MQTT_TOPIC_RAW)
        client.subscribe(MQTT_TOPIC_PROCESSED)

        print(f"Subscribed to {MQTT_TOPIC_RAW}")
        print(f"Subscribed to {MQTT_TOPIC_PROCESSED}")
    else:
        print("Failed to connect")

# Callback when MQTT message is received
def on_message(client, userdata, msg):
    try:
        payload = json.loads(msg.payload.decode())

        if msg.topic == MQTT_TOPIC_RAW:
            send_raw(payload)

        elif msg.topic == MQTT_TOPIC_PROCESSED:
            send_processed(payload)

    except Exception as e:
        print("Failed to parse message:", e)

# Callback when disconnected from broker
def on_disconnect(client, userdata, disconnect_flags, reason_code, properties):
    if reason_code != 0:
        print(f"Disconnected from MQTT broker, reason code: {reason_code}")
    
# Set up MQTT client
def init_subscriber():
    client = mqtt.Client(
        callback_api_version=mqtt.CallbackAPIVersion.VERSION2,
        client_id=MQTT_CLIENT_ID,
        reconnect_on_failure=True
    )
    
    # TLS setup
    client.tls_set(ca_certs=CA_CERT_PATH)

    # Establish callbacks
    client.on_connect = on_connect
    client.on_message = on_message
    client.on_disconnect = on_disconnect

    # Enable auto-reconnect on disconnect
    client.reconnect_delay_set(min_delay=1, max_delay=10)

    # Connect client to the broker
    print(f"Connecting to broker at {BROKER_IP}:{BROKER_PORT}...")
    client.connect(BROKER_IP, BROKER_PORT, keepalive=60)

    # Start MQTT network loop and loop forever
    client.loop_forever()