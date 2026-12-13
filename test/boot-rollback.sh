#!/usr/bin/env bash
# Only synthetic flash and a loopback control socket are used.
set -euo pipefail
umask 077
root=$(cd "$(dirname "$0")/.." && pwd)
fw="$root/scripts/fw"
build=$(cd "$1" && pwd)
shift
emulator=esp-emu
images=()
symbols=()
if [[ -f "$build/matter_cn105.elf" ]]; then symbols=(--elf "$build/matter_cn105.elf"); fi
cases=(reset damaged)
while [[ $# -gt 0 ]]; do
    case "$1" in
        --emulator) emulator=$2; shift ;;
        --images)
            images=("$(realpath "$2")" "$(realpath "$3")")
            # The generic CI ELF does not match either release binary.
            symbols=()
            shift 2 ;;
        --timeout-test) [[ -f "$build/matter_cn105.elf" ]] || exit 2; cases+=(timeout) ;;
        *) echo "Unknown option $1" >&2; exit 1 ;;
    esac
    shift
done
work=$(mktemp -d)
pid=
cleanup() {
    if [[ -n $pid ]]; then
        kill "$pid" 2>/dev/null || true
        wait "$pid" 2>/dev/null || true
        pid=
    fi
}
trap 'cleanup; rm -rf "$work"' EXIT
cd "$work"

control() {
    local reply
    exec 3<>"/dev/tcp/127.0.0.1/$port"
    printf '%s\n' "$1" >&3
    IFS= read -r -t 5 reply <&3
    exec 3>&-
    [[ $reply == ok ]] || { echo "Control failed: $reply" >&2; exit 1; }
}
wait_for_log() {
    local deadline=$((SECONDS+${2:-45}))
    until grep -aFq "$1" boot.log; do
        if ! kill -0 "$pid" 2>/dev/null || (( SECONDS >= deadline )); then
            echo "Emulator stopped or timed out before $1" >&2
            exit 1
        fi
        sleep 0.25
    done
}
check_slots() {
    control "read-region $metadata 8192 slots.bin"
    "$fw" slots slots.bin "$1"
}
for mode in "${cases[@]}"; do
    "$fw" trial "$build" "$mode" ${images[@]+"${images[@]}"} >offsets
    read -r chip metadata trial fallback <offsets
    port=$((24000 + RANDOM))
    "$emulator" --chip "$chip" --firmware flash.bin ${symbols[@]+"${symbols[@]}"} \
        --control-tcp "127.0.0.1:$port" --net user --timeout 480 >boot.log 2>&1 &
    pid=$!
    wait_for_log "Loaded app from partition at offset $trial"
    if [[ $mode == damaged ]]; then
        wait_for_log 'No verified rollback slot'
        check_slots 1
        echo "Damaged fallback detected. Trial remains unconfirmed."
    else
        sleep 2
        check_slots 1
        if [[ $mode == timeout ]]; then
            wait_for_log 'OTA health deadline expired' 390
        else
            control reset
        fi
        wait_for_log "Loaded app from partition at offset $fallback"
        check_slots 4
        echo "$mode: booted $trial PENDING, then $fallback VALID. Trial ABORTED."
    fi
    cleanup
done
