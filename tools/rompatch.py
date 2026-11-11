#!/usr/bin/env python3
"""
rompatch.py - apply an OutRun bsdiff patch to a ROM, with CRC32 checks.

Creates DEST by applying PATCH (a bsdiff "BSDIFF40" file) to SOURCE. Only the
known patches below are accepted, and only with the ROM each was made for: the
patch, the source ROM and the result are all checked by CRC32, so a wrong file
can't produce a broken ROM. DEST is only written once the result checks out.

The patches come from Chris White's OutRun Enhanced Edition package
(Copyright (c) 2011 - 2020 Chris White, Darren Finck & Adrian Smethurst; free for
non-commercial use), from the "bspatch/outrun" folder:
  https://reassembler.blogspot.com/2011/08/outrun-enhanced-edition.html

Needs Python 3.6 or later, standard library only. Also usable as a module:
bspatch(old_bytes, patch_bytes) returns the new bytes.
"""

import argparse
import bz2
import os
import sys
import zlib


class Patch:
    def __init__(self, name, crc, source, source_crc, output_crc, size, summary, details, example_dest):
        self.name = name                # patch file name
        self.crc = crc                  # CRC32 of the patch file
        self.source = source            # ROM it applies to (Out Run Rev B)
        self.source_crc = source_crc
        self.output_crc = output_crc
        self.size = size                # ROM size in bytes
        self.summary = summary
        self.details = details
        self.example_dest = example_dest


ENHANCED_PROGRAM = (
    "The four epr- patches together turn OutRun's Rev B main CPU program into the\n"
    "OutRun Enhanced Edition 2.0.3 program, for EPROMs on original arcade boards\n"
    "(IC133, IC118, IC132, IC117; 27C512) or for MAME. Install all four; they don't\n"
    "work individually. Enhancements: high score saving, freeplay mode with attract\n"
    "(press start to begin), music during the radio dial screen, dipswitch-selectable\n"
    "MPH / km/h, Last Wave in the sound test, initial entry improvements. Bug fixes:\n"
    "timing system (60 timer seconds = 60 real seconds, toggled in the dipswitch\n"
    "screen), spurious attract-mode sound, misplaced tile on the music select screen,\n"
    "mixed-up ROM IDs in the memory test, sprite zoom table and sprite x-wrapping.\n"
    "CannonBall doesn't use these ROMs (it runs its own C++ version of the game and\n"
    "needs the original Rev B program ROMs), so don't replace those in roms/."
)

PATCHES = [
    Patch("patch-opr-10188.71", 0xEA983434, "opr-10188.71", 0xBAD30AD9, 0xC2DE09B2, 0x8000,
          "Sound sample ROM: repairs the corrupt percussion samples",
          "The original sample ROM has data bit 5 stuck high (xx1xxxxx) over most of\n"
          "its contents, distorting the wood blocks and cymbal crashes in every track\n"
          "except Last Wave. The patch restores the correct sample data. CannonBall\n"
          "uses the result as opr-10188.71f: put it in roms/ and turn on\n"
          "Settings > Sound > Fix Samples. Also usable in the arcade (IC71).",
          "roms/opr-10188.71f"),
    Patch("patch-epr-10380b.133", 0x89019341, "epr-10380b.133", 0x1F6CADAD, 0xDB563A0F, 0x10000,
          "Enhanced Edition main CPU program, IC133 (part 1 of 4)",
          ENHANCED_PROGRAM, "enhanced/epr-10380b.133"),
    Patch("patch-epr-10382b.118", 0x56A49080, "epr-10382b.118", 0xC4C3FA1A, 0xCA324A4E, 0x10000,
          "Enhanced Edition main CPU program, IC118 (part 2 of 4)",
          ENHANCED_PROGRAM, "enhanced/epr-10382b.118"),
    Patch("patch-epr-10381b.132", 0xB0258BFF, "epr-10381b.132", 0xBE8C412B, 0xD60BE71F, 0x10000,
          "Enhanced Edition main CPU program, IC132 (part 3 of 4)",
          ENHANCED_PROGRAM, "enhanced/epr-10381b.132"),
    Patch("patch-epr-10383b.117", 0x89D353C5, "epr-10383b.117", 0x10A2014A, 0xCC1F2F75, 0x10000,
          "Enhanced Edition main CPU program, IC117 (part 4 of 4)",
          ENHANCED_PROGRAM, "enhanced/epr-10383b.117"),
]


# ------------------------------------------------------------------------------------------------
# bspatch
# ------------------------------------------------------------------------------------------------
def _offtin(b):
    """bsdiff's 64-bit sign-magnitude little-endian integer."""
    value = int.from_bytes(b[:7] + bytes([b[7] & 0x7F]), "little")
    return -value if b[7] & 0x80 else value


