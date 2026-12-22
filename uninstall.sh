#!/bin/sh
# Remove the Session I/O audio driver.
set -eu

echo "==> Removing driver (sudo)"
sudo rm -rf "/Library/Audio/Plug-Ins/HAL/SessionIO.driver"

echo "==> Restarting coreaudiod (audio drops out for a moment)"
sudo killall coreaudiod 2>/dev/null || true

echo "Done."
