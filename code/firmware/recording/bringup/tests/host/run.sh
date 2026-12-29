#!/bin/sh
# Builds and runs the host unit tests for src/logic/ with the Mac's clang.
set -eu
here=$(cd "$(dirname "$0")" && pwd)
app=$(cd "$here/../.." && pwd)
out="${TMPDIR:-/tmp}/lapbuddy-host-tests"
mkdir -p "$out"
cc -std=c11 -Wall -Wextra -Werror -I"$app/src/logic" -I"$app/../../reporting/src" \
	"$here/test_logic.c" "$app"/src/logic/*.c -lm -o "$out/test_logic"
"$out/test_logic"
