# SPDX-License-Identifier: GPL-3.0-or-later
"""Unpack your own .nup package into the exefs and romfs folders the Xbox build and app expect.

    python unpack_nup.py game.nup C:\\dump\\game

Picks the same files the runtime runs from (runtime/src/loader/nup.cpp): the highest update, else the base game.
Needs `pip install zstandard` only when the package holds compressed files.
"""
import os
import struct
import sys

NONE = 0xFFFFFFFF
SUPPORTED = {"24b7f279": "3.0.0", "76a489f3": "2.0.1a"}   # first 4 bytes of the build ID in exefs/main


def die(msg):
    sys.exit("ERROR: " + msg)


def u32(b, o):
    return struct.unpack_from("<I", b, o)[0]


def u64(b, o):
    return struct.unpack_from("<Q", b, o)[0]


def read_toc(f, size):
    sb = f.read(0x80)
    if len(sb) != 0x80 or sb[:4] != b"NUP\x01":
        die("this is not a .nup package")
    off, length = u64(sb, 0x08), u64(sb, 0x10)
    if u64(sb, 0x40) != size or off > size or length > size - off or not 0x30 <= length <= 1 << 30:
        die("the package is damaged or incomplete (size mismatch)")
    if u32(sb, 0x4C):
        die("the package uses features this script does not know")
    f.seek(off)
    toc = f.read(length)
    if toc[:4] != b"TOC\x01":
        die("the table of contents is invalid")
    return toc


def list_files(toc):
    """-> ({'exefs': [...], 'romfs': [...]}, has_base, has_update); a file is (path, size, offset, stored, codec)."""
    npkg, ndirs, nfiles = u32(toc, 4), u64(toc, 8), u64(toc, 0x10)
    pool_at, pool_n = u64(toc, 0x18), u64(toc, 0x20)
    dir_at = 0x30 + 0x40 * npkg
    file_at = dir_at + 0x18 * ndirs
    child_at = file_at + 0x50 * nfiles
    if child_at > pool_at or pool_at + pool_n > len(toc):
        die("the table of contents is invalid")

    def name(rec):
        o, n = u32(toc, rec), u32(toc, rec + 4)
        s = toc[pool_at + o:pool_at + o + n].decode("utf-8")
        if o + n > pool_n or s in ("", ".", "..") or any(c in s for c in "/\\:\0"):
            die("the package holds an invalid name")
        return s

    def walk(d, prefix, depth, out):
        if depth > 64 or d >= ndirs:
            die("the folder tree is invalid")
        rec = dir_at + 0x18 * d
        first, count = u32(toc, rec + 8), u32(toc, rec + 12)
        if child_at + 4 * (first + count) > pool_at:
            die("a folder listing is out of bounds")
        for i in range(first, first + count):
            n = u32(toc, child_at + 4 * i)
            if n < ndirs:
                walk(n, prefix + name(dir_at + 0x18 * n) + "/", depth + 1, out)
                continue
            if n - ndirs >= nfiles:
                die("the package refers to a file that does not exist")
            fr = file_at + 0x50 * (n - ndirs)
            out.append((prefix + name(fr), u64(toc, fr + 8), u64(toc, fr + 0x10), u64(toc, fr + 0x18), toc[fr + 0x40]))

    best = {"exefs": (-1, NONE), "romfs": (-1, NONE)}
    has_base = has_update = False
    for i in range(npkg):
        r = 0x30 + 0x40 * i
        kind = toc[r + 0x18]
        if kind not in (0, 1):
            continue   # add-ons
        has_base |= kind == 0
        has_update |= kind == 1
        rank = 0 if kind == 0 else 1 + u32(toc, r + 0x14)
        for part, at in (("exefs", 0x0C), ("romfs", 0x10)):
            d = u32(toc, r + at)
            if d != NONE and rank > best[part][0]:
                best[part] = (rank, d)
    found = {}
    for part, (_, d) in best.items():
        if d == NONE:
            die(f"the package has no {part}")
        found[part] = []
        walk(d, "", 0, found[part])
    return found, has_base, has_update


def extract(f, size, entry, target):
    path, length, offset, stored, codec = entry
    packed = length > 0 and codec != 0
    extent = stored if packed else length
    if length and (offset > size or extent > size - offset):
        die(path + " points outside the package")
    os.makedirs(os.path.dirname(target), exist_ok=True)
    f.seek(offset)
    left, written = extent, 0
    dec = None
    if packed:
        try:
            import zstandard
        except ImportError:
            die("this package has compressed files: run  python -m pip install zstandard  and try again")
        dec = zstandard.ZstdDecompressor().decompressobj()
    with open(target, "wb") as out:
        while left:
            chunk = f.read(min(left, 1 << 20))
            if not chunk:
                die(path + " is cut short")
            left -= len(chunk)
            data = dec.decompress(chunk) if dec else chunk
            out.write(data)
            written += len(data)
    if written != length:
        die(f"{path} unpacked to {written} bytes, expected {length}")


def main():
    if len(sys.argv) != 3:
        die("usage: python unpack_nup.py <your .nup> <output folder>")
    source, dest = sys.argv[1], os.path.abspath(sys.argv[2])
    size = os.path.getsize(source)
    with open(source, "rb") as f:
        found, has_base, has_update = list_files(read_toc(f, size))
        print(f"base game: {'yes' if has_base else 'NO'}   update: {'yes' if has_update else 'no'}")
        main_entry = [e for e in found["exefs"] if e[0] == "main"]
        if not main_entry:
            die("the package has no exefs/main")
        for part, entries in found.items():
            if os.path.isdir(os.path.join(dest, part)):
                die(f"{os.path.join(dest, part)} already exists: delete it or choose another folder")
        total = sum(e[1] for part in found.values() for e in part)
        count = sum(len(v) for v in found.values())
        print(f"unpacking {count} files, {total / 1e9:.1f} GB")
        done = 0
        for part, entries in found.items():
            for e in entries:
                extract(f, size, e, os.path.join(dest, part, *e[0].split("/")))
                done += 1
                if done % 500 == 0:
                    print(f"  {done} of {count}")
    with open(os.path.join(dest, "exefs", "main"), "rb") as m:
        head = m.read(0x60)
    build = head[0x40:0x44].hex()
    if head[:4] != b"NSO0" or build not in SUPPORTED:
        die(f"unpacked, but exefs/main has build ID {build}: not a supported game version (3.0.0 is 24b7f279). Do not build.")
    print(f"game version {SUPPORTED[build]}")
    if not has_base:
        print("WARNING: no base game in this package; romfs may be incomplete")
    print("done: " + dest)


if __name__ == "__main__":
    main()
