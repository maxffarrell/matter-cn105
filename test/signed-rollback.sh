#!/usr/bin/env bash
# Run independent flash images concurrently and collect every exit status.
set -euo pipefail
kits=$1
profiles=$2
shift 2
logs=$(mktemp -d)
trap 'rm -rf "$logs"' EXIT
names=()
pids=()
while read -r board; do
    test -s "$kits/$board/matter_cn105.bin"
    case "$board" in
        esp32c2-wifi|esp32c61-wifi)
            echo "### $board (static checks only, no esp-emu target)"
            continue ;;
    esac
    # Reserve separate loopback ports for reset, damaged and timeout cases.
    ROLLBACK_PORT=$((24000 + 3 * ${#names[@]})) \
        test/boot-rollback.sh "$kits/$board" "$@" >"$logs/$board" 2>&1 &
    pids+=("$!")
    names+=("$board")
done < "$profiles"
(( ${#pids[@]} > 0 ))
result=0
for i in "${!pids[@]}"; do
    board=${names[i]}
    echo "### $board"
    if ! wait "${pids[i]}"; then
        echo "::error::Rollback failed for $board"
        result=1
    fi
    cat "$logs/$board"
done
exit "$result"
