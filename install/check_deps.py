# -*- coding: utf-8 -*-
"""Verify static linking and complete runtime DLL dependency closure.

- For standalone PE files (installer.exe, uninstaller.exe, snn-engine.exe):
  imports (including delay imports) must be Windows built-in DLLs only.
- For the staged Electron payload directory: every non-Windows DLL imported by
  any bundled exe/dll must also be present in the payload, and the required
  Electron runtime / app files must all exist.
"""
import json
import os
import struct
import sys

ALLOWED_PREFIX = (
    "api-ms-win-", "ext-ms-win-",
)
SYSTEM32 = r"C:\Windows\System32"

REQUIRED_PAYLOAD_FILES = (
    "student-nightmare-neo.exe",
    "ffmpeg.dll", "d3dcompiler_47.dll", "dxcompiler.dll",
    "electron_wer.dll", "vk_swiftshader.dll", "vulkan-1.dll",
    "chrome_100_percent.pak", "chrome_200_percent.pak",
    "icudtl.dat", "resources.pak", "snapshot_blob.bin",
    "v8_context_snapshot.bin", "vk_swiftshader_icd.json",
    "version", "LICENSES.chromium.html",
    "locales/en-US.pak", "locales/zh-CN.pak",
    "resources/default_app.asar", "resources/app.ico",
    "resources/app/main.js", "resources/app/preload.js",
    "resources/app/package.json", "resources/app/engine/snn-engine.exe",
    "resources/app/ui/index.html", "resources/app/ui/style.css",
    "resources/app/ui/app.js", "resources/app/ui/icons.js",
    "resources/app/resources/app.ico", "resources/app/resources/Help.md",
    "resources/app/resources/HomeWork.docx",
    "resources/app/resources/HomeWork.txt",
    "resources/app/resources/Thanks.mp4",
    "uninstall.exe", "README.md", "LICENSE.txt",
)

STATIC_OWN_BINARIES = (
    "uninstall.exe",
    "resources/app/engine/snn-engine.exe",
)


def pe_imports(path):
    data = open(path, "rb").read()
    if data[:2] != b"MZ":
        raise ValueError("not a PE file: %s" % path)
    pe = struct.unpack_from("<I", data, 0x3C)[0]
    if data[pe:pe + 4] != b"PE\0\0":
        raise ValueError("bad PE signature: %s" % path)
    nsections = struct.unpack_from("<H", data, pe + 6)[0]
    opt_size = struct.unpack_from("<H", data, pe + 20)[0]
    opt = pe + 24
    magic = struct.unpack_from("<H", data, opt)[0]
    datadir = opt + (112 if magic == 0x20B else 96)
    image_base = struct.unpack_from("<Q" if magic == 0x20B else "<I", data, opt + 24)[0]
    sections = []
    for i in range(nsections):
        o = opt + opt_size + i * 40
        vsize, vaddr, rsize, rptr = struct.unpack_from("<IIII", data, o + 8)
        sections.append((vaddr, max(vsize, rsize), rptr))

    def rva_to_offset(rva):
        for vaddr, span, rptr in sections:
            if vaddr <= rva < vaddr + span:
                off = rptr + (rva - vaddr)
                if off < len(data):
                    return off
        return None

    names = []
    for dir_index in (1, 13):  # Import Directory, Delay Import Directory
        rva = struct.unpack_from("<I", data, datadir + dir_index * 8)[0]
        if not rva:
            continue
        off = rva_to_offset(rva)
        if off is None:
            continue
        while True:
            if dir_index == 1:
                oft, ts, fc, name_rva, ft = struct.unpack_from("<IIIII", data, off)
                step = 20
            else:
                desc = struct.unpack_from("<8I", data, off)
                attrs, name_rva = desc[0], desc[1]
                oft = desc[4]
                step = 32
                if not any(desc):  # zero-filled terminator descriptor
                    break
                if not (attrs & 1):
                    if name_rva < image_base:
                        off += step
                        continue
                    name_rva -= image_base  # VA-based DLL name
            if not oft and not name_rva:
                break
            no = rva_to_offset(name_rva)
            if no is None:
                off += step
                continue
            end = data.index(b"\0", no)
            names.append(data[no:end].decode("ascii", "replace"))
            off += step
    return names


