# Source this file, then prefix SDK commands with `ncs`, e.g.  ncs west build ...
# Runs the command inside the nRF Connect SDK toolchain with ZEPHYR_BASE set.
NCS_VERSION=v3.4.2
NCS_DIR="${NCS_DIR:-/opt/nordic/ncs/$NCS_VERSION}"
export NCS_VERSION NCS_DIR

ncs() {
	nrfutil sdk-manager toolchain launch --ncs-version "$NCS_VERSION" -- \
		env ZEPHYR_BASE="$NCS_DIR/zephyr" "$@"
}
