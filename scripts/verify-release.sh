#!/usr/bin/env bash
# Verify the files downloaded from a draft against an independently enrolled key.
set -euo pipefail
export LC_ALL=C
[[ $# == 3 ]] || { echo "Usage: $0 ASSETS TRUSTED_PUBLIC_PEM SOFTWARE_VERSION" >&2; exit 2; }
root=$(cd "$(dirname "$0")" && pwd)
openssl=${OPENSSL_CLI:-openssl}
assets=$(cd "$1" && pwd)
trusted=$2
number=$3
profile=esp32c3-wifi-cn105
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
ota=("$root/pq-ota.sh" --openssl "$openssl")

# Hash only the expected filenames. Never follow paths from a downloaded checksum list.
(cd "$assets" && sha256sum "$profile.bin" "$profile.manifest" "$profile.webota" \
    ota-public.pem third-party-notices.zip) | cmp - "$assets/SHA256SUMS"
unzip -tq "$assets/third-party-notices.zip"
"${ota[@]}" public-key "$trusted" "$work/enrolled"
"${ota[@]}" public-key "$assets/ota-public.pem" "$work/downloaded"
cmp "$work/enrolled" "$work/downloaded"
"${ota[@]}" verify-github "$assets" "$trusted" "$profile" "$number" 0xfff1 0x8000

# The web package has a distinct signed profile and a 92 + 4627 byte prefix.
head -c 4719 "$assets/$profile.webota" > "$work/esp32c3-web.manifest"
tail -c +4720 "$assets/$profile.webota" > "$work/esp32c3-web.bin"
cmp "$assets/$profile.bin" "$work/esp32c3-web.bin"
"${ota[@]}" verify-github "$work" "$trusted" esp32c3-web "$number" 0xfff1 0x8000
