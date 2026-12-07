#!/bin/bash
# Builds a release zip (no installer):
#
#   release/make_release.sh [output-dir] [windows|macos|linux]      (defaults: release/dist, windows)
#
#   windows  "Deep Field <version> - Windows VST3.zip"      build first with: make win
#              DeepField.vst3/Contents/x86_64-win/DeepField.vst3
#   macos    "Deep Field <version> - macOS.zip"             build first, on a Mac: make macos-universal-10.15
#              DeepField.vst3, DeepField.component (Audio Unit), DeepField.clap
#   linux    "Deep Field <version> - Linux.zip"             build first, on Linux: make
#              DeepField.vst3, DeepField.clap, DeepField.lv2
#
# Every zip holds one folder, "Deep Field <version>", with the plugins from bin/ and README.txt, LICENSE.txt and
# THIRD-PARTY-NOTICES.txt from release/ (Windows line endings in the Windows zip). DEEPFIELD_BIN_DIR=<dir> takes the
# plugins from another folder than bin/.
#
# README.txt and THIRD-PARTY-NOTICES.txt are templates: lines between "@if <platforms>" and "@endif" go only into
# the zips of the platforms named (windows, mac, linux); blocks can nest. The version comes from d_version() in
# DeepFieldPlugin.hpp, and README.txt must name the same version.
set -euo pipefail
here=$(cd "$(dirname "$0")/.." && pwd)
out=${1:-$here/release/dist}
platform=${2:-windows}
ver=$(sed -n 's/.*d_version(\([0-9]*\), \([0-9]*\), \([0-9]*\)).*/\1.\2.\3/p' "$here/DeepFieldPlugin.hpp")
[ -n "$ver" ] || { echo "could not read the version from DeepFieldPlugin.hpp"; exit 1; }
grep -q "^DEEP FIELD $ver\$" "$here/release/README.txt" || { echo "release/README.txt is not for version $ver"; exit 1; }
mkdir -p "$out"

python3 - "$here" "$out" "$ver" "$platform" "${DEEPFIELD_BIN_DIR:-$here/bin}" <<'PY'
import os, stat, sys, time, zipfile
here, out, ver, platform, bin_dir = sys.argv[1:6]
platform = {"macos": "mac"}.get(platform, platform)
layouts = {
    # platform: (zip label, plugin paths in bin/ (files, or folders taken whole), text line ending)
    "windows": ("Windows VST3", ["DeepField.vst3/Contents/x86_64-win/DeepField.vst3"], "\r\n"),
    "mac": ("macOS", ["DeepField.vst3", "DeepField.component", "DeepField.clap"], "\n"),
    "linux": ("Linux", ["DeepField.vst3/Contents/x86_64-linux", "DeepField.clap", "DeepField.lv2"], "\n"),
}
if platform not in layouts:
    sys.exit(f"unknown platform '{platform}': use windows, macos or linux")
label, plugins, eol = layouts[platform]
# first bytes of executables: Windows PE, Linux ELF, macOS Mach-O (universal, 64-bit, 32-bit)
magics = {
    "windows": (b"MZ",),
    "linux": (b"\x7fELF",),
    "mac": (b"\xca\xfe\xba\xbe", b"\xcf\xfa\xed\xfe", b"\xce\xfa\xed\xfe"),
}


def binary_kind(path):
    """The platform a file is an executable for, or None."""
    with open(path, "rb") as f:
        head = f.read(4)
    return next((p for p, ms in magics.items() if any(head.startswith(m) for m in ms)), None)


def render(text):
    """Keeps the lines of the template that belong to this platform."""
    keep, stack = [], []
    for n, line in enumerate(text.split("\n"), 1):
        if line.startswith("@if "):
            names = line[4:].split()
            if not names or any(x not in layouts for x in names):
                sys.exit(f"template line {n}: bad platform list in '{line}'")
            stack.append(platform in names)
        elif line == "@endif":
            if not stack:
                sys.exit(f"template line {n}: @endif without @if")
            stack.pop()
        elif line.startswith("@"):
            sys.exit(f"template line {n}: unknown directive '{line}'")
        elif all(stack):
            keep.append(line)
    if stack:
        sys.exit("template: @if without @endif")
    return "\n".join(keep)


files = []  # (path inside the zip folder, source path or None for a directory, is text)
for rel in plugins:
    src = os.path.join(bin_dir, rel)
    if not os.path.exists(src):
        sys.exit(f"bin/{rel} is missing: build the {platform} plugins first")
    found = [os.path.join(r, n) for r, _, ns in os.walk(src) for n in ns] if os.path.isdir(src) else [src]
    kinds = {f: binary_kind(f) for f in found}
    wrong = [f for f, k in kinds.items() if k not in (None, platform)]
    if wrong:
        sys.exit(f"{wrong[0]} was built for {kinds[wrong[0]]}, not {platform}: rebuild, or package from another folder")
    if platform not in kinds.values():
        sys.exit(f"bin/{rel} holds no {platform} binary")
    parts = rel.split("/")
    for i in range(1, len(parts)):
        files.append(("/".join(parts[:i]) + "/", None, False))
    if os.path.isdir(src):
        for root, dirs, names in os.walk(src):
            dirs.sort()
            relroot = os.path.relpath(root, bin_dir).replace(os.sep, "/")
            files.append((relroot + "/", None, False))
            for name in sorted(names):
                path = os.path.join(root, name)
                if os.path.islink(path):
                    sys.exit(f"{path} is a symbolic link; the zip would lose it")
                files.append((f"{relroot}/{name}", path, False))
    else:
        files.append((rel, src, False))
for name in ("README.txt", "LICENSE.txt", "THIRD-PARTY-NOTICES.txt"):
    files.append((name, os.path.join(here, "release", name), True))

top = f"Deep Field {ver}"
dst = os.path.join(out, f"Deep Field {ver} - {label}.zip")
now = time.localtime()[:6]
seen = set()
tmp = dst + ".tmp"
with zipfile.ZipFile(tmp, "w", zipfile.ZIP_DEFLATED) as z:
    zi = zipfile.ZipInfo(f"{top}/", date_time=now)
    zi.external_attr = (0o40755 << 16) | 0x10  # MS-DOS directory flag
    z.writestr(zi, b"")
    for name, src, is_text in files:
        if name in seen:
            continue
        seen.add(name)
        zi = zipfile.ZipInfo(f"{top}/{name}", date_time=now)
        if src is None:
            zi.external_attr = (0o40755 << 16) | 0x10  # MS-DOS directory flag
            z.writestr(zi, b"")
            continue
        if is_text:
            with open(src, encoding="utf-8") as f:
                text = f.read().replace("\r\n", "\n")
            if name != "LICENSE.txt":
                text = render(text)
            data = text.replace("\n", eol).encode("utf-8")
            mode = 0o100644
        else:
            with open(src, "rb") as f:
                data = f.read()
            mode = 0o100755 if os.stat(src).st_mode & stat.S_IXUSR else 0o100644
        zi.external_attr = mode << 16
        z.writestr(zi, data, zipfile.ZIP_DEFLATED)
os.replace(tmp, dst)
print(dst)
PY
