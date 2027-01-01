#!/bin/sh
# Unit tests of the swimmer app, the shared protocol cases among them.
cd "$(dirname "$0")/.." && exec flutter test "$@"
