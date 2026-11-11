#!/usr/bin/env python3
"""
Create the repaired OutRun sound sample ROM, opr-10188.71f, from opr-10188.71.

OutRun shipped with a faulty sample ROM: opr-10188.71 has data bit 5 stuck high
(xx1xxxxx) over most of its contents, which distorts percussion samples (wood
blocks, cymbal crashes) in every track except Last Wave. See:
  https://reassembler.blogspot.com/2013/01/outrun-original-game-shipped-with.html

The repair is the bsdiff patch "patch-opr-10188.71" from Chris White's OutRun
Enhanced Edition package (Copyright (c) 2011 - 2020 Chris White, Darren Finck &
Adrian Smethurst; free for non-commercial use). The correct sample data can't be
derived from the faulty ROM, so the patch is needed. This script downloads the
package from the author's link (or uses a copy you give it), checks the patch's
SHA-256, applies it, and checks the result against the CRC32s CannonBall accepts.

Usage:
  python tools/fix-pcm-rom.py [--roms DIR] [--patch FILE] [--force]

  --roms DIR     Folder holding opr-10188.71 (default: roms/ in this repository)
  --patch FILE   Use this patch-opr-10188.71, or the Enhanced Edition .zip that
                 contains it, instead of downloading
  --force        Replace an existing opr-10188.71f

Then turn on the fixed samples in CannonBall: Settings > Sound > Fix Samples, or
<fix_samples>1</fix_samples> in config.xml.

Needs Python 3.6 or later, standard library only. Exit code: 0 = created (or
already present), 1 = failed, 2 = opr-10188.71 not found.
"""

import argparse
import bz2
import hashlib
import io
import os
import sys
import urllib.request
import zipfile
import zlib

ROM_IN = "opr-10188.71"
ROM_OUT = "opr-10188.71f"
ROM_IN_CRC = 0xBAD30AD9
ROM_SIZE = 0x8000
# CannonBall accepts either repaired ROM (src/main/roms.cpp). The current patch gives the second.
ROM_OUT_CRCS = (0x37598616, 0xC2DE09B2)

# OutRun Enhanced Edition 1.x package (no longer supported, but still published by the author on
# https://reassembler.blogspot.com/2011/08/outrun-enhanced-edition.html). The audio patch in it was
# corrected in March 2020.
PACKAGE_URL = "https://drive.google.com/uc?export=download&id=1cP7cabcQ3LpKCQm9eowvTCWRMEcSeYd1"
PATCH_IN_ZIP = "bspatch/outrun/patch-opr-10188.71"
PATCH_SHA256 = "44cd84308431d27eccf3e420122bfdafce57218e586efe5c4297ca030a8eef0a"


def fail(message, code=1):
    print("ERROR: " + message, file=sys.stderr)
    sys.exit(code)


def offtin(b):
    """bsdiff's 64-bit sign-magnitude little-endian integer."""
    value = int.from_bytes(b[:7] + bytes([b[7] & 0x7F]), "little")
    return -value if b[7] & 0x80 else value


def bspatch(old, patch):
    """Apply a BSDIFF40 patch (the format of bsdiff/bspatch 4.x)."""
    if patch[:8] != b"BSDIFF40":
        raise ValueError("not a BSDIFF40 patch")
    ctrl_len, diff_len, new_size = offtin(patch[8:16]), offtin(patch[16:24]), offtin(patch[24:32])
    if ctrl_len < 0 or diff_len < 0 or new_size < 0:
        raise ValueError("corrupt patch header")
    ctrl = bz2.decompress(patch[32:32 + ctrl_len])
    diff = bz2.decompress(patch[32 + ctrl_len:32 + ctrl_len + diff_len])
    extra = bz2.decompress(patch[32 + ctrl_len + diff_len:])

    new = bytearray(new_size)
    old_pos = new_pos = ctrl_pos = diff_pos = extra_pos = 0
    while new_pos < new_size:
        if ctrl_pos + 24 > len(ctrl):
            raise ValueError("corrupt patch (control data ends early)")
        add = offtin(ctrl[ctrl_pos:ctrl_pos + 8])
        copy = offtin(ctrl[ctrl_pos + 8:ctrl_pos + 16])
        seek = offtin(ctrl[ctrl_pos + 16:ctrl_pos + 24])
        ctrl_pos += 24
        if add < 0 or copy < 0 or new_pos + add + copy > new_size:
            raise ValueError("corrupt patch (bad control entry)")

        # Add the difference bytes to the old data
        for i in range(add):
            o = old_pos + i
            new[new_pos + i] = (diff[diff_pos + i] + (old[o] if 0 <= o < len(old) else 0)) & 0xFF
        diff_pos += add
        new_pos += add
        old_pos += add

        # Copy the extra (new) bytes
        new[new_pos:new_pos + copy] = extra[extra_pos:extra_pos + copy]
        extra_pos += copy
        new_pos += copy
        old_pos += seek
    return bytes(new)


