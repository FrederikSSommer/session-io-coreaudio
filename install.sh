#!/bin/sh
# Install the Session I/O audio driver. Uses the bundle next to this script
# (release folder) or in build/ (after `make driver`).
# It never touches quarantine attributes: if macOS blocks a downloaded copy,
# build the driver locally instead of working around Gatekeeper.
set -eu

HAL_DIR="/Library/Audio/Plug-Ins/HAL"
DRIVER="SessionIO.driver"

cd "$(dirname "$0")"

SRC="$DRIVER"
[ -d "$SRC" ] || SRC="build/$DRIVER"
if [ ! -d "$SRC" ]; then
	echo "error: $DRIVER not found; run 'make driver' first." >&2
	exit 1
fi

echo "==> Installing $DRIVER to $HAL_DIR (sudo)"
sudo rm -rf "$HAL_DIR/$DRIVER"
sudo cp -R "$SRC" "$HAL_DIR/"
sudo chown -R root:wheel "$HAL_DIR/$DRIVER"
# Ad-hoc re-sign in place: a copy-over can leave stale pages, and the sandboxed
# driver host is then killed at load even though codesign reports it valid.
sudo codesign --force --sign - "$HAL_DIR/$DRIVER"

# An upgrade only needs the driver's own host process restarted (SIGKILL: it
# ignores SIGTERM). A first install needs coreaudiod to discover the plug-in.
if pgrep -f 'Core Audio Driver \(SessionIO' >/dev/null 2>&1; then
	echo "==> Restarting the Session I/O driver process"
	sudo pkill -9 -f 'Core Audio Driver \(SessionIO' || true
else
	echo "==> Restarting coreaudiod (audio drops out for a moment)"
	sudo killall coreaudiod 2>/dev/null || true
fi

echo "Done. 'Session I/O' should appear in Audio MIDI Setup."
