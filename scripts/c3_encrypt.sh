#!/bin/bash
# Encrypts the C3 build on this computer, ready to be written to a board whose flash-encryption
# eFuses are already burned with the SAME key. It never touches the board and burns nothing.
#   scripts/c3_encrypt.sh <keyfile>          (needs: pip install esptool; pio run -e c3 done)
# Output: .pio/build/c3/enc/*.bin plus the write command, printed at the end.
set -euo pipefail
KEY="${1:?usage: c3_encrypt.sh <32-byte key file>}"
B=.pio/build/c3
BOOT_APP0="$HOME/.platformio/packages/framework-arduinoespressif32/tools/partitions/boot_app0.bin"
[ "$(wc -c < "$KEY")" -eq 32 ] || { echo "key must be exactly 32 bytes (AES-128-XTS)"; exit 1; }
mkdir -p "$B/enc"
enc() { # file address
  espsecure encrypt-flash-data --aes-xts --keyfile "$KEY" --address "$2" -o "$B/enc/$(basename "$1")" "$1"
  # proof the encryption is reversible with this key: decrypt and compare
  espsecure decrypt-flash-data --aes-xts --keyfile "$KEY" --address "$2" -o "$B/enc/check.bin" "$B/enc/$(basename "$1")"
  cmp -n "$(wc -c < "$1")" "$1" "$B/enc/check.bin" && echo "ok  $(basename "$1") @ $2"
}
enc "$B/bootloader.bin" 0x0
enc "$B/partitions.bin" 0x8000
enc "$BOOT_APP0"        0xe000
enc "$B/firmware.bin"   0x10000
rm -f "$B/enc/check.bin"
echo
echo "To write (only on a board with the matching key burned):"
echo "  esptool --chip esp32c3 --port <PORT> write-flash 0x0 $B/enc/bootloader.bin 0x8000 $B/enc/partitions.bin 0xe000 $B/enc/boot_app0.bin 0x10000 $B/enc/firmware.bin"
