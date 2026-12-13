#!/usr/bin/env bash
set -euo pipefail
export LC_ALL=C
root=$(cd "$(dirname "$0")/.." && pwd)
profiles=(esp32-wifi esp32c2-wifi esp32c3-wifi esp32c61-wifi esp32s3-wifi esp32c5-dual esp32c6-dual esp32h2-thread)
bench=esp32c3-wifi-bench
fail() { echo "$*" >&2; exit 1; }

version=$(sed -nE 's/^  "version": "([^"]+)",?$/\1/p' "$root/package.json")
part='(0|[1-9][0-9]{0,2})'
[[ $version =~ ^$part\.$part\.$part$ && $version != 0.0.0 ]] || fail 'Invalid firmware version'
number=$((BASH_REMATCH[1]*1000000 + BASH_REMATCH[2]*1000 + BASH_REMATCH[3]))

case ${1:-} in
    --print-version) echo "$version"; exit ;;
    --print-software-version) echo "$number"; exit ;;
    --print-build-version) echo "$version;$number"; exit ;;
    --check-board) [[ " ${profiles[*]} " == *" $2 "* && $2 != *" "* ]]; exit ;;
    --list-boards) printf '%s\n' "${profiles[@]}" | jq -Rsc 'split("\n")[:-1]'; exit ;;
    --verify-board|--package-board)
        [[ $# == 4 && $3 == --build-dir ]] || fail 'Expected PROFILE --build-dir BUILD'
        profile=$2
        build=$4
        ;;
    "")
        cd "$root"
        build=$(mktemp -d "$root/build-ota-bench-XXXXXX")
        trap 'rm -rf "$build"' EXIT
        idf.py -B "$build" -D IDF_TARGET=esp32c3 -D SDKCONFIG="$build/sdkconfig" \
            -D 'SDKCONFIG_DEFAULTS=sdkconfig.defaults;sdkconfig.defaults.ota-bench' build
        "$root/scripts/ota-release.sh" --package-board "$bench" --build-dir "$build"
        exit ;;
    *) fail 'Expected --list-boards, --verify-board, --package-board or --print-version' ;;
esac

[[ " ${profiles[*]} " == *" $profile "* || $profile == "$bench" ]] || fail "Unknown profile $profile"
target=${profile%-*}
network=${profile##*-}
pid=0x8000
if [[ $profile == "$bench" ]]; then
    target=esp32c3
    network=wifi
    pid=0x8001
fi
case "$target" in
    esp32) chip=0 ;; esp32c2) chip=12 ;; esp32c3) chip=5 ;; esp32c5) chip=23 ;;
    esp32c6) chip=13 ;; esp32c61) chip=20 ;; esp32h2) chip=16 ;; esp32s3) chip=9 ;;
    *) fail 'Unexpected chip' ;;
esac
config="$build/config/sdkconfig.h"
expect() {
    grep -Fxq "#define CONFIG_$1 ${2:-1}" "$config" || fail "Unexpected $profile setting: $1"
}
expect "IDF_TARGET_$(echo "$target" | tr '[:lower:]' '[:upper:]')"
expect ENABLE_CHIPOBLE
expect DEVICE_VENDOR_ID 0xFFF1
expect DEVICE_PRODUCT_ID "$pid"
expect ENABLE_OTA_REQUESTOR
if [[ $target != esp32s3 && $target != esp32c6 ]]; then
    expect CN105_UART_RX_PIN -1
    expect CN105_UART_TX_PIN -1
fi
linked() {
    grep -Eq "^[[:space:]]+0x0*[1-9a-f][0-9a-f]*[[:space:]]+.*$1" "$build/matter_cn105.map" ||
        fail "Missing linked symbol $1"
}
# Xtensa linker maps retain the Itanium length prefix on ReadAttribute.
linked 'ElectricalPowerMeasurementCluster(::|13)ReadAttribute'
linked 'ElectricalEnergyMeasurementCluster(::|13)ReadAttribute'
# Without a UART the compiler drops the entire publishing path.
if ! grep -Fxq '#define CONFIG_CN105_UART_RX_PIN -1' "$config"; then
    linked 'NotifyCumulativeEnergyMeasured'
fi
if [[ $network != thread ]]; then
    expect ENABLE_WIFI_STATION
    expect WIFI_NETWORK_COMMISSIONING_DRIVER
    expect WIFI_NETWORK_ENDPOINT_ID 0
elif grep -Fxq '#define CONFIG_WIFI_NETWORK_COMMISSIONING_DRIVER 1' "$config"; then
    fail 'Unexpected Wi-Fi driver'
fi
if [[ $network != wifi ]]; then
    expect ENABLE_MATTER_OVER_THREAD
    expect THREAD_NETWORK_COMMISSIONING_DRIVER
    expect OPENTHREAD_MTD
    expect OPENTHREAD_SRP_CLIENT
    expect OPENTHREAD_DNS_CLIENT
    linked 'GenericThreadDriver::Init\('
    if [[ $network == dual ]]; then
        expect THREAD_NETWORK_ENDPOINT_ID 3
        expect LWIP_IPV6_AUTOCONFIG
        expect ESP_COEX_SW_COEXIST_ENABLE
        linked 'ESPWiFiDriver::Init\('
        linked 'secondary_network_interface::create\('
    else
        expect THREAD_NETWORK_ENDPOINT_ID 0
    fi
elif grep -Fxq '#define CONFIG_THREAD_NETWORK_COMMISSIONING_DRIVER 1' "$config"; then
    fail 'Unexpected Thread driver'
fi
versions=$(grep -Eo -- '-DCHIP_CONFIG_SOFTWARE_VERSION_NUMBER=[0-9]+' "$build/build.ninja" | sort -u)
[[ $versions == "-DCHIP_CONFIG_SOFTWARE_VERSION_NUMBER=$number" ]] || fail 'Matter version mismatch'
if [[ $1 == --package-board ]]; then
    "$root/scripts/fw" create 0xFFF1 "$pid" "$number" "$version" "$build/matter_cn105.bin" "$build/matter_cn105.ota"
fi
details=$("$root/scripts/fw" verify "$build" "$chip" "$pid" "$number" "$version")
commit=$(git -C "$root" rev-parse HEAD)
if [[ -f "$build/ci-commit" ]]; then
    commit=$(cat "$build/ci-commit")
    [[ $commit =~ ^[0-9a-f]{40}$ ]] || fail 'Invalid CI build commit'
fi
result="{\"profile\":\"$profile\",\"vendorId\":65521,\"productId\":$((pid)),\"softwareVersion\":$number,\"softwareVersionString\":\"$version\",\"sourceCommit\":\"$commit\",$details}"
if [[ $profile == "$bench" ]]; then
    out="$root/build-release-artifacts"
    name="matter-cn105-$version-$profile"
    mkdir -p "$out"
    cp "$build/matter_cn105.ota" "$out/$name.ota"
    jq --arg file "$name.ota" '. + {otaFile:$file}' <<<"$result" >"$out/$name.json"
fi
echo "$result"
