#!/usr/bin/env bash
# Verify one signed release profile and reconstruct its emulator inputs.
set -euo pipefail
root=$(cd "$(dirname "$0")" && pwd)
board=$1
assets=$(realpath "$2")
key=$(realpath "$3")
kit=$4
profile=$board-cn105
target=${board%-*}
"$root/ota-release.sh" --list-boards | jq -e --arg p "$board" 'index($p) != null' >/dev/null
version=$("$root/ota-release.sh" --print-version)
number=$("$root/ota-release.sh" --print-software-version)
openssl=${OPENSSL_CLI:-openssl}
ota=("$root/pq-ota.sh" --openssl "$openssl")
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
"$openssl" pkeyutl -verify -rawin -pubin -inkey "$key" -in "$assets/ALL-SHA256SUMS" -sigfile "$assets/ALL-SHA256SUMS.sig"
pid=0x8000 ext=manifest
if [[ $target == esp32h2 ]]; then pid=0x8010 ext=ota; fi
for file in "$profile.bin" "$profile.webota" "$profile.$ext" "$profile-usb.zip" ota-public.pem third-party-notices.zip; do
    (cd "$assets"; sha256sum "$file") | grep -Fxf - "$assets/ALL-SHA256SUMS" >/dev/null
done
"${ota[@]}" public-key "$key" "$work/raw"
"${ota[@]}" public-key "$assets/ota-public.pem" "$work/downloaded"
cmp "$work/raw" "$work/downloaded"
mkdir "$kit"
kit=$(realpath "$kit")
unzip -q "$assets/$profile-usb.zip" -d "$kit"
cmp "$assets/$profile.bin" "$kit/matter_cn105.bin"
if [[ $target != esp32c2 && $target != esp32c61 ]]; then
    test -s "$kit/matter_cn105.elf"
fi
grep -Fxq "#define CONFIG_IDF_TARGET \"$target\"" "$kit/config/sdkconfig.h"
grep -Fxq "#define CONFIG_DEVICE_PRODUCT_ID $pid" "$kit/config/sdkconfig.h"
(cd "$work"; "$root/fw" factory "$kit" "$version"; cmp flash_args "$kit/flash_args"; cmp otadata.bin "$kit/otadata.bin")
cd "$work"
head -c 4719 "$assets/$profile.webota" >"$target-web.manifest"
tail -c +4720 "$assets/$profile.webota" >"$target-web.bin"
cmp "$assets/$profile.bin" "$target-web.bin"
"${ota[@]}" verify-github . "$key" "$target-web" "$number" 0xfff1 "$pid"
if [[ $ext == manifest ]]; then
    "${ota[@]}" verify-github "$assets" "$key" "$profile" "$number" 0xfff1 "$pid"
else
    "$root/fw" manifest "$assets/$profile.bin" 0xfff1 "$pid" "$number" "" raw
    tail -c 4627 "$assets/$profile.ota" >signature
    "$openssl" pkeyutl -verify -rawin -pubin -inkey "$key" -sigfile signature -in message
    cat "$assets/$profile.bin" header signature >payload
    "$root/fw" capacity "$kit" payload
    "$root/fw" create 0xfff1 "$pid" "$number" "$version" payload expected
    cmp expected "$assets/$profile.ota"
fi