def is_windows_dll(name):
    low = name.lower()
    if low.startswith(ALLOWED_PREFIX):
        return True
    return os.path.isfile(os.path.join(SYSTEM32, name))


def check_payload(directory):
    """Ensure every runtime dependency and required Electron file is bundled."""
    files = []
    for root, _, names in os.walk(directory):
        for name in names:
            full = os.path.join(root, name)
            rel = os.path.relpath(full, directory).replace("\\", "/")
            files.append((rel, full))
    present = {os.path.basename(full).lower() for _, full in files}
    rel_set = {rel.lower() for rel, _ in files}
    pes = [(rel, full) for rel, full in files
           if full.lower().endswith((".exe", ".dll"))]

    problems = []
    for req in REQUIRED_PAYLOAD_FILES:
        if req.lower() not in rel_set:
            problems.append("missing required file: %s" % req)

    bundled = set()
    for rel, full in pes:
        name = os.path.basename(full)
        imports = sorted(set(n for n in pe_imports(full) if n))
        non_win = [n for n in imports if not is_windows_dll(n)]
        for imp in non_win:
            if imp.lower() in present:
                bundled.add(imp.lower())
            else:
                problems.append("%s imports %s (not bundled)" % (rel, imp))
        if rel.lower() in STATIC_OWN_BINARIES and non_win:
            problems.append("%s is not statically linked: %s" %
                            (rel, ", ".join(non_win)))

    print("Payload closure %s: %d files, %d PEs, bundled third-party DLLs: %s" %
          (directory, len(files), len(pes), ", ".join(sorted(bundled)) or "none"))
    if problems:
        print("  PROBLEMS:")
        for p in sorted(set(problems)):
            print("    - %s" % p)
        return False
    print("  OK (all runtime files present; own binaries static-linked)")
    return True


def check_manifest(manifest_path):
    """Check payload closure from make_payload.py's JSON manifest (no staging copy)."""
    here = os.path.dirname(os.path.abspath(__file__))
    root = os.path.abspath(os.path.join(here, os.pardir))
    entries = json.load(open(manifest_path, encoding="utf-8"))
    present = {os.path.basename(e["dst"]).lower() for e in entries}
    rel_set = {e["dst"].replace("\\", "/").lower() for e in entries}
    problems = []
    for req in REQUIRED_PAYLOAD_FILES:
        if req.lower() not in rel_set:
            problems.append("missing required file: %s" % req)
    bundled = set()
    pe_count = 0
    for e in entries:
        dst = e["dst"].replace("\\", "/")
        if not dst.lower().endswith((".exe", ".dll")):
            continue
        pe_count += 1
        src = os.path.join(here if e["src"].startswith("payload/") else root,
                           *e["src"].split("/"))
        imports = sorted(set(n for n in pe_imports(src) if n))
        non_win = [n for n in imports if not is_windows_dll(n)]
        for imp in non_win:
            if imp.lower() in present:
                bundled.add(imp.lower())
            else:
                problems.append("%s imports %s (not bundled)" % (dst, imp))
        if dst.lower() in STATIC_OWN_BINARIES and non_win:
            problems.append("%s is not statically linked: %s" % (dst, ", ".join(non_win)))
    print("Payload closure %s: %d files, %d PEs, bundled third-party DLLs: %s" %
          (manifest_path, len(entries), pe_count, ", ".join(sorted(bundled)) or "none"))
    if problems:
        print("  PROBLEMS:")
        for p in sorted(set(problems)):
            print("    - %s" % p)
        return False
    print("  OK (all runtime files present; own binaries static-linked)")
    return True


def main():
    ok = True
    args = list(sys.argv[1:])
    while "--manifest" in args:
        i = args.index("--manifest")
        manifest = args[i + 1]
        del args[i:i + 2]
        if not check_manifest(manifest):
            ok = False
    for path in args:
        if os.path.isdir(path):
            if not check_payload(path):
                ok = False
            continue
        imports = pe_imports(path)
        bad = [n for n in imports if n and not is_windows_dll(n)]
        print("DLL check %s: %d imports" % (path, len(imports)))
        if bad:
            print("  FORBIDDEN DEPENDENCIES: %s" % ", ".join(bad))
            ok = False
        else:
            print("  OK (Windows built-in DLLs only)")
    return 0 if ok else 1


if __name__ == "__main__":
    sys.exit(main())
