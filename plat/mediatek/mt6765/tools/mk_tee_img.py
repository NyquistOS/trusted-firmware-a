#!/usr/bin/env python3
#
# Copyright (c) 2026, Iscle. All rights reserved.
#
# SPDX-License-Identifier: BSD-3-Clause
#
"""Wrap bl31.bin into an image for the MT6765 "tee" partition.

The stock MediaTek preloader reads a 512-byte partition header from the
"tee" partition, loads the payload that follows it at 0x47d805c0 and enters
BL31 at 0x47d81000, i.e. 0xa40 bytes into the payload (room for a 0x240-byte
signature header and a 0x800-byte vector area in MediaTek's own images).
The payload built here is 0xa40 bytes of padding followed by bl31.bin.

The header uses the "default" load address (0xffffffff): an explicit
address inside the BL31 window makes the preloader assert.
"""

import argparse
import struct
import sys

PART_MAGIC = 0x58881688
PART_EXT_MAGIC = 0x58891689
PART_HDR_SIZE = 0x200
PART_HDR_VERSION = 1
PART_ALIGN = 0x10
DEFAULT_MADDR = 0xFFFFFFFF

PAYLOAD_BASE = 0x47D805C0
BL31_BASE = 0x47D81000
BL31_WINDOW_END = 0x47DD0000

BLOCK_SIZE = 512


def part_header(name, dsize, maddr):
    """Build a MediaTek part_hdr_t (unused bytes are 0xff, as in MTK's)."""
    hdr = struct.pack(
        "<II32sII8I",
        PART_MAGIC,
        dsize,
        name.encode("ascii"),
        maddr,
        0,  # mode: absolute address
        PART_EXT_MAGIC,
        PART_HDR_SIZE,
        PART_HDR_VERSION,
        0,  # img_type
        0,  # img_list_end
        PART_ALIGN,
        0,  # dsize_extend
        0,  # maddr_extend
    )
    return hdr + b"\xff" * (PART_HDR_SIZE - len(hdr))


def main():
    parser = argparse.ArgumentParser(description=__doc__.splitlines()[0])
    parser.add_argument("bl31", help="bl31.bin built for PLAT=mt6765")
    parser.add_argument("output", help="tee partition image to write")
    args = parser.parse_args()

    with open(args.bl31, "rb") as f:
        bl31 = f.read()

    payload = bytes(BL31_BASE - PAYLOAD_BASE) + bl31
    payload += bytes(-len(payload) % BLOCK_SIZE)

    if PAYLOAD_BASE + len(payload) > BL31_WINDOW_END:
        sys.exit(
            "error: payload (0x%x bytes) does not fit below 0x%x"
            % (len(payload), BL31_WINDOW_END)
        )

    with open(args.output, "wb") as f:
        f.write(part_header("atf", len(payload), DEFAULT_MADDR))
        f.write(payload)

    print(
        "%s: BL31 %d bytes, payload 0x%x bytes, image %d bytes"
        % (args.output, len(bl31), len(payload), PART_HDR_SIZE + len(payload))
    )


if __name__ == "__main__":
    main()
