#!/bin/sh
# Collects what a release needs from the PlatformIO builds into one folder:
#   sigly-<version>-<board>-bootloader.bin / -partitions.bin / -firmware.bin, boot_app0.bin
# and SHA256SUMS, a list of each file's fingerprint (SHA-256), so anyone can check that
# the file they downloaded is exactly the one GitHub built.
#
# Usage (after `pio run -e cyd -e c3`):  sh scripts/release_files.sh v0.3.0 dist
#
# Deliberately NO merged "one file at 0x0" image: esptool fills the gaps in such an image
# with 0xFF, and one gap is the NVS area at 0x9000 where your PIN vault lives. Flashing it
# would erase your wallet. The separate files below never touch 0x9000-0xDFFF.
set -eu
VERSION="$1"
OUT="${2:-dist}"
BOOT_APP0="$HOME/.platformio/packages/framework-arduinoespressif32/tools/partitions/boot_app0.bin"

mkdir -p "$OUT"
for board in cyd c3; do
  build=".pio/build/$board"
  cp "$build/bootloader.bin" "$OUT/sigly-$VERSION-$board-bootloader.bin"
  cp "$build/partitions.bin" "$OUT/sigly-$VERSION-$board-partitions.bin"
  cp "$build/firmware.bin" "$OUT/sigly-$VERSION-$board-firmware.bin"
done
cp "$BOOT_APP0" "$OUT/sigly-$VERSION-boot_app0.bin"

cd "$OUT"
sha256sum ./*.bin | sed 's# \./# #' > SHA256SUMS
cat SHA256SUMS
