#!/bin/sh
# Runs the host tests, then builds the bring-up firmware for every board target.
# Fails on any build error or compiler warning.
set -eu
code=$(cd "$(dirname "$0")/.." && pwd)
app="$code/firmware/recording/bringup"
. "$code/scripts/env.sh"

"$app/tests/host/run.sh"
"$code/firmware/reporting/tests/run.sh"

TARGETS="xiao_nrf54l15/nrf54l15/cpuapp"
# Phase 2: TARGETS="$TARGETS swim/nrf54l15/cpuapp"

mkdir -p "$app/build"
for t in $TARGETS; do
	d="$app/build/$(echo "$t" | tr / _)"
	log="$d.log"
	if ! ncs west build -p always -b "$t" -d "$d" "$app" >"$log" 2>&1; then
		tail -40 "$log"
		echo "build FAILED for $t (full log: $log)"
		exit 1
	fi
	if grep -q 'warning:' "$log"; then
		grep 'warning:' "$log"
		echo "build has warnings for $t (full log: $log)"
		exit 1
	fi
	echo "built $t -> $d"
done