def bspatch(old, patch):
    """Apply a BSDIFF40 patch (the format of bsdiff/bspatch 4.x). Raises ValueError if corrupt."""
    if len(patch) < 32 or patch[:8] != b"BSDIFF40":
        raise ValueError("not a BSDIFF40 patch")
    ctrl_len, diff_len, new_size = _offtin(patch[8:16]), _offtin(patch[16:24]), _offtin(patch[24:32])
    if ctrl_len < 0 or diff_len < 0 or new_size < 0:
        raise ValueError("corrupt patch header")
    try:
        ctrl = bz2.decompress(patch[32:32 + ctrl_len])
        diff = bz2.decompress(patch[32 + ctrl_len:32 + ctrl_len + diff_len])
        extra = bz2.decompress(patch[32 + ctrl_len + diff_len:])
    except (OSError, EOFError) as e:
        raise ValueError("corrupt patch data (%s)" % e)

    new = bytearray(new_size)
    old_pos = new_pos = ctrl_pos = diff_pos = extra_pos = 0
    while new_pos < new_size:
        if ctrl_pos + 24 > len(ctrl):
            raise ValueError("corrupt patch (control data ends early)")
        add = _offtin(ctrl[ctrl_pos:ctrl_pos + 8])
        copy = _offtin(ctrl[ctrl_pos + 8:ctrl_pos + 16])
        seek = _offtin(ctrl[ctrl_pos + 16:ctrl_pos + 24])
        ctrl_pos += 24
        if add < 0 or copy < 0 or new_pos + add + copy > new_size \
                or diff_pos + add > len(diff) or extra_pos + copy > len(extra):
            raise ValueError("corrupt patch (bad control entry)")

        # Add the difference bytes to the old data, then copy the extra (new) bytes
        for i in range(add):
            o = old_pos + i
            new[new_pos + i] = (diff[diff_pos + i] + (old[o] if 0 <= o < len(old) else 0)) & 0xFF
        diff_pos += add
        new_pos += add
        old_pos += add
        new[new_pos:new_pos + copy] = extra[extra_pos:extra_pos + copy]
        extra_pos += copy
        new_pos += copy
        old_pos += seek
    return bytes(new)


# ------------------------------------------------------------------------------------------------
# Command line
# ------------------------------------------------------------------------------------------------
def help_epilog():
    lines = ["known patches (from the OutRun Enhanced Edition package, bspatch/outrun):", ""]
    shown_program = False
    for p in PATCHES:
        lines.append("  %s" % p.name)
        lines.append("    %s" % p.summary)
        lines.append("    source %-15s CRC32 %08x   result CRC32 %08x" % (p.source, p.source_crc, p.output_crc))
        lines.append("    example: python tools/rompatch.py roms/%s patches/%s %s"
                     % (p.source, p.name, p.example_dest))
        if p.details != ENHANCED_PROGRAM or not shown_program:
            if p.details == ENHANCED_PROGRAM:
                shown_program = True
            lines.append("")
            lines.extend("    " + l for l in p.details.splitlines())
        lines.append("")
    lines.append("exit status: 0 = DEST created, 1 = failed (nothing written), 2 = bad arguments")
    return "\n".join(lines)


def crc32_of(data):
    return zlib.crc32(data) & 0xFFFFFFFF


def fail(message):
    print("ERROR: " + message, file=sys.stderr)
    sys.exit(1)


def main():
    parser = argparse.ArgumentParser(
        prog="rompatch.py",
        description="Create DEST by applying a known OutRun bsdiff PATCH to SOURCE. "
                    "The patch, SOURCE and the result are checked by CRC32; nothing is "
                    "written unless all three match.",
        epilog=help_epilog(),
        formatter_class=argparse.RawDescriptionHelpFormatter)
    parser.add_argument("source", metavar="SOURCE", help="original ROM, e.g. roms/opr-10188.71")
    parser.add_argument("patch", metavar="PATCH", help="bsdiff patch file, e.g. patches/patch-opr-10188.71")
    parser.add_argument("dest", metavar="DEST", help="ROM file to create, e.g. roms/opr-10188.71f")
    parser.add_argument("--force", action="store_true", help="replace DEST if it already exists")
    args = parser.parse_args()

    for path, what in ((args.source, "SOURCE"), (args.patch, "PATCH")):
        if not os.path.isfile(path):
            fail("%s not found: %s" % (what, path))
    if os.path.abspath(args.dest) in (os.path.abspath(args.source), os.path.abspath(args.patch)):
        fail("DEST must be a new file, not SOURCE or PATCH")
    if os.path.exists(args.dest) and not args.force:
        fail("%s already exists (use --force to replace it)" % args.dest)

    with open(args.patch, "rb") as f:
        patch_data = f.read()
    with open(args.source, "rb") as f:
        source_data = f.read()
    patch_crc = crc32_of(patch_data)
    source_crc = crc32_of(source_data)

    # Identify the patch by its CRC32
    known = [p for p in PATCHES if p.crc == patch_crc]
    if not known:
        fail("%s (CRC32 %08x) isn't a known patch. Run with --help for the list."
             % (args.patch, patch_crc))
    p = known[0]
    print("Patch:  %s - %s" % (p.name, p.summary))

    # Check the source is the ROM this patch was made for
    if source_crc != p.source_crc or len(source_data) != p.size:
        hint = ""
        matching = [q for q in PATCHES if q.source_crc == source_crc]
        if matching:
            hint = "\n%s is %s, which goes with %s." % (args.source, matching[0].source, matching[0].name)
        fail("%s has CRC32 %08x (%d bytes), but %s needs %s with CRC32 %08x (%d bytes).%s"
             % (args.source, source_crc, len(source_data), p.name, p.source, p.source_crc, p.size, hint))
    print("Source: %s (CRC32 %08x) OK" % (args.source, source_crc))

    try:
        result = bspatch(source_data, patch_data)
    except ValueError as e:
        fail("patching failed: %s" % e)

    result_crc = crc32_of(result)
    if result_crc != p.output_crc or len(result) != p.size:
        fail("the result has CRC32 %08x, expected %08x; nothing written" % (result_crc, p.output_crc))

    dest_dir = os.path.dirname(os.path.abspath(args.dest))
    os.makedirs(dest_dir, exist_ok=True)
    with open(args.dest, "wb") as f:
        f.write(result)
    print("Result: %s (CRC32 %08x) written" % (args.dest, result_crc))


if __name__ == "__main__":
    main()
