# Grafana Flux Queries

## 1. Geomap - Aircraft Positions
from(bucket: "aircraft")
  |> range(start: -1m)
  |> filter(fn: (r) => r._measurement == "aircraft")
  |> filter(fn: (r) =>
    r._field == "latitude" or
    r._field == "longitude"
  )
  |> toFloat()
  |> group(columns: ["hex", "callsign"])
  |> pivot(rowKey: ["hex", "callsign"], columnKey: ["_field"], valueColumn: "_value")
  |> filter(fn: (r) => exists r.latitude and exists r.longitude)
  |> keep(columns: ["hex", "callsign", "latitude", "longitude"])
  |> group()

## 2. Table - Active Aircraft List
from(bucket: "aircraft")
  |> range(start: -1m)
  |> filter(fn: (r) => r._measurement == "aircraft")
  |> filter(fn: (r) =>
    r._field == "altitude" or
    r._field == "speed" or
    r._field == "latitude" or
    r._field == "longitude" or
    r._field == "track"
  )
  |> toFloat()
  |> group(columns: ["hex", "callsign"])
  |> pivot(rowKey: ["hex", "callsign"], columnKey: ["_field"], valueColumn: "_value")
  |> keep(columns: ["hex", "callsign", "altitude", "speed", "latitude", "longitude", "track"])
  |> group()

## 3. Stat - Aircraft Count
from(bucket: "aircraft")
  |> range(start: -1m)
  |> filter(fn: (r) => r._measurement == "aircraft")
  |> filter(fn: (r) => r._field == "altitude")
  |> group(columns: ["hex"])
  |> last()
  |> group()
  |> count(column: "_value")

## 4. Time series - Altitude over time
from(bucket: "aircraft")
  |> range(start: -1m)
  |> filter(fn: (r) => r._measurement == "aircraft")
  |> filter(fn: (r) => r._field == "altitude")
  |> group(columns: ["hex"])