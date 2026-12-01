#!/usr/bin/env python3
# SPDX-License-Identifier: GPL-3.0-or-later
# Copyright (C) 2026 Themezer-3DS contributors
"""Checks the title version a CIA carries, in its TMD and its ticket, against the version it should have.
    python3 tools/cia_version.py <file.cia> <major> <minor> <micro>
The HOME Menu's AM refuses to install a CIA whose title version is lower than the installed one (D8E08027), so a
CIA with a wrong version breaks the in-app update for everyone. Exits 1 when either version differs.
"""

import struct
import sys

# signature type -> size of the signature and its padding, before the signed header (3dbrew "Title metadata")
SIGNATURE_SIZES = {
    0x10000: 0x200 + 0x3C,  # RSA-4096 SHA-1
    0x10001: 0x100 + 0x3C,  # RSA-2048 SHA-1
    0x10002: 0x3C + 0x40,  # ECDSA SHA-1
    0x10003: 0x200 + 0x3C,  # RSA-4096 SHA-256
    0x10004: 0x100 + 0x3C,  # RSA-2048 SHA-256
    0x10005: 0x3C + 0x40,  # ECDSA SHA-256
}


def align(value):
    return (value + 63) // 64 * 64


def signed_header(data, offset):
    signature_type = struct.unpack_from(">I", data, offset)[0]
    if signature_type not in SIGNATURE_SIZES:
        sys.exit(f"unknown signature type {signature_type:#x} at {offset:#x}")
    return offset + 4 + SIGNATURE_SIZES[signature_type]


def versions(path):
    with open(path, "rb") as file:
        data = file.read()
    header_size, _, _, chain_size, ticket_size, tmd_size = struct.unpack_from("<IHHIII", data, 0)
    ticket = align(header_size) + align(chain_size)
    tmd = ticket + align(ticket_size)
    if tmd + tmd_size > len(data):
        sys.exit(f"{path} isn't a whole CIA")
    # the ticket's title version is at 0xA6 of its header, the TMD's at 0x9C of its header, both big-endian
    ticket_version = struct.unpack_from(">H", data, signed_header(data, ticket) + 0xA6)[0]
    tmd_version = struct.unpack_from(">H", data, signed_header(data, tmd) + 0x9C)[0]
    return tmd_version, ticket_version


def main():
    if len(sys.argv) != 5:
        sys.exit(__doc__)
    major, minor, micro = (int(value) for value in sys.argv[2:5])
    expected = major << 10 | minor << 4 | micro
    tmd_version, ticket_version = versions(sys.argv[1])
    if tmd_version != expected or ticket_version != expected:
        sys.exit(
            f"{sys.argv[1]}: title version {tmd_version} (TMD), {ticket_version} (ticket); "
            f"{major}.{minor}.{micro} is {expected}"
        )
    print(f"title version {expected} ({major}.{minor}.{micro})")


if __name__ == "__main__":
    main()
