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

# Handle null callsign
def safe_callsign(data):
    return (data.get("callsign") or "unknown").strip() or "unknown"

# Store raw aircraft data received from MQTT
def send_raw(data):
    p = Point("aircraft")

    if "hex" in data:
        p = p.tag("hex", data["hex"])

    p = p.field("callsign", safe_callsign(data))

    for field in ["altitude", "speed", "latitude", "longitude", "track"]:
        if field in data and data[field] is not None:
            p = p.field(field, data[field])

    write_api.write(bucket=INFLUX_BUCKET, org=INFLUX_ORG, record=p)

def send_processed(data):
    p = Point("aircraft_processed")

    if "hex_id" in data and data["hex_id"] is not None:
        hex_str = f"{int(data['hex_id']):06x}"
        p = p.tag("hex", hex_str)

    p = p.field("callsign", safe_callsign(data))

    if "risk" in data and data["risk"] is not None:
        p = p.field("risk_level", str(data["risk"]).strip().upper())

    scaled_fields = {
        "distance_m_x10": ("distance", 10.0),
        "bearing_deg_x10": ("bearing", 10.0),
        "cpa_distance_m_x10": ("cpa_distance", 10.0),
        "cpa_time_s_x10": ("cpa_time", 10.0),
        "latitude_e7": ("latitude", 10000000.0),
        "longitude_e7": ("longitude", 10000000.0),
    }

    for input_field, (output_field, scale) in scaled_fields.items():
        if input_field in data and data[input_field] is not None:
            p = p.field(output_field, data[input_field] / scale)

    write_api.write(bucket=INFLUX_BUCKET, org=INFLUX_ORG, record=p)