# How to check that a Sigly download is the real thing

Short version: Sigly's code is public. Anyone can build it, and the result is the
**same file, byte for byte**, as the one we publish. If the fingerprints match, the file on
your board really comes from the public code and nothing else was added.

## An everyday comparison

Think of a cake recipe that everyone can read. If two bakers follow it exactly, they get the
same cake. But imagine each baker also stamps the address of their own kitchen on the box.
Same cake, different boxes, so you can't tell by looking at the box.

Firmware used to work like that: the build tool wrote the name of the computer's folders
into the file ("/Users/anna/project/..." versus "/home/runner/..."). The program inside was
identical, but the file's fingerprint was different every time. We now tell the build tool
to print a neutral label instead (`scripts/reproducible.py`), and we pinned the Bluetooth
library to one exact version (it used to be "2.1.0 or newer", so a new release could change
the result without anyone touching our code). Now the box is always the same.

## What a fingerprint is

A fingerprint (SHA-256) is a long code made from a file's contents. Change one letter in
the file and the code changes completely. Every release lists them in `SHA256SUMS`.

## Level 1: check your download (2 minutes, no tools to install)

1. Download the files and `SHA256SUMS` from the Releases page of this repository.
2. In a terminal, in the folder with the files:
   - Mac: `shasum -a 256 -c SHA256SUMS --ignore-missing`
   - Linux: `sha256sum -c SHA256SUMS --ignore-missing`
3. Every line must say `OK`.

This proves your copy is the one we published. It does not yet prove the one we published
comes from the public code. That is level 2.

## Level 2: check that GitHub built it from the public code

```
gh attestation verify sigly-vX.Y.Z-cyd-firmware.bin --repo alexanxin/esp32-solana-signer
```

GitHub signs a statement "this file was built by this workflow from this commit". It needs
the free GitHub command line tool (`gh`).

## Level 3: build it yourself and compare

Releases are built by GitHub on **Linux (Ubuntu 24.04, 64-bit Intel/AMD)** with the exact
tool versions written in `platformio.ini` and `.github/workflows/build.yml`. To get the
**same bytes**, build the same way:

- Easiest: on GitHub, fork this repository, check out the release tag and run the "Build"
  workflow (Actions tab). Compare the fingerprints in its log with `SHA256SUMS`.
- Or on your own Ubuntu 24.04 (x86-64) computer, with Python and `pip install platformio==6.1.16`:

```
git clone https://github.com/alexanxin/esp32-solana-signer
cd esp32-solana-signer
git checkout vX.Y.Z          # the release you want to check
pio run -e cyd -e c3
cd .pio/build
sha256sum cyd/firmware.bin c3/firmware.bin cyd/bootloader.bin c3/bootloader.bin cyd/partitions.bin c3/partitions.bin
```

Compare with the lines in the release's `SHA256SUMS` (the names there carry the release
and board, for example `sigly-vX.Y.Z-cyd-firmware.bin`).

**Building on a Mac gives a working firmware, but not the same bytes.** The compiler and its
C++ library are shipped as separate builds for macOS and for Linux, and they pull in a
slightly different set of small library pieces. The program is the same; the file is not.
A Mac rebuilt twice, from any folder, gives the same file every time. Only Mac against
Linux differs.

## What this does and does not prove

- It proves: the file you flash is exactly what the public code produces. We check this on
  every change: the build runs twice from differently named folders and must give identical
  files, or the change is rejected (the "reproducible" job in `.github/workflows/build.yml`).
- It does not prove the code is free of bugs, or that the toolchain it is built with is
  trustworthy. Those need a security review.
- Releases published before this change (v0.6.0 and earlier) carried the old folder labels,
  so a rebuild of those will not match them. This starts with the first release after this change.
