#!/usr/bin/env python3
"""Loads the built plugins through their real entry points, without a host. Runs on Linux, macOS and Windows, each
with its own builds.

    tests/load_test.py <folder>      (bin/, or the folder in a release zip)

VST3: ModuleEntry / bundleEntry / InitDll -> GetPluginFactory -> the class list.
CLAP: clap_entry.init -> plugin factory -> the descriptor (not on Windows when the folder has no CLAP: the Windows
release ships only the VST3).
It only proves the binaries load, resolve every symbol and describe themselves; a DAW or a validator tests the rest.
"""
import ctypes, os, platform, sys

RTLD_NOW = getattr(os, "RTLD_NOW", 2)
failures = 0


def check(cond, what):
    global failures
    print(f"  [{'ok' if cond else 'FAIL'}] {what}")
    if not cond:
        failures += 1


WINDOWS = sys.platform == "win32"
MAC = sys.platform == "darwin"


def vst3_binary(bundle):
    if MAC:
        return os.path.join(bundle, "Contents", "MacOS", "DeepField")
    if WINDOWS:
        return os.path.join(bundle, "Contents", "x86_64-win", "DeepField.vst3")
    arch = "x86_64" if platform.machine() in ("x86_64", "amd64", "AMD64") else platform.machine()
    return os.path.join(bundle, "Contents", f"{arch}-linux", "DeepField.so")


def clap_binary(path):
    return os.path.join(path, "Contents", "MacOS", "DeepField") if MAC else path


def vst3(path):
    print(f"VST3: {path}")
    lib = ctypes.CDLL(path, mode=RTLD_NOW)
    if WINDOWS:
        entry = lib.InitDll
        entry.restype, entry.argtypes = ctypes.c_bool, []
        check(entry(), "module entry")
    else:
        entry = lib.bundleEntry if MAC else lib.ModuleEntry
        entry.restype, entry.argtypes = ctypes.c_bool, [ctypes.c_void_p]
        check(entry(None), "module entry")
    lib.GetPluginFactory.restype = ctypes.c_void_p
    factory = lib.GetPluginFactory()
    check(bool(factory), "GetPluginFactory returns a factory")
    vtbl = ctypes.cast(ctypes.cast(factory, ctypes.POINTER(ctypes.c_void_p))[0], ctypes.POINTER(ctypes.c_void_p))
    count = ctypes.CFUNCTYPE(ctypes.c_int32, ctypes.c_void_p)(vtbl[4])(factory)
    check(count >= 1, f"{count} classes")

    class PClassInfo(ctypes.Structure):
        _fields_ = [("cid", ctypes.c_char * 16), ("cardinality", ctypes.c_int32),
                    ("category", ctypes.c_char * 32), ("name", ctypes.c_char * 64)]
    get_info = ctypes.CFUNCTYPE(ctypes.c_int32, ctypes.c_void_p, ctypes.c_int32, ctypes.POINTER(PClassInfo))(vtbl[5])
    names = []
    for i in range(count):
        info = PClassInfo()
        check(get_info(factory, i, ctypes.byref(info)) == 0, f"class {i}: {info.category.decode()} / {info.name.decode()}")
        names.append(info.name.decode())
    check("Deep Field" in names, "a class is named Deep Field")
    ctypes.CFUNCTYPE(ctypes.c_uint32, ctypes.c_void_p)(vtbl[2])(factory)  # release
    leave = lib.ExitDll if WINDOWS else lib.bundleExit if MAC else lib.ModuleExit
    leave.restype = ctypes.c_bool
    check(leave(), "module exit")


def clap(path):
    print(f"CLAP: {path}")
    lib = ctypes.CDLL(path, mode=RTLD_NOW)

    class Entry(ctypes.Structure):
        _fields_ = [("version", ctypes.c_uint32 * 3),
                    ("init", ctypes.CFUNCTYPE(ctypes.c_bool, ctypes.c_char_p)),
                    ("deinit", ctypes.CFUNCTYPE(None)),
                    ("get_factory", ctypes.CFUNCTYPE(ctypes.c_void_p, ctypes.c_char_p))]

    class Descriptor(ctypes.Structure):
        _fields_ = [("version", ctypes.c_uint32 * 3), ("id", ctypes.c_char_p), ("name", ctypes.c_char_p),
                    ("vendor", ctypes.c_char_p), ("url", ctypes.c_char_p), ("manual_url", ctypes.c_char_p),
                    ("support_url", ctypes.c_char_p), ("version_str", ctypes.c_char_p),
                    ("description", ctypes.c_char_p), ("features", ctypes.POINTER(ctypes.c_char_p))]

    class Factory(ctypes.Structure):
        _fields_ = [("count", ctypes.CFUNCTYPE(ctypes.c_uint32, ctypes.c_void_p)),
                    ("descriptor", ctypes.CFUNCTYPE(ctypes.POINTER(Descriptor), ctypes.c_void_p, ctypes.c_uint32)),
                    ("create", ctypes.c_void_p)]

    entry = Entry.in_dll(lib, "clap_entry")
    check(entry.init(path.encode()), f"init (CLAP {entry.version[0]}.{entry.version[1]}.{entry.version[2]})")
    fptr = entry.get_factory(b"clap.plugin-factory")
    check(bool(fptr), "plugin factory")
    factory = ctypes.cast(fptr, ctypes.POINTER(Factory)).contents
    n = factory.count(fptr)
    check(n == 1, f"{n} plugin")
    d = factory.descriptor(fptr, 0).contents
    feats = []
    i = 0
    while d.features[i]:
        feats.append(d.features[i].decode())
        i += 1
    check(d.id == b"com.etherliminal.deep-field", f"id {d.id.decode()}, name {d.name.decode()}, "
          f"vendor {d.vendor.decode()}, version {d.version_str.decode()}, features {', '.join(feats)}")
    entry.deinit()


bindir = sys.argv[1] if len(sys.argv) > 1 else "bin"
vst3(vst3_binary(os.path.join(bindir, "DeepField.vst3")))
clap_path = os.path.join(bindir, "DeepField.clap")
if WINDOWS and not os.path.exists(clap_path):
    print("CLAP: none here (the Windows release has only the VST3)")
else:
    clap(clap_binary(clap_path))
print("LOAD TEST " + ("PASSED" if failures == 0 else f"FAILED ({failures})"))
sys.exit(1 if failures else 0)
