# -*- coding: utf-8 -*-
"""Build the LZX-compressed Electron payload from project sources.

No staging copy is written: all source files are streamed into an uncompressed
SNNP stream, which Windows' built-in makecab.exe compresses with LZX (window
21) into a single CAB embedded as RCDATA in the static installer. A JSON
manifest of (destination -> source) is written alongside for dependency-closure
verification by check_deps.py.

Uncompressed stream layout:
    uint32 fileCount
    repeated fileCount times:
        uint16 pathBytes (UTF-8)
        byte   path[pathBytes]   (relative path, '\\' separated)
        uint64 size
        uint32 crc32
    then raw contents of all files in the same order.

The installer extracts the CAB with Windows' built-in cabinet.dll (FDI/LZX),
then releases each file from the stream after verifying its CRC32.
"""
import json
import os
import struct
import subprocess
import sys
import time
import zlib

HERE = os.path.dirname(os.path.abspath(__file__))
ROOT = os.path.abspath(os.path.join(HERE, os.pardir))
STREAM = os.path.join(HERE, 'payload_stream.bin')
ARCHIVE = os.path.join(HERE, 'payload.cab')
MANIFEST = os.path.join(HERE, 'payload_manifest.json')

ROOT_FILES = [
    'Student-Nightmare-Neo.exe',
    'chrome_100_percent.pak',
    'chrome_200_percent.pak',
    'icudtl.dat',
    'resources.pak',
    'snapshot_blob.bin',
    'v8_context_snapshot.bin',
    'vk_swiftshader_icd.json',
    'version',
    'LICENSES.chromium.html',
    'd3dcompiler_47.dll',
    'dxcompiler.dll',
    'electron_wer.dll',
    'ffmpeg.dll',
    'vk_swiftshader.dll',
    'vulkan-1.dll',
    'README.md',
    'LICENSE.txt',
    'resources/app.ico',
]

# source (relative to ROOT, except 'payload/*' relative to HERE) -> install destination
MAPPED_FILES = {
    'resources/default_app.asar': 'resources/default_app.asar',
    'electron/main.js': 'resources/app/main.js',
    'electron/preload.js': 'resources/app/preload.js',
    'electron/package.json': 'resources/app/package.json',
    'electron/engine/snn-engine.exe': 'resources/app/engine/snn-engine.exe',
    'ui/index.html': 'resources/app/ui/index.html',
    'ui/style.css': 'resources/app/ui/style.css',
    'ui/app.js': 'resources/app/ui/app.js',
    'ui/icons.js': 'resources/app/ui/icons.js',
    'resources/app.ico': 'resources/app/resources/app.ico',
    'resources/Help.md': 'resources/app/resources/Help.md',
    'resources/HomeWork.docx': 'resources/app/resources/HomeWork.docx',
    'resources/HomeWork.txt': 'resources/app/resources/HomeWork.txt',
    'resources/Thanks.mp4': 'resources/app/resources/Thanks.mp4',
    'payload/uninstall.exe': 'uninstall.exe',
}


def collect_entries():
    entries = []  # (install_rel, source_abs)

    def add(src_rel, dst_rel):
        src = os.path.join(HERE if src_rel.startswith('payload/') else ROOT,
                           *src_rel.split('/'))
        if not os.path.isfile(src):
            raise FileNotFoundError(src)
        entries.append((dst_rel.replace('/', '\\'), src))

    for name in ROOT_FILES:
        add(name, name)
    for name in sorted(os.listdir(os.path.join(ROOT, 'locales'))):
        if os.path.isfile(os.path.join(ROOT, 'locales', name)):
            add('locales/' + name, 'locales/' + name)
    for src_rel, dst_rel in MAPPED_FILES.items():
        add(src_rel, dst_rel)
    return entries


def main():
    t0 = time.time()
    entries = collect_entries()

    # Pass 1: manifest with size + crc32 (streaming, low memory)
    manifest = bytearray()
    manifest += struct.pack('<I', len(entries))
    meta = []
    for rel, src in entries:
        crc = 0
        size = 0
        with open(src, 'rb') as f:
            while True:
                buf = f.read(1024 * 1024)
                if not buf:
                    break
                crc = zlib.crc32(buf, crc)
                size += len(buf)
        meta.append((rel, src, size, crc & 0xFFFFFFFF))
        name_bytes = rel.encode('utf-8')
        manifest += struct.pack('<H', len(name_bytes)) + name_bytes
        manifest += struct.pack('<QI', size, crc & 0xFFFFFFFF)
    stream_size = len(manifest) + sum(m[2] for m in meta)
    print('Payload: %d files, %d bytes (%.1f MiB)' %
          (len(entries), stream_size, stream_size / 1048576), flush=True)

    # Pass 2: write uncompressed stream
    with open(STREAM, 'wb') as out:
        out.write(manifest)
        for _, src, _, _ in meta:
            with open(src, 'rb') as f:
                while True:
                    buf = f.read(1024 * 1024)
                    if not buf:
                        break
                    out.write(buf)
    assert os.path.getsize(STREAM) == stream_size
    del manifest, meta

    # Pass 3: LZX CAB via built-in Windows makecab.exe (no third-party libs)
    cmd = [
        'makecab.exe',
        '/D', 'CompressionType=LZX',
        '/D', 'CompressionMemory=21',
        '/D', 'MaxCabinetSize=0',
        '/D', 'MaxDiskSize=0',
        '/D', 'CabinetFileCountThreshold=0',
        '/D', 'FolderFileCountThreshold=0',
        '/D', 'FolderSizeThreshold=0',
        '/L', HERE, STREAM, 'payload.cab',
    ]
    subprocess.run(cmd, check=True, stdout=subprocess.DEVNULL)
    if not os.path.isfile(ARCHIVE):
        raise RuntimeError('makecab did not produce %s' % ARCHIVE)
    os.remove(STREAM)

    with open(MANIFEST, 'w', encoding='utf-8') as f:
        json.dump([{'dst': rel, 'src': os.path.relpath(src, ROOT).replace('\\', '/')}
                   for rel, src in entries], f, ensure_ascii=False, indent=0)
    print('Archive %s: %d bytes (%.1f MiB, %.1f%% of stream) in %.1fs' %
          (ARCHIVE, os.path.getsize(ARCHIVE), os.path.getsize(ARCHIVE) / 1048576,
           100.0 * os.path.getsize(ARCHIVE) / stream_size, time.time() - t0), flush=True)
    return 0


if __name__ == '__main__':
    sys.exit(main())
