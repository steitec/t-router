#!/bin/bash
# Builds t-router: build/t-router.bin. With --test a build with a simulated WiFi device in build-test/.
# IDF_PATH defaults to ~/esp/esp-idf-v5.5.4.
set -eo pipefail
cd "$(dirname "$0")/.."
. "${IDF_PATH:-$HOME/esp/esp-idf-v5.5.4}/export.sh" >/dev/null
if [ "$1" = --test ]; then
    idf.py -B build-test -D SDKCONFIG=build-test/sdkconfig -D VIRTUAL_CLIENT=1 build
else
    idf.py build
fi
