#!/usr/bin/env python3
"""lfm.py - list or extract files from Gangland's .lfm archives (format: docs/formats.md, "LFM archive").

    python tools/lfm.py list    <Data/archive.lfm> [pattern]
    python tools/lfm.py extract <Data/archive.lfm> <out folder> [pattern]

pattern is a glob over the file names (e.g. 'data/characters/*hero*'). A developer tool, not shipped: extract to a
folder outside the repository - the game's files never go into it.
"""
import fnmatch
import os
import struct
import sys

M = 0xFFFFFFFF


def xor(seed, buf):
    mul = (seed * 0x10001 + 0x4D3B1949) & M
    st = (seed * 0x1001 + 0x90F4CB27) & M
    add = ((seed << 8) ^ seed ^ 0xE08ADA15) & M
    out = bytearray(buf)
    whole = len(out) - len(out) % 4
    for i in range(0, whole, 4):
        out[i] ^= (st >> 4) & 0xFF
        out[i + 1] ^= (st >> 10) & 0xFF
        out[i + 2] ^= (st >> 16) & 0xFF
        out[i + 3] ^= (st >> 22) & 0xFF
        st = (st * mul + add) & M
    for i in range(whole, len(out)):
        out[i] ^= st & 0xFF
    return bytes(out)


def read_directory(data):
    data_start, flags = struct.unpack_from('>IB', data, 0)
    directory = data[5:data_start]
    if flags & 4:
        # the keystream runs over dataStart-1 bytes from offset 5 (matters only for the last 1-3 bytes)
        directory = xor(data_start + 0xE6C2CF, data[5:data_start - 1 + 5])[:data_start - 5]
    count = struct.unpack_from('>H', directory, 0)[0]
    pos, offset, entries = 2, data_start, []
    for _ in range(count):
        end = directory.index(b'\0', pos)
        name = directory[pos:end].decode('latin-1')
        size = struct.unpack_from('>I', directory, end + 1)[0]
        pos = end + 5
        encrypted = False
        if flags & 2:
            encrypted = bool(directory[pos] & 1)
            pos += 1
        entries.append((name, offset, size, encrypted))
        offset += size
    return entries


def file_bytes(data, offset, size, encrypted):
    raw = data[offset:offset + size]
    return xor((offset + 7 * size) & M, raw) if encrypted else raw


def main():
    if len(sys.argv) < 3 or sys.argv[1] not in ('list', 'extract'):
        sys.exit(__doc__)
    data = open(sys.argv[2], 'rb').read()
    entries = read_directory(data)
    if sys.argv[1] == 'list':
        pattern = sys.argv[3] if len(sys.argv) > 3 else '*'
        for name, _, size, enc in entries:
            if fnmatch.fnmatch(name.lower(), pattern.lower()):
                print(f'{size:10d} {"E" if enc else " "} {name}')
        return
    out = sys.argv[3]
    pattern = sys.argv[4] if len(sys.argv) > 4 else '*'
    n = 0
    for name, offset, size, enc in entries:
        if not fnmatch.fnmatch(name.lower(), pattern.lower()):
            continue
        path = os.path.join(out, *name.replace('\\', '/').split('/'))
        os.makedirs(os.path.dirname(path), exist_ok=True)
        with open(path, 'wb') as f:
            f.write(file_bytes(data, offset, size, enc))
        n += 1
    print(f'{n} files to {out}')


if __name__ == '__main__':
    main()
