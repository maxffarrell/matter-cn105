#!/usr/bin/env bash
# Inside the pinned SDK container. Export only the files needed by the signer.
set -euo pipefail
board=$1
build=build-release
# All production boards must retain the live CN105 to Matter reporting path.
grep -Eq '^[[:space:]]+0x0*[1-9a-f][0-9a-f]*[[:space:]]+.*NotifyCumulativeEnergyMeasured' "$build/matter_cn105.map"
out="staged/$board/$build"
mkdir -p "$out"
(cd "$build"; cp --parents matter_cn105.bin bootloader/bootloader.bin partition_table/partition-table.bin \
    config/sdkconfig.h bootloader/config/sdkconfig.h CMakeCache.txt "../$out/")
if [[ $board != esp32c2-wifi && $board != esp32c61-wifi ]]; then
    objcopy=$(sed -n 's/^CMAKE_OBJCOPY:FILEPATH=//p' "$build/CMakeCache.txt")
    "$objcopy" --strip-debug "$build/matter_cn105.elf" "$out/stripped.elf"
fi
if [[ $board == esp32c3-wifi ]]; then
    while read -r item; do
        case "$item" in
            ESP-IDF/lwip/COPYING) from="$IDF_PATH/components/lwip/lwip/COPYING" ;;
            ESP-IDF/*) from="$IDF_PATH/${item#*/}" ;;
            Matter-CN105/*) from="${item#*/}" ;;
            MitsubishiCN105ESPHome/*) from="components/cn105_core/vendor/$item" ;;
            managed-components/*) from="managed_components/${item#*/}" ;;
            mldsa-native/*) from="$build/_deps/mldsa_native-src/${item#*/}" ;;
            *) exit 1 ;;
        esac
        install -Dm644 "$from" "staged/notices/$item"
    done < scripts/notice-files.txt
fi
