#!/bin/bash

echo "Stopping all services..."

# Stop ADS-B publisher
pkill -f adsb_publisher.py

# Stop dump1090
pkill -f dump1090

# Stop Mosquitto broker
pkill mosquitto

echo "All services stopped"