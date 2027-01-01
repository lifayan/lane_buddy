#!/bin/sh
# Puts the built firmware into the app: the signed image as assets/firmware/lanebuddy.bin and its
# version (MAJOR.MINOR.PATCH from the firmware's VERSION file) as assets/firmware/version.txt.
# Run after code/scripts/build.sh; refuses an image whose MCUboot header version differs.
set -eu
app="$(cd "$(dirname "$0")/.." && pwd)"
bringup="$app/../../firmware/recording/bringup"
image="$bringup/build/xiao_nrf54l15_nrf54l15_cpuapp/bringup/zephyr/zephyr.signed.bin"
out="$app/assets/firmware"

field() { sed -n "s/^$1 = \([0-9]*\)\$/\1/p" "$bringup/VERSION"; }
version="$(field VERSION_MAJOR).$(field VERSION_MINOR).$(field PATCHLEVEL)"

[ -f "$image" ] || { echo "no image at $image: build the firmware first" >&2; exit 1; }

# MCUboot header: magic 0x96f3b83d, then ih_ver at offset 20 (major u8, minor u8, revision u16 LE)
magic=$(od -An -tx4 -N4 "$image" | tr -d ' ')
[ "$magic" = "96f3b83d" ] || { echo "$image is not a signed MCUboot image" >&2; exit 1; }
set -- $(od -An -tu1 -j20 -N4 "$image")
header="$1.$2.$(($3 + $4 * 256))"
[ "$header" = "$version" ] || {
	echo "image version $header is not VERSION $version: rebuild the firmware" >&2
	exit 1
}

mkdir -p "$out"
cp "$image" "$out/lanebuddy.bin"
echo "$version" > "$out/version.txt"
echo "bundled firmware $version ($(wc -c < "$out/lanebuddy.bin" | tr -d ' ') bytes)"
