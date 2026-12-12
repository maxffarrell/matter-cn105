#!/usr/bin/env bash
# Find a CLI with ML-DSA-87 support on ubuntu-latest during runner rollouts.
set -euo pipefail
supports_mldsa() {
    "$1" list -signature-algorithms | grep -i 'ML-DSA-87' >/dev/null
}
if supports_mldsa openssl; then
    command -v openssl
    exit 0
fi
export PATH="/home/linuxbrew/.linuxbrew/bin:$PATH"
export HOMEBREW_NO_AUTO_UPDATE=1 HOMEBREW_NO_INSTALL_CLEANUP=1
cli="$(brew --prefix openssl@3)/bin/openssl"
if [[ ! -x "$cli" ]] || ! supports_mldsa "$cli"; then
    brew install openssl@3 >&2
fi
supports_mldsa "$cli"
echo "$cli"
