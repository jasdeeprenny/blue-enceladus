from influxdb_client import InfluxDBClient, Point
from influxdb_client.client.write_api import SYNCHRONOUS

INFLUX_URL = "http://localhost:8086"
INFLUX_TOKEN = "blue-enceladus-token"
INFLUX_ORG = "blue-enceladus"
INFLUX_BUCKET = "aircraft"

# Set up InfluxDB client
client = InfluxDBClient(
    url=INFLUX_URL,
    token=INFLUX_TOKEN,
    org=INFLUX_ORG
)

# Configure synchronous writes for immediate inserts
write_api = client.write_api(write_options=SYNCHRONOUS)

# Store raw aircraft data received from MQTT
def send_raw(data):

    p = (Point("aircraft"))

    if "hex" in data:
        p = p.tag("hex", data["hex"])
    
    if "callsign" in data and data["callsign"]:
        p = p.tag("callsign", data["callsign"])

    if "altitude" in data:
        p = p.field("altitude", data["altitude"])

    if "speed" in data:
        p = p.field("speed", data["speed"])
    
    if "latitude" in data:
        p = p.field("latitude", data["latitude"])
    
    if "longitude" in data:
        p = p.field("longitude", data["longitude"])
    
    if "track" in data:
        p = p.field("track", data["track"])

    write_api.write(bucket=INFLUX_BUCKET, org=INFLUX_ORG, record=p)

# Store processed aircraft risk data received from MQTT
def send_processed(data):

    p = (Point("aircraft"))

    if "velocity" in data:
        p = p.field("velocity", data["velocity"])

    write_api.write(bucket=INFLUX_BUCKET, org=INFLUX_ORG, record=p)