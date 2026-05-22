import json
import paho.mqtt.client as mqtt

BROKER_IP = "172.20.10.13"
BROKER_PORT = 1883
MQTT_CLIENT_ID = "test-client"
MQTT_TOPIC = "skyguard/gateway/aircraft"

# Callback when connected to the MQTT broker
def on_connect(client, userdata, flags, reason_code, properties):
    if reason_code == 0:
        print("Connected to broker")

        client.subscribe(MQTT_TOPIC)
        print(f"Subscribed to {MQTT_TOPIC}")
    else:
        print("Failed to connect")

# Callback when MQTT message is received
def on_message(client, userdata, msg):
    try:
        payload = json.loads(msg.payload.decode())

        print(json.dumps(payload, indent=4))

    except Exception as e:
        print("Failed to parse message:", e)

# Set up MQTT client
client = mqtt.Client(
        callback_api_version=mqtt.CallbackAPIVersion.VERSION2,
        client_id=MQTT_CLIENT_ID,
        reconnect_on_failure=True
)

# Establish callbacks
client.on_connect = on_connect
client.on_message = on_message

# Connect client to the broker
client.connect(BROKER_IP, BROKER_PORT, keepalive=60)

# Start MQTT network loop and loop forever
client.loop_forever()