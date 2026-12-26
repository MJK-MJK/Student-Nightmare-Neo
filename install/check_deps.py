# -*- coding: utf-8 -*-
"""Verify a PE executable imports only Windows built-in DLLs.

Used by build.bat to guarantee the installer / uninstaller never depend on
MinGW or other third-party runtime DLLs (libgcc_s_seh-1.dll,
libstdc++-6.dll, libwinpthread-1.dll, etc.) on the end user's machine.
"""
import os
import struct
import sys

ALLOWED = {
    "advapi32.dll", "api-ms-win-core-", "api-ms-win-crt-", "api-ms-win-mm-",
    "api-ms-win-shcore-", "comctl32.dll", "comdlg32.dll", "dwmapi.dll",
    "ext-ms-win-", "gdi32.dll", "imm32.dll", "kernel32.dll", "msvcrt.dll",
    "ntdll.dll", "ole32.dll", "oleaut32.dll", "rpcrt4.dll", "shlwapi.dll",
    "shell32.dll", "uxtheme.dll", "user32.dll", "version.dll", "winhttp.dll",
    "ws2_32.dll",
}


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
                step, name_pos = 20, 3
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
    return any(low.startswith(p) for p in ALLOWED)


def check_payload(directory):
    """Ensure every non-Windows DLL imported by any payload PE is bundled too."""
    pes = []
    for root, _, files in os.walk(directory):
        for name in files:
            if name.lower().endswith((".exe", ".dll")):
                pes.append(os.path.join(root, name))
    present = {os.path.basename(p).lower() for p in pes}
    required = {"webview2loader.dll"}
    missing = sorted(required - present)
    bundled = set()
    here = os.path.dirname(os.path.abspath(__file__))
    rc_text = open(os.path.join(here, "installer.rc"), encoding="utf-8").read()
    cpp_text = open(os.path.join(here, "installer.cpp"), encoding="utf-8").read()
    for path in pes:
        name = os.path.basename(path)
        if name.lower().endswith(".dll"):
            if name not in rc_text:
                missing.append("installer.rc missing RCDATA for %s" % name)
            if name not in cpp_text:
                missing.append("installer.cpp missing payload entry for %s" % name)
        for imp in set(pe_imports(path)):
            low = imp.lower()
            if is_windows_dll(low):
                continue
            if low in present:
                bundled.add(low)
            else:
                missing.append("%s -> %s" % (name, imp))
    print("Payload closure %s: %d PEs, bundled DLLs: %s" %
          (directory, len(pes), ", ".join(sorted(bundled)) or "none"))
    if missing:
        print("  MISSING DEPENDENCIES: %s" % ", ".join(sorted(set(missing))))
        return False
    print("  OK (all runtime DLL dependencies bundled)")
    return True


def main():
    ok = True
    for path in sys.argv[1:]:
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
