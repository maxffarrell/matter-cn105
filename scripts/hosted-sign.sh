#!/usr/bin/env bash
# Run only in the main-only signing environment. Never upload the signing directory.
set -euo pipefail
umask 077
work=$(mktemp -d)
trap 'rm -rf "$work"' EXIT
printf '%s\n' "${OTA_SIGNER_PEM:?}" >"$work/signer.pem"
unset OTA_SIGNER_PEM
printf "%s\n" "$FIRMWARE_PUBLIC_KEY" | "$OPENSSL_CLI" pkey -pubin -pubout -out "$work/public.pem"
"$OPENSSL_CLI" pkey -in "$work/signer.pem" -passin env:OTA_SIGNER_PASSWORD -pubout -out "$work/derived.pem"
cmp "$work/derived.pem" "$work/public.pem"
if [[ $PUBLISH != true ]]; then
    printf 'CN105 hosted signer check\n' >"$work/check"
    "$OPENSSL_CLI" pkeyutl -sign -rawin -inkey "$work/signer.pem" -passin env:OTA_SIGNER_PASSWORD -in "$work/check" -out "$work/sig"
    "$OPENSSL_CLI" pkeyutl -verify -rawin -pubin -inkey "$work/public.pem" -in "$work/check" -sigfile "$work/sig"
    exit
fi
scripts/sign-release.sh staged "$work/signer.pem" "$work/public.pem" third-party-notices.zip assets --passin env:OTA_SIGNER_PASSWORD
