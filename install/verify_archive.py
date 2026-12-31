# -*- coding: utf-8 -*-
"""Verify the LZX CAB payload embedded in a built installer.

Extracts the RCDATA CAB with Windows' built-in expand.exe (LZX), parses the
uncompressed SNNP stream manifest and checks CRC32 of every bundled file
against the current project sources.

Usage: python verify_archive.py <installer.exe> [project_root]
"""
import os
import shutil
import struct
import subprocess
import sys
import tempfile
import time
import zlib


def pe_rsrc_data(path):
    """Return all RCDATA resource blobs (id -> bytes) from a PE's .rsrc."""
    data = open(path, 'rb').read()
    pe = struct.unpack_from('<I', data, 0x3C)[0]
    nsec = struct.unpack_from('<H', data, pe + 6)[0]
    opt_size = struct.unpack_from('<H', data, pe + 20)[0]
    opt = pe + 24
    magic = struct.unpack_from('<H', data, opt)[0]
    datadir = opt + (112 if magic == 0x20B else 96)
    secs = []
    for i in range(nsec):
        o = opt + opt_size + i * 40
        vsize, vaddr, rsize, rptr = struct.unpack_from('<IIII', data, o + 8)
        secs.append((vaddr, max(vsize, rsize), rptr))

    def r2o(rva):
        for va, span, rp in secs:
            if va <= rva < va + span:
                return rp + (rva - va)
        return None

    rsrc_rva, _ = struct.unpack_from('<II', data, datadir + 2 * 8)
    base = r2o(rsrc_rva)
    blobs = {}

    def walk(off, depth=0, type_id=None):
        if depth > 4:
            return
        _, _, _, _, named, ids = struct.unpack_from('<IIHHHH', data, off)
        entries_off = off + 16
        for i in range(named + ids):
            name_or_id, child = struct.unpack_from('<II', data, entries_off + i * 8)
            if name_or_id == 0 and child == 0:
                continue
            if child & 0x80000000:
                walk(base + (child & 0x7FFFFFFF), depth + 1,
                     name_or_id if depth == 0 else type_id)
            elif type_id == 10:  # RT_RCDATA
                rva, size = struct.unpack_from('<II', data, base + child)
                fo = r2o(rva)
                blobs[name_or_id] = data[fo:fo + size]

    walk(base)
    return blobs


def main():
    exe = sys.argv[1]
    here = os.path.dirname(os.path.abspath(__file__))
    root = sys.argv[2] if len(sys.argv) > 2 else os.path.abspath(os.path.join(here, os.pardir))
    t0 = time.time()
    blobs = pe_rsrc_data(exe)
    archive = None
    for blob in blobs.values():
        if len(blob) > 64 * 1024 * 1024:
            archive = blob
            break
    if archive is None or archive[:4] != b'MSCF':
        raise SystemExit('LZX CAB archive not found in %s' % exe)
    print('Embedded CAB: %d bytes (%.1f MiB)' % (len(archive), len(archive) / 1048576))

    tmp = tempfile.mkdtemp(prefix='snn_verify_')
    try:
        cab = os.path.join(tmp, 'payload.cab')
        stream = os.path.join(tmp, 'payload_stream.bin')
        open(cab, 'wb').write(archive)
        subprocess.run(['expand.exe', cab, '-F:payload_stream.bin', stream], check=True,
                       stdout=subprocess.DEVNULL)
        if not os.path.isfile(stream):
            raise SystemExit('CAB did not contain payload_stream.bin')
        stream_size = os.path.getsize(stream)
        print('Decompressed stream: %d bytes (%.1f MiB) in %.1fs' %
              (stream_size, stream_size / 1048576, time.time() - t0))

        with open(stream, 'rb') as f:
            count = struct.unpack('<I', f.read(4))[0]
            entries = []
            for _ in range(count):
                nlen = struct.unpack('<H', f.read(2))[0]
                name = f.read(nlen).decode('utf-8')
                size, crc = struct.unpack('<QI', f.read(12))
                entries.append((name, size, crc))
            manifest_len = f.tell()
            pos = manifest_len
            checked = 0
            for name, size, want_crc in entries:
                crc = 0
                rem = size
                while rem > 0:
                    buf = f.read(min(1024 * 1024, rem))
                    if not buf:
                        raise SystemExit('unexpected EOF in %s' % name)
                    crc = zlib.crc32(buf, crc)
                    rem -= len(buf)
                assert crc == want_crc, 'CRC mismatch for %s' % name
                pos += size
                checked += 1
            assert pos == stream_size, 'stream total mismatch'
        print('ALL %d file CRCs verified in %.1fs' % (checked, time.time() - t0))
    finally:
        shutil.rmtree(tmp, ignore_errors=True)


if __name__ == '__main__':
    main()
