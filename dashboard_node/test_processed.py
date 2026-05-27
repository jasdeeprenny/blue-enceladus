from influxdb_client import InfluxDBClient, Point
from influxdb_client.client.write_api import SYNCHRONOUS

INFLUX_URL = "http://localhost:8086"
INFLUX_TOKEN = "blue-enceladus-token"
INFLUX_ORG = "blue-enceladus"
INFLUX_BUCKET = "aircraft"

client = InfluxDBClient(
    url=INFLUX_URL,
    token=INFLUX_TOKEN,
    org=INFLUX_ORG
)

write_api = client.write_api(write_options=SYNCHRONOUS)

fake_planes = [
    {
        "hex": "7C1234",
        "callsign": "SAFE01",
        "risk_level": "SAFE",
        "distance": 42.5,
        "bearing": 25.0,
        "cpa_distance": 30.0,
        "cpa_time": 420.0,
        "latitude": -27.3842,
        "longitude": 153.1175,
    },
    {
        "hex": "7C12345",
        "callsign": "WARN01",
        "risk_level": "WARNING",
        "distance": 18.2,
        "bearing": 110.0,
        "cpa_distance": 8.5,
        "cpa_time": 180.0,
        "latitude": -27.4705,
        "longitude": 153.0260,
    },
    {
        "hex": "7C12346",
        "callsign": "DANGER1",
        "risk_level": "DANGER",
        "distance": 5.1,
        "bearing": 280.0,
        "cpa_distance": 1.2,
        "cpa_time": 45.0,
        "latitude": -27.5610,
        "longitude": 153.0850,
    },
]

def send_processed(data):
    p = Point("aircraft_processed")

    # Tags
    p = p.tag("hex", data["hex"])
    p = p.field("callsign", data["callsign"])
    p = p.field("risk_level", str(data["risk_level"]).strip().upper())

    # Fields
    for field in [
        "distance",
        "bearing",
        "cpa_distance",
        "cpa_time",
        "latitude",
        "longitude"
    ]:
        p = p.field(field, data[field])

    write_api.write(
        bucket=INFLUX_BUCKET,
        org=INFLUX_ORG,
        record=p
    )

for plane in fake_planes:
    send_processed(plane)
    print(f"Sent {plane['callsign']} - {plane['risk_level']}")

client.close()