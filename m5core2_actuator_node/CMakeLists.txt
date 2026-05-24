# SPDX-License-Identifier: Apache-2.0

cmake_minimum_required(VERSION 3.20.0)
find_package(Zephyr REQUIRED HINTS $ENV{ZEPHYR_BASE})
project(m5core2_actuator_node)

target_sources(app PRIVATE src/main.c src/common.c src/display.c src/json_utils.c src/mqtt_client.c src/speaker.c src/vibrator.c)