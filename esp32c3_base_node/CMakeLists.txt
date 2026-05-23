# SPDX-License-Identifier: Apache-2.0

cmake_minimum_required(VERSION 3.20.0)
find_package(Zephyr REQUIRED HINTS $ENV{ZEPHYR_BASE})
project(esp32c3_base_node)

target_sources(app PRIVATE src/main.c src/heartbeat.c src/mqtt_client.c src/common.c src/json_utils.c src/compute.c src/gnss_thread.c src/aircraft_tracking.c src/risk_engine.c)