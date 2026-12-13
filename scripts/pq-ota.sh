#!/usr/bin/env bash
# Sign locally with OpenSSL 3.5+ and keep passwords out of command arguments.
set -euo pipefail
umask 077
export LC_ALL=C
fw=$(cd "$(dirname "$0")" && pwd)/fw
openssl=openssl
if [[ ${1:-} == --openssl ]]; then openssl=$2; shift 2; fi
fail() { echo "PQ OTA: $*" >&2; exit 1; }
absolute() { case "$1" in /*) echo "$1";; *) echo "$PWD/$1";; esac; }
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
command=${1:-}
shift
pass=()
migration=
case "$command" in
    public-key)
        [[ $# == 2 ]] || fail 'Expected PUBLIC_PEM OUTPUT'
        key=$(absolute "$1")
        output=$(absolute "$2")
        ;;
    verify-github)
        [[ $# == 6 ]] || fail 'Expected ASSETS PUBLIC_PEM PROFILE VERSION VID PID'
        assets=$(absolute "$1")
        key=$(absolute "$2")
        profile=$3 number=$4 vid=$5 pid=$6
        [[ $profile =~ ^[a-z0-9][a-z0-9_-]{0,63}$ ]] || fail 'Invalid profile'
        ;;
    package|package-web|package-github)
        [[ $# -ge 3 ]] || fail 'Expected BUILD SIGNING_KEY OUTPUT'
        build=$(absolute "$1")
        key=$(absolute "$2")
        output=$(absolute "$3")
        shift 3
        while [[ $# -gt 0 ]]; do
            case "$1" in
                --passin) pass=(-passin "$2") ;;
                --migration-anchor)
                    [[ $command == package ]] || fail 'Migration requires Matter OTA'
                    migration=$(absolute "$2") ;;
                *) fail "Unknown argument: $1" ;;
            esac
            shift 2
        done ;;
    *) fail 'Expected public-key, package, package-web, package-github or verify-github' ;;
esac
cd "$work"
verify() {
    [[ $(wc -c <signature) -eq 4627 ]] || fail 'Wrong ML-DSA-87 signature size'
    "$openssl" pkeyutl -verify -rawin -pubin -keyform DER -inkey public.der -sigfile signature -in message
}
if [[ $command == public-key || $command == verify-github ]]; then
    "$openssl" pkey -pubin -in "$key" -pubout -outform DER -out public.der
    "$fw" key public.der
    if [[ $command == public-key ]]; then
        (set -C; cat raw >"$output")
        exit
    fi
    trailer="$assets/$profile.manifest"
    [[ $(wc -c <"$trailer") -eq 4719 ]] || fail 'Wrong manifest size'
    "$fw" manifest "$assets/$profile.bin" "$vid" "$pid" "$number" "$profile" raw
    head -c 92 "$trailer" | cmp - header
    tail -c 4627 "$trailer" >signature
    verify
    exit
fi

cache="$build/CMakeCache.txt"
config="$build/config/sdkconfig.h"
image="$build/matter_cn105.bin"
value() {
    local result
    result=$(sed -nE "s/^($1)=([^[:cntrl:]]+)$/\\2/p" "$cache")
    [[ -n $result && $result != *$'\n'* ]] || fail "Missing or ambiguous $1"
    echo "$result"
}
anchor=$(value MATTER_CN105_OTA_PQ_PUBLIC_KEY:FILEPATH)
version=$(value CN105_BUILD_VERSION:INTERNAL 2>/dev/null || value PROJECT_VER:STRING)
number=$(value CN105_BUILD_NUMBER:INTERNAL 2>/dev/null || value PROJECT_VER_NUMBER:STRING)
vid=$(awk '$2=="CONFIG_DEVICE_VENDOR_ID"{print $3}' "$config")
pid=$(awk '$2=="CONFIG_DEVICE_PRODUCT_ID"{print $3}' "$config")
if grep -Fxq '#define CONFIG_APP_PROJECT_VER_FROM_CONFIG 1' "$config"; then fail 'Set the version in CMake'; fi
target=$(awk '$2=="CONFIG_IDF_TARGET"{gsub(/"/,"",$3);print $3}' "$config")
[[ $target =~ ^esp32[a-z0-9]*$ ]] || fail 'Missing ESP target'
profile=
if [[ $command == package-github || -n $migration ]]; then
    destination=$(value MATTER_CN105_GITHUB_OTA_PROFILE:STRING)
    [[ $destination =~ ^[a-z0-9][a-z0-9_-]{0,63}$ ]] || fail 'Invalid GitHub OTA profile'
fi
if [[ $command == package-github || $command == package-web ]]; then
    if grep -Eq '^MATTER_CN105_(SETUP_FILE:FILEPATH|DEVICE_NAME:STRING|NODE_LABEL:STRING)=.+' "$cache" ||
       grep -Eq '^#define CONFIG_DEFAULT_WIFI_(SSID|PASSWORD) ".+"' "$config"; then
        fail 'Refusing to publish a personalized build'
    fi
    if [[ $command == package-github ]]; then
        [[ $destination == "$target"-* ]] || fail 'Wrong profile for target'
        profile=$destination
    else
        profile="$target-web"
    fi
fi
"$openssl" pkey ${pass[@]+"${pass[@]}"} -in "$key" -pubout -outform DER -out public.der
"$fw" key public.der
cmp raw "${migration:-$anchor}" || fail 'Signing key does not match the enrolled anchor'
"$fw" manifest "$image" "$vid" "$pid" "$number" "$profile" "$anchor"
"$openssl" pkeyutl -sign -rawin -inkey "$key" ${pass[@]+"${pass[@]}"} -in message -out signature
verify
cat header signature >trailer
if [[ -z $profile ]]; then
    cat "$image" trailer >payload
    "$fw" capacity "$build" payload
    "$fw" create "$vid" "$pid" "$number" "$version" payload result
    (set -C; cat result >"$output")
else
    "$fw" capacity "$build" "$image"
    if [[ $command == package-web ]]; then
        (set -C; cat trailer "$image" >"$output")
    else
        mkdir "$output"
        cp "$image" "$output/$profile.bin"
        cp trailer "$output/$profile.manifest"
    fi
fi
