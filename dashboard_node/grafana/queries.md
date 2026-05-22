# Grafana Flux Queries

## 1. Geomap - Aircraft Positions
from(bucket: "aircraft")
  |> range(start: -1m)
  |> filter(fn: (r) => r._measurement == "aircraft")
  |> filter(fn: (r) => r._field == "latitude" or r._field == "longitude")
  |> group(columns: ["hex", "_field"])
  |> last()
  |> pivot(rowKey: ["hex"], columnKey: ["_field"], valueColumn: "_value")
  |> filter(fn: (r) => exists r.latitude and exists r.longitude)

## 2. Table - Active Aircraft List
from(bucket: "aircraft")
  |> range(start: -1m)
  |> filter(fn: (r) => r._measurement == "aircraft")
  |> filter(fn: (r) => r._field == "altitude" or r._field == "speed" or r._field == "latitude" or r._field == "longitude" or r._field == "track")
  |> group(columns: ["hex", "callsign", "_field"])
  |> last()
  |> pivot(rowKey: ["hex"], columnKey: ["_field"], valueColumn: "_value")
  |> keep(columns: ["hex", "callsign", "altitude", "speed", "latitude", "longitude", "track"])

## 3. Stat - Aircraft Count
from(bucket: "aircraft")
  |> range(start: -1m)
  |> filter(fn: (r) => r._measurement == "aircraft")
  |> filter(fn: (r) => r._field == "altitude")
  |> group(columns: ["hex"])
  |> last()
  |> group()
  |> count()

## 4. Time series - Altitude over time
from(bucket: "aircraft")
  |> range(start: -5m)
  |> filter(fn: (r) => r._measurement == "aircraft")
  |> filter(fn: (r) => r._field == "altitude")
  |> group(columns: ["hex"])