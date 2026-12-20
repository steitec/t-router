#!/bin/bash
# Writes build/t-router.bin (or $IMAGE) into a T-Boot slot over USB: scripts/flash_slot.sh 1|2 [port]
# Checks the partition table of the device first and touches nothing else.
set -eo pipefail
cd "$(dirname "$0")/.."
[ "$1" = 1 ] || [ "$1" = 2 ] || { echo "usage: $0 1|2 [port]" >&2; exit 1; }
PORT="${2:-$(ls /dev/ttyACM* | head -1)}"
IMAGE="${IMAGE:-build/t-router.bin}"
. "${IDF_PATH:-$HOME/esp/esp-idf-v5.5.4}/export.sh" >/dev/null
TABLE="$(mktemp)"
trap 'rm -f "$TABLE"' EXIT
python -m esptool --chip esp32s3 -p "$PORT" --after no_reset read_flash 0x8000 0xC00 "$TABLE" >/dev/null
OFFSET="$(python - "$TABLE" "$1" "$IMAGE" <<'PY'
import os, struct, sys
table, slot, image = open(sys.argv[1], "rb").read(), int(sys.argv[2]), sys.argv[3]
for i in range(0, len(table), 32):
    magic, kind, sub, offset, size = struct.unpack("<HBBII", table[i:i + 12])
    if magic == 0x50AA and kind == 0 and sub == 0x10 + slot - 1:
        if os.path.getsize(image) > size:
            sys.exit("image is larger than the slot")
        print(hex(offset))
        break
else:
    sys.exit("slot not found: is T-Boot installed?")
PY
)"
echo "slot $1 at $OFFSET"
python -m esptool --chip esp32s3 -p "$PORT" -b 921600 --before no_reset --after hard_reset write_flash "$OFFSET" "$IMAGE"
