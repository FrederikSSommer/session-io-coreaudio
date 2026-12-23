# Session I/O audio driver for macOS

An unofficial CoreAudio driver for the **Native Instruments Guitar Rig Session
I/O** (USB `17cc:1915`) on Apple Silicon Macs. It makes the interface show up as
a normal 2-in / 2-out sound card. Audio only, no MIDI.

It is a userspace AudioServer plug-in: no kernel extension, and no need to turn
off SIP or Gatekeeper. It does not touch the device's firmware.

> **Unofficial.** Not made, endorsed by or affiliated with Native Instruments,
> whose names are trademarks of Native Instruments GmbH. Use at your own risk.

## Status

Tested on **one** unit, on one Mac (Apple M3, macOS 26.2), through a USB dock.

| Tested on hardware | Result |
| --- | --- |
| Both inputs and both outputs, 48 kHz | works |
| 10 minutes at 48 kHz / 128 frames, quiet Mac | no clicks, no errors |
| 10 minutes at 48 kHz / 128 frames, Safari open | 3 clicks |
| Round trip at 48 kHz, 64 / 128 / 256 frames | about 13 / 15 / 17 ms |
| GarageBand with live monitoring, 44.1 kHz | works, short test only |
| Unplugged for about 20 s while GarageBand was open, one try | input resumed by itself |

**Not tested:** 96 and 192 kHz through macOS (only seconds-long engine tests),
sleep/wake, sessions over 10 minutes, a direct connection without a dock, Intel Macs, and other macOS versions.

Known issue: heavy activity on the Mac can delay the USB thread by several
milliseconds, which may be heard as a click. Closing busy apps helped here.

## Install

You build it yourself. The driver is only ad-hoc signed, not notarized, so macOS
blocks a downloaded copy; a local build does not have that problem.

```sh
xcode-select --install     # once, if you don't have the command line tools
make test                  # no hardware needed
make driver
./install.sh               # asks for your password; audio drops out briefly
```

**Session I/O** then appears in Audio MIDI Setup and in your audio apps. Turn the
volume down before you connect headphones or speakers.

To remove it:

```sh
./uninstall.sh
```

## If something is wrong

- `make driver-log` shows one `clk:` line per second with underruns, rejected
  USB transfers (`errs`) and bad packets (`chk_errs`).
- `make handshake && ./build/handshake` prints what the device reports. Only one
  program can own the device, so uninstall the driver first.
- `make iotest && ./build/iotest 20 --latency` measures the round trip. Connect
  an output to an input with a cable first.

The driver refuses any device that reports something other than data alignment 2
with one stereo stream each way.

## Changes from rk3-coreaudio

This is a modified version (December 2026) of
[jbuchanan/rk3-coreaudio](https://github.com/jbuchanan/rk3-coreaudio), a fork of
[mihaimetal/rk3-coreaudio](https://github.com/mihaimetal/rk3-coreaudio), the
driver for the Rig Kontrol 3. Nearly all of the engine is their work.

- Targets `17cc:1915`, with its own name, bundle ID, device UID and factory UUID,
  so it is separate from the Rig Kontrol 3 driver.
- Never sends the Rig Kontrol 3 pedal, LED and display commands.
- Keeps a reserve of the device's packet pattern, and sheds excess input
  buffering gradually instead of skipping samples. Both used to cause clicks.
- Uses more buffering by default: about 3-4 ms more latency, fewer dropouts.
- New tests: `formattest`, `draintest` and `cadencetest`.

The original README is in
[docs/README-RigKontrol3.md](docs/README-RigKontrol3.md). It and the other files
in `docs/` describe the Rig Kontrol 3 and do not apply to this device.

## License

GPL-2.0, see [LICENSE](LICENSE). The protocol logic derives from the Linux
`snd-usb-caiaq` driver.
