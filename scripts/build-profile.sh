#!/usr/bin/env bash
# Build a generic release with the public verification key only.
set -euo pipefail
profile=$1
target=${profile%-*}
scripts/ota-release.sh --list-boards | jq -e --arg p "$profile" 'index($p) != null' >/dev/null
build=$3
mkdir -p "$build"
defaults="sdkconfig.defaults;sdkconfig.defaults.$target"
rx=4 tx=5 pid=0x8000
case "$target" in
    esp32) rx=18 tx=19 ;;
    esp32c3) rx=20 tx=21 ;;
    esp32s3|esp32c6) rx=18 tx=17 ;;
    esp32h2) pid=0x8010 ;;
esac
cat >"$build/profile.defaults" <<CONFIG
CONFIG_CN105_UART_RX_PIN=$rx
CONFIG_CN105_UART_TX_PIN=$tx
CONFIG_DEVICE_VENDOR_ID=0xFFF1
CONFIG_DEVICE_PRODUCT_ID=$pid
CONFIG_COMPILER_OPTIMIZATION_SIZE=y
CONFIG_ENABLE_CHIP_SHELL=n
CONFIG_COMPILER_OPTIMIZATION_ASSERTIONS_SILENT=y
CONFIG_COMPILER_OPTIMIZATION_CHECKS_SILENT=y
CONFIG_CHIP_LOG_DEFAULT_LEVEL_ERROR=y
CONFIG
defaults="$defaults;$build/profile.defaults;sdkconfig.defaults.c3-recovery"
args=()
if [[ $target != esp32h2 ]]; then
    defaults="$defaults;sdkconfig.defaults.github-ota"
    args=(-D MATTER_CN105_GITHUB_OTA_REPO=maxffarrell/matter-cn105 -D "MATTER_CN105_GITHUB_OTA_PROFILE=$profile-cn105")
fi
if [[ $profile == *-dual ]]; then defaults="$defaults;sdkconfig.defaults.dual-release"; fi
idf.py -B "$build" -D IDF_TARGET="$target" -D SDKCONFIG="$build/sdkconfig.release" \
    -D "SDKCONFIG_DEFAULTS=$defaults" -D MATTER_CN105_MANUFACTURER=Mitsubishi \
    '-D MATTER_CN105_MODEL=CN105 Controller' -D "MATTER_CN105_OTA_PQ_PUBLIC_KEY=$2" \
    ${args[@]+"${args[@]}"} build
