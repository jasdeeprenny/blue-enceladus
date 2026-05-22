#!/bin/bash

echo "Starting all services..."

# Stop system mosquitto to avoid port 1883 conflict
sudo systemctl stop mosquitto 2>/dev/null

# Start Mosquitto broker
echo "Starting MQTT broker..."
mosquitto -c ../mqtt/config/mosquitto.conf --daemon
echo "MQTT broker started"

# Start dump1090
echo "Starting dump1090..."
../dump1090/dump1090 --interactive --net &
echo "dump1090 started"

# Wait for dump1090 to be ready
sleep 2

# Start ADS-B publisher
echo "Starting ADS-B publisher..."
python3 ../mqtt/adsb_publisher.py &
echo "ADS-B publisher started"