def load_patch(source):
    """Return the patch bytes from a patch file, a package .zip, or the download."""
    if source:
        with open(source, "rb") as f:
            data = f.read()
        origin = source
    else:
        print("Downloading the OutRun Enhanced Edition package from the author's link...")
        request = urllib.request.Request(PACKAGE_URL, headers={"User-Agent": "cannonball-fix-pcm-rom"})
        try:
            with urllib.request.urlopen(request, timeout=60) as response:
                data = response.read()
        except Exception as e:
            fail("download failed: %s\nDownload the package yourself from\n"
                 "  https://reassembler.blogspot.com/2011/08/outrun-enhanced-edition.html\n"
                 "and run this again with --patch <the .zip>." % e)
        origin = PACKAGE_URL

    if data[:2] == b"PK":
        try:
            with zipfile.ZipFile(io.BytesIO(data)) as z:
                data = z.read(PATCH_IN_ZIP)
        except (zipfile.BadZipFile, KeyError):
            fail("%s doesn't contain %s" % (origin, PATCH_IN_ZIP))

    digest = hashlib.sha256(data).hexdigest()
    if digest != PATCH_SHA256:
        fail("the patch from %s isn't the expected one (SHA-256 %s, expected %s)"
             % (origin, digest, PATCH_SHA256))
    return data


def main():
    repo_root = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
    parser = argparse.ArgumentParser(description="Create opr-10188.71f (repaired OutRun sample ROM) from opr-10188.71.")
    parser.add_argument("--roms", default=os.path.join(repo_root, "roms"), help="folder holding opr-10188.71")
    parser.add_argument("--patch", help="patch-opr-10188.71, or the Enhanced Edition .zip containing it")
    parser.add_argument("--force", action="store_true", help="replace an existing opr-10188.71f")
    args = parser.parse_args()

    rom_in = os.path.join(args.roms, ROM_IN)
    rom_out = os.path.join(args.roms, ROM_OUT)

    if not os.path.isfile(rom_in):
        print("%s not found; nothing to do." % rom_in)
        sys.exit(2)

    if os.path.isfile(rom_out) and not args.force:
        with open(rom_out, "rb") as f:
            crc = zlib.crc32(f.read())
        if crc in ROM_OUT_CRCS:
            print("%s already exists and is valid (CRC32 %08x)." % (rom_out, crc))
            sys.exit(0)
        fail("%s exists but has CRC32 %08x, not a repaired ROM. Use --force to replace it." % (rom_out, crc))

    with open(rom_in, "rb") as f:
        old = f.read()
    crc = zlib.crc32(old)
    if len(old) != ROM_SIZE or crc != ROM_IN_CRC:
        fail("%s isn't the expected ROM (size %d, CRC32 %08x; expected %d, %08x)."
             % (rom_in, len(old), crc, ROM_SIZE, ROM_IN_CRC))

    try:
        new = bspatch(old, load_patch(args.patch))
    except ValueError as e:
        fail("patch failed: %s" % e)

    crc = zlib.crc32(new)
    if crc not in ROM_OUT_CRCS:
        fail("patched ROM has CRC32 %08x, expected one of %s; not written."
             % (crc, ", ".join("%08x" % c for c in ROM_OUT_CRCS)))

    with open(rom_out, "wb") as f:
        f.write(new)
    print("Created %s (CRC32 %08x)." % (rom_out, crc))
    print("Turn it on in CannonBall: Settings > Sound > Fix Samples (or <fix_samples>1</fix_samples> in config.xml).")


if __name__ == "__main__":
    main()
