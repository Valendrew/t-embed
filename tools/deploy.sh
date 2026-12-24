#!/bin/bash
# Test, build, flash and check the board. --check stops before flashing.
# Prints one line per step; full output is in build/deploy/<step>.log.
set -euo pipefail
cd "$(dirname "$0")/.."
case "${1:-}" in
    ""|--check) mode=${1:-} ;;
    *) echo "Usage: tools/deploy.sh [--check]" >&2; exit 2 ;;
esac
logs=build/deploy
mkdir -p "$logs"
rm -f "$logs"/*.log
errors='error:|CMake Error|undefined reference|^(FAIL|ERROR|FAILED):|^Traceback|Assertion|fatal|failed:'

step() {
    local name=$1 log=$logs/$1.log found
    shift
    if "$@" >"$log" 2>&1; then
        echo "OK   $name"
        return
    fi
    echo "FAIL $name (full output: $log)"
    # Show the first reported errors; fall back to the end if none are recognised.
    found=$(grep -nE -m 3 -A 12 "$errors" "$log" | cut -c1-300 | head -n 40 || true)
    if [[ -n $found ]]; then echo "$found"; else tail -n 30 "$log" | cut -c1-300; fi
    exit 1
}
writes_verified() {
    local count
    count=$(grep -c 'Hash of data verified' "$logs/flash.log" || true)
    echo "$count of 3 writes verified"
    [[ $count -eq 3 ]]
}
board_status() {
    for _ in 1 2 3 4 5; do
        sleep 3
        if python3 tools/board.py status; then return 0; fi
    done
    return 1
}

step unit-tests python3 -m unittest discover -s tests
step wifi-tests tools/test-wifi.sh
step build tools/build-board.sh
if [[ $mode == --check ]]; then exit; fi
step flash python3 tools/board.py flash
step writes-verified writes_verified
step status board_status
