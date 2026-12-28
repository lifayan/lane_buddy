#!/bin/sh
# Builds and runs the host unit tests for the swim analysis library with the Mac's clang.
set -eu
here=$(cd "$(dirname "$0")" && pwd)
lib=$(cd "$here/.." && pwd)
out="${TMPDIR:-/tmp}/lapbuddy-swim-tests"
mkdir -p "$out"
cc -std=c11 -Wall -Wextra -Werror -I"$lib/src" \
	"$here/test_swim.c" "$lib"/src/*.c -lm -o "$out/test_swim"
"$out/test_swim"
