#!/bin/bash

echo "Starting MQTT broker..."

# Stop system mosquitto to avoid port 1883 conflict
sudo systemctl stop mosquitto 2>/dev/null

# Start broker
mosquitto -c ../mqtt/config/mosquitto.conf --daemon

echo "MQTT broker started"