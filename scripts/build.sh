#!/bin/bash
# Builds t-router: build/t-router.bin. IDF_PATH defaults to ~/esp/esp-idf-v5.5.4.
set -eo pipefail
cd "$(dirname "$0")/.."
. "${IDF_PATH:-$HOME/esp/esp-idf-v5.5.4}/export.sh" >/dev/null
idf.py build "$@"
