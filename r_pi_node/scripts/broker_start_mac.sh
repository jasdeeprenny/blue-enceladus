#!/bin/bash

echo "Starting MQTT broker..."

# Stop Homebrew mosquitto service if running to avoid port 1883 conflict
brew services stop mosquitto 2>/dev/null

# Start broker
mosquitto -c ../mqtt/config/mosquitto.conf --daemon

echo "MQTT broker started"