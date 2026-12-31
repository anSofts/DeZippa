"""Verifica che gli eseguibili compilati contengano davvero icone e metadati del Brand Pack."""
import ctypes
import struct
from ctypes import wintypes

ICONS = "assets/icons/"
APP = {1: ICONS + "application/DeZippa-App.ico"}
ARCHIVES = {101: ICONS + "archives/DeZippa-Archive.ico", 102: ICONS + "archives/DeZippa-Archive-Dark.ico"}
EXPECTED = {
    "dzproto.exe": ({**APP, **ARCHIVES}, "DeZippa - prototype command line"),
    "DeZippaWorker.exe": (APP, "DeZippa decoder worker (isolated)"),
}
SIZES = [16, 24, 32, 48, 64, 128, 256]
RT_ICON, RT_GROUP_ICON = 3, 14

kernel32 = ctypes.WinDLL("kernel32", use_last_error=True)
kernel32.LoadLibraryExW.restype = wintypes.HMODULE
kernel32.LoadLibraryExW.argtypes = [wintypes.LPCWSTR, wintypes.HANDLE, wintypes.DWORD]
kernel32.FindResourceW.restype = ctypes.c_void_p
kernel32.FindResourceW.argtypes = [wintypes.HMODULE, ctypes.c_void_p, ctypes.c_void_p]
kernel32.LoadResource.restype = ctypes.c_void_p
kernel32.LoadResource.argtypes = [wintypes.HMODULE, ctypes.c_void_p]
kernel32.LockResource.restype = ctypes.c_void_p
kernel32.LockResource.argtypes = [ctypes.c_void_p]
kernel32.SizeofResource.argtypes = [wintypes.HMODULE, ctypes.c_void_p]
kernel32.FreeLibrary.argtypes = [wintypes.HMODULE]


def resource(module, kind, ident):
    found = kernel32.FindResourceW(module, ident, kind)
    if not found:
        return None
    data = kernel32.LockResource(kernel32.LoadResource(module, found))
    return ctypes.string_at(data, kernel32.SizeofResource(module, found))


def ico_images(path):
    data = path.read_bytes()
    images = {}
    for i in range(struct.unpack_from("<H", data, 4)[0]):
        width, _, _, _, _, _, size, offset = struct.unpack_from("<BBBBHHII", data, 6 + 16 * i)
        images[width or 256] = data[offset:offset + size]
    return images


def embedded_images(module, group):
    data = resource(module, RT_GROUP_ICON, group)
    if data is None:
        return {}
    images = {}
    for i in range(struct.unpack_from("<H", data, 4)[0]):
        width, _, _, _, _, _, _, ident = struct.unpack_from("<BBBBHHIH", data, 6 + 14 * i)
        images[width or 256] = resource(module, RT_ICON, ident)
    return images


def description(path):
    version = ctypes.WinDLL("version")
    size = version.GetFileVersionInfoSizeW(str(path), None)
    if not size:
        return None
    buffer = ctypes.create_string_buffer(size)
    version.GetFileVersionInfoW(str(path), 0, size, buffer)
    pointer, length = ctypes.c_void_p(), wintypes.UINT()
    if not version.VerQueryValueW(buffer, "\\StringFileInfo\\040904b0\\FileDescription", ctypes.byref(pointer),
                                  ctypes.byref(length)):
        return None
    return ctypes.wstring_at(pointer.value)


def run(t):
    for name, (groups, text) in EXPECTED.items():
        path = t.BIN / name
        module = kernel32.LoadLibraryExW(str(path), None, 0x2 | 0x20)  # solo dati, mai eseguito
        if not module:
            t.check(f"risorse-{name}", False, "eseguibile assente")
            continue
        for group, source in groups.items():
            original = ico_images(t.ROOT / source)
            found = embedded_images(module, group)
            t.check(f"icona-{name}-{group}", sorted(found) == SIZES and found == original,
                    f"risoluzioni {sorted(found)}")
        kernel32.FreeLibrary(module)
        t.check(f"metadati-{name}", description(path) == text, str(description(path)))