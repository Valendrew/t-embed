#!/bin/bash
set -eu
cd "$(dirname "$0")/.."
# Exercise the exact cJSON revision bundled with the board toolchain.
docker run --rm --network none --user "$(id -u):$(id -g)" -e HOME=/tmp \
    -v "$PWD:/project:ro" -w /project --entrypoint sh espressif/idf:v5.5.2 -ec '
    json="$IDF_PATH/components/json/cJSON"
    gcc -c "$json/cJSON.c" -o /tmp/json.o
    g++ -std=c++17 -I"$json" tests/wifi.cpp /tmp/json.o -o /tmp/test-wifi
    /tmp/test-wifi'
