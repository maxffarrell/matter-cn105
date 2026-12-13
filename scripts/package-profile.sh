#!/usr/bin/env bash
# Run offline, with OPENSSL_CLI and optionally --passin env:NAME.
set -euo pipefail
umask 077
root=$(cd "$(dirname "$0")" && pwd)
board=$1
target=${board%-*}
profile=$board-cn105
build=$(realpath "$2")
key=$(realpath "$3")
out=$4
shift 4
"$root/ota-release.sh" --list-boards | jq -e --arg p "$board" 'index($p) != null' >/dev/null
config=$build/config/sdkconfig.h
grep -Fxq "#define CONFIG_IDF_TARGET \"$target\"" "$config"
grep -Fxq '#define CONFIG_CN105_SIGNED_WEB_OTA 1' "$config"
version=$("$root/ota-release.sh" --print-version)
number=$("$root/ota-release.sh" --print-software-version)
grep -Fxq "CN105_BUILD_NUMBER:INTERNAL=$number" "$build/CMakeCache.txt"
grep -Fxq "CN105_BUILD_VERSION:INTERNAL=$version" "$build/CMakeCache.txt"
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
kit=$work/kit
mkdir -p "$kit"/{bootloader/config,config,partition_table}
cp "$build/bootloader/bootloader.bin" "$kit/bootloader/"
cp "$build/partition_table/partition-table.bin" "$kit/partition_table/"
cp "$build/matter_cn105.bin" "$kit/"
# esp-emu needs the linked sections and symbols for Bluetooth initialization.
if [[ $target != esp32c2 && $target != esp32c61 ]]; then
    if [[ -f "$build/stripped.elf" ]]; then
        cp "$build/stripped.elf" "$kit/matter_cn105.elf"
    else
        [[ -z ${GITHUB_ACTIONS:-} ]] || exit 1
        objcopy=$(sed -n 's/^CMAKE_OBJCOPY:FILEPATH=//p' "$build/CMakeCache.txt")
        "$objcopy" --strip-debug "$build/matter_cn105.elf" "$kit/matter_cn105.elf"
    fi
    if LC_ALL=C grep -aEq '/Users/|/home/|/private/var/|build-private/' "$kit/matter_cn105.elf"; then
        echo "Local path in release ELF" >&2
        exit 1
    fi
fi
for f in config/sdkconfig.h bootloader/config/sdkconfig.h; do
    grep -E '^#define CONFIG_(IDF_TARGET|BOOTLOADER_OFFSET_IN_FLASH|PARTITION_TABLE_OFFSET|BOOTLOADER_APP_ROLLBACK_ENABLE|ESPTOOLPY_FLASHSIZE_[48]MB|CN105_UART_(RX|TX)_PIN|DEVICE_PRODUCT_ID) ' "$build/$f" > "$kit/$f"
done
(cd "$kit"; "$root/fw" factory . "$version"; zip -qXr "$work/usb.zip" .)
ota=("$root/pq-ota.sh" --openssl "${OPENSSL_CLI:-openssl}")
"${ota[@]}" package-web "$build" "$key" "$work/webota" "$@"
if [[ $target == esp32h2 ]]; then
    grep -Fxq '#define CONFIG_ENABLE_OTA_REQUESTOR 1' "$config"
    grep -Fxq '#define CONFIG_DEVICE_PRODUCT_ID 0x8010' "$config"
    mkdir "$out"
    "${ota[@]}" package "$build" "$key" "$out/$profile.ota" "$@"
    cp "$kit/matter_cn105.bin" "$out/$profile.bin"
else
    grep -Fxq "MATTER_CN105_GITHUB_OTA_PROFILE:STRING=$profile" "$build/CMakeCache.txt"
    grep -Fxq 'MATTER_CN105_GITHUB_OTA_REPO:STRING=maxffarrell/matter-cn105' "$build/CMakeCache.txt"
    "${ota[@]}" package-github "$build" "$key" "$out" "$@"
fi
cp "$work/webota" "$out/$profile.webota"
cp "$work/usb.zip" "$out/$profile-usb.zip"
