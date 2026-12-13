#!/usr/bin/env bash
# Prepare a complete release from isolated builds. Only the public files go in OUT.
set -euo pipefail
umask 077
export LC_ALL=C
root=$(cd "$(dirname "$0")" && pwd)
builds=$(realpath "$1")
signer=$(realpath "$2")
public=$(realpath "$3")
notices=$(realpath "$4")
mkdir "$5"
out=$(realpath "$5")
shift 5
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
boards=$("$root/ota-release.sh" --list-boards | jq -r '.[]')
for board in $boards; do
    "$root/package-profile.sh" "$board" "$builds/$board/build-release" "$signer" "$work/$board" "$@"
    cp "$work/$board/"* "$out/"
done
cp "$public" "$out/ota-public.pem"
cp "$notices" "$out/third-party-notices.zip"
cd "$out"
# Retain the original C3 client checksum list alongside the signed full inventory.
sha256sum esp32c3-wifi-cn105.{bin,manifest,webota} ota-public.pem third-party-notices.zip >SHA256SUMS
sha256sum * >ALL-SHA256SUMS
"${OPENSSL_CLI:-openssl}" pkeyutl -sign -rawin -inkey "$signer" "$@" -in ALL-SHA256SUMS -out ALL-SHA256SUMS.sig
"$root/verify-release.sh" . "$public" "$("$root/ota-release.sh" --print-software-version)"
for board in $boards; do
    "$root/verify-profile.sh" "$board" . "$public" "$work/$board-kit"
done
