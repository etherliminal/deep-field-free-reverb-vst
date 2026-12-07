#!/bin/bash
# Builds the Windows VST3 release zip (no installer):
#
#   release/make_release.sh [output-dir]        (default: release/dist; run `make win` first)
#
#   "Deep Field <version> - Windows VST3.zip"
#     Deep Field <version>/
#       DeepField.vst3/Contents/x86_64-win/DeepField.vst3     the plugin, from bin/
#       README.txt  LICENSE.txt  THIRD-PARTY-NOTICES.txt      from release/, with Windows line endings
#
# The version comes from d_version() in DeepFieldPlugin.hpp, and README.txt must name the same version.
set -euo pipefail
here=$(cd "$(dirname "$0")/.." && pwd)
out=${1:-$here/release/dist}
ver=$(sed -n 's/.*d_version(\([0-9]*\), \([0-9]*\), \([0-9]*\)).*/\1.\2.\3/p' "$here/DeepFieldPlugin.hpp")
bin="$here/bin/DeepField.vst3/Contents/x86_64-win/DeepField.vst3"
[ -n "$ver" ] || { echo "could not read the version from DeepFieldPlugin.hpp"; exit 1; }
[ -f "$bin" ] || { echo "no Windows build in bin/: run make win"; exit 1; }
grep -q "^DEEP FIELD $ver\$" "$here/release/README.txt" || { echo "release/README.txt is not for version $ver"; exit 1; }
mkdir -p "$out"

python3 - "$here" "$out" "$ver" <<'PY'
import os, sys, time, zipfile
here, out, ver = sys.argv[1:4]
top = f"Deep Field {ver}"
dst = os.path.join(out, f"Deep Field {ver} - Windows VST3.zip")
now = time.localtime()[:6]

def entry(name, mode):
    zi = zipfile.ZipInfo(f"{top}/{name}", date_time=now)
    zi.external_attr = mode << 16
    return zi

tmp = dst + ".tmp"
with zipfile.ZipFile(tmp, "w", zipfile.ZIP_DEFLATED) as z:
    for d in ("", "DeepField.vst3/", "DeepField.vst3/Contents/", "DeepField.vst3/Contents/x86_64-win/"):
        zi = entry(d, 0o40755)
        zi.external_attr |= 0x10  # MS-DOS directory flag
        z.writestr(zi, b"")
    with open(os.path.join(here, "bin/DeepField.vst3/Contents/x86_64-win/DeepField.vst3"), "rb") as f:
        z.writestr(entry("DeepField.vst3/Contents/x86_64-win/DeepField.vst3", 0o100755), f.read(), zipfile.ZIP_DEFLATED)
    for name in ("README.txt", "LICENSE.txt", "THIRD-PARTY-NOTICES.txt"):
        with open(os.path.join(here, "release", name), encoding="utf-8") as f:
            text = f.read().replace("\r\n", "\n")
        z.writestr(entry(name, 0o100644), text.replace("\n", "\r\n").encode("utf-8"), zipfile.ZIP_DEFLATED)
os.replace(tmp, dst)
print(dst)
PY
