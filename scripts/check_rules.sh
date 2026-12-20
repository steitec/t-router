#!/bin/bash
# Project rules that a compiler does not check. Exit code 1 if one is broken.
cd "$(dirname "$0")/.."
bad=0
check() { if grep -rnE "$2" --include=*.c --include=*.cpp --include=*.h --include=CMakeLists.txt main components; then echo "-> $1"; bad=1; fi; }
check "would erase or overwrite data of T-Boot or the other slot" 'nvs_flash_erase|nvs_flash_deinit|esp_ota_begin|esp_ota_write|esp_partition_(write|erase)|esp_flash_(write|erase)'
if grep -rnE 'nvs_(open|set|erase)' main components --include=*.c --include=*.cpp | grep -v '^components/settings/'; then
    echo "-> NVS is only used by the settings component"; bad=1
fi
if grep -nE 'nvs_open\(' components/settings/settings.cpp | grep -vE 'tbootNvsNamespace\(\)|"tboot_wifi", NVS_READONLY'; then
    echo "-> wrong NVS namespace"; bad=1
fi
for f in components/router_tables/*.c components/router_core/netif_hooks.[ch] components/dhcpserver/dhcpserver.c; do
    grep -q SPDX-License-Identifier "$f" || { echo "$f: license header missing"; bad=1; }
done
[ $bad = 0 ] && echo "rules ok"
exit $bad
