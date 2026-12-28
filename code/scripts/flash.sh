#!/bin/sh
# Flashes a bring-up build to the board on USB and verifies it against the image.
# Usage: flash.sh [build-dir]   (default: the XIAO nRF54L15 build)
# Uses openocd/nrf54l15_commit.cfg so the last bytes of the image are not lost.
set -eu
code=$(cd "$(dirname "$0")/.." && pwd)
. "$code/scripts/env.sh"
dir="${1:-$code/firmware/recording/bringup/build/xiao_nrf54l15_nrf54l15_cpuapp}"
ncs west flash -d "$dir" --runner openocd \
	--config "$code/scripts/openocd/nrf54l15_commit.cfg" \
	--cmd-load nrf54l-load-commit --verify
