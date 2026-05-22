import time
import json
import requests
import paho.mqtt.client as mqtt

DUMP1090_URL   = "http://localhost:8080/data.json"
MQTT_BROKER    = "172.20.10.13"
MQTT_PORT      = 8883
MQTT_TOPIC     = "skyguard/gateway/aircraft"
MQTT_CLIENT_ID = "r-pi"
POLL_INTERVAL  = 1.0
QOS            = 1
CA_CERT_PATH   = "../mqtt/config/ca.crt"

# Callback when connected to the MQTT broker
def on_connect(client, userdata, flags, reason_code, properties):
    if reason_code == 0:
        print(f"Connected to MQTT broker at {MQTT_BROKER}:{MQTT_PORT}")
    else:
        print(f"Failed to connect to broker, reason code: {reason_code}")

# Callback for publishing data
def on_publish(client, userdata, mid, reason_code, properties):
    if reason_code != 0:
        print(f"Failed to publish message to broker, reason code: {reason_code}")

# Callback when disconnected from broker
def on_disconnect(client, userdata, disconnect_flags, reason_code, properties):
    if reason_code != 0:
        print(f"Disconnected from MQTT broker, reason code: {reason_code}")

# Fetch aircraft.json from dump1090
def fetch_aircraft():
    try:
        response = requests.get(DUMP1090_URL, timeout=2)
        response.raise_for_status()

        return response.json()

    except requests.exceptions.ConnectionError:
        print("dump1090 not reachable")

    except requests.exceptions.Timeout:
        print("dump1090 request timed out")

    except Exception as e:
        print(f"Unexpected error fetching aircraft data: {e}")

    return None

# Build and publish aircraft payload from dump1090 json data
def publish_payload(client, data):

    for aircraft in data:
        payload = {
            "hex": aircraft.get("hex"),
            "callsign": aircraft.get("flight", "").strip() or None,
            "altitude": aircraft.get("altitude"),
            "speed": aircraft.get("speed"),
            "latitude": aircraft.get("lat"),
            "longitude": aircraft.get("lon"),
            "track": aircraft.get("track")
        }

        client.publish(MQTT_TOPIC, json.dumps(payload), QOS)

def main():
    # Set up MQTT client
    client = mqtt.Client(
        callback_api_version=mqtt.CallbackAPIVersion.VERSION2,
        client_id=MQTT_CLIENT_ID,
        reconnect_on_failure=True
    )

    # TLS setup
    client.tls_set(ca_certs=CA_CERT_PATH)

    # Establish callbacks
    client.on_connect = on_connect
    client.on_publish = on_publish
    client.on_disconnect = on_disconnect

    # Enable auto-reconnect on disconnect
    client.reconnect_delay_set(min_delay=1, max_delay=10)

    # Connect client to the broker
    print(f"Connecting to broker at {MQTT_BROKER}:{MQTT_PORT}...")
    client.connect(MQTT_BROKER, MQTT_PORT, keepalive=60)

    # Start MQTT network loop in background thread
    client.loop_start()

    # Continuously publish aircraft data every 1 second
    try:
        while True:
            data = fetch_aircraft()

            if data is not None:
                publish_payload(client, data)

            time.sleep(POLL_INTERVAL)

    except KeyboardInterrupt:
        print("Shutting down publisher")

    finally:
        client.loop_stop()
        client.disconnect()
        print("Disconnected from broker")

if __name__ == "__main__":
    main()