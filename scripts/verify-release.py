"""Controlla i pacchetti in dist\\<versione> prima di consegnarli. Legge soltanto: non installa e non pubblica.

    python -X utf8 scripts\\verify-release.py

Versione unica ovunque, SHA-256, contenuto dei pacchetti, licenze, sorgenti di 7-Zip uguali al manifesto,
binari dell'installer uguali a quelli del pacchetto portable. Codice di uscita 0 solo se tutto torna.
"""
import ctypes
import hashlib
import io
import json
import re
import sys
import tempfile
import zipfile
from ctypes import wintypes
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
BINARIES = ("DeZippa.exe", "DeZippaWorker.exe", "7z.dll")
LICENSES = ("7-Zip-License.txt", "LGPL-2.1.txt", "unRAR-License.txt")
# Risorse RCDATA dell'installer (resources/setup.rc.in) e file corrispondente nel portable.
PAYLOAD = {201: "DeZippa.exe", 202: "DeZippaWorker.exe", 203: "7z.dll", 204: "LICENSE.txt", 205: "NOTICE.txt",
           206: "README.txt", 207: "THIRD-PARTY.md", 208: "licenses/7-Zip-License.txt",
           209: "licenses/LGPL-2.1.txt", 210: "licenses/unRAR-License.txt"}

kernel32 = ctypes.WinDLL("kernel32", use_last_error=True)
version_dll = ctypes.WinDLL("version")
kernel32.LoadLibraryExW.restype = wintypes.HMODULE
kernel32.LoadLibraryExW.argtypes = [wintypes.LPCWSTR, wintypes.HANDLE, wintypes.DWORD]
for name in ("FindResourceW", "LoadResource", "LockResource"):
    getattr(kernel32, name).restype = ctypes.c_void_p
kernel32.FindResourceW.argtypes = [wintypes.HMODULE, ctypes.c_void_p, ctypes.c_void_p]
kernel32.LoadResource.argtypes = [wintypes.HMODULE, ctypes.c_void_p]
kernel32.LockResource.argtypes = [ctypes.c_void_p]
kernel32.SizeofResource.argtypes = [wintypes.HMODULE, ctypes.c_void_p]
kernel32.FreeLibrary.argtypes = [wintypes.HMODULE]

failures = []


def check(name, ok, detail=""):
    print(f"{'OK  ' if ok else 'FAIL'}  {name}  {detail}")
    if not ok:
        failures.append(name)


def digest(data):
    return hashlib.sha256(data).hexdigest()


def expected_version():
    text = (ROOT / "CMakeLists.txt").read_text(encoding="utf-8")
    version = re.search(r"project\(DeZippa VERSION ([0-9.]+)", text).group(1)
    suffix = re.search(r'set\(DZ_VERSION_SUFFIX "([^"]*)"\)', text).group(1)
    return version + ("-" + suffix if suffix else "")


def version_strings(path):
    """(ProductVersion, ProductName) dalle risorse del file."""
    size = version_dll.GetFileVersionInfoSizeW(str(path), None)
    if not size:
        return None, None
    block = ctypes.create_string_buffer(size)
    version_dll.GetFileVersionInfoW(str(path), 0, size, block)
    out = []
    for name in ("ProductVersion", "ProductName"):
        pointer, length = ctypes.c_void_p(), wintypes.UINT()
        found = version_dll.VerQueryValueW(block, "\\StringFileInfo\\040904b0\\" + name,
                                           ctypes.byref(pointer), ctypes.byref(length))
        out.append(ctypes.wstring_at(pointer.value) if found else None)
    return tuple(out)


def resources(path):
    module = kernel32.LoadLibraryExW(str(path), None, 0x2 | 0x20)  # solo dati, mai eseguito
    out = {}
    for ident in PAYLOAD:
        found = kernel32.FindResourceW(module, ident, 10)  # RT_RCDATA
        if found:
            data = kernel32.LockResource(kernel32.LoadResource(module, found))
            out[ident] = ctypes.string_at(data, kernel32.SizeofResource(module, found))
    kernel32.FreeLibrary(module)
    return out


def main():
    version = expected_version()
    dist = ROOT / "dist" / version
    setup = dist / f"DeZippa-{version}-x64-setup.exe"
    portable = dist / f"DeZippa-{version}-x64-portable.zip"
    source = dist / "7-Zip-26.07-source.zip"
    sums = dist / "SHA256SUMS.txt"

    files = sorted(p.name for p in dist.iterdir()) if dist.is_dir() else []
    wanted = sorted(p.name for p in (setup, portable, source, sums))
    check("contenuto-della-cartella", files == wanted, str(files))
    if files != wanted:
        return 1

    listed = dict(line.split("  ", 1)[::-1] for line in sums.read_text().splitlines())
    check("sha256sums", listed == {p.name: digest(p.read_bytes()) for p in (setup, portable, source)})

    with zipfile.ZipFile(portable) as z:
        prefix = f"DeZippa-{version}/"
        content = {n[len(prefix):]: z.read(n) for n in z.namelist() if n.startswith(prefix) and not n.endswith("/")}
        check("portable-una-sola-cartella", all(n.startswith(prefix) for n in z.namelist()))
    expected = set(PAYLOAD.values())
    check("portable-file", set(content) == expected, str(sorted(set(content) ^ expected)))
    check("portable-licenze", all(content.get("licenses/" + n) == (ROOT / "licenses" / n).read_bytes()
                                  for n in LICENSES))
    check("readme-del-pacchetto", f"DeZippa {version} ".encode() in content.get("README.txt", b""))

    payload = resources(setup)
    different = [name for ident, name in PAYLOAD.items() if payload.get(ident) != content.get(name)]
    check("installer-uguale-al-portable", not different, str(different))

    check("versione-installer", version_strings(setup) == (version, "DeZippa"), str(version_strings(setup)))
    with tempfile.TemporaryDirectory() as temp:
        for name in BINARIES:
            (Path(temp) / name).write_bytes(content.get(name, b""))
        for name in BINARIES[:2]:
            got = version_strings(Path(temp) / name)
            check(f"versione-{name}", got == (version, "DeZippa"), str(got))
        lock = json.loads((ROOT / "third_party" / "7zip.lock.json").read_text())
        got = version_strings(Path(temp) / "7z.dll")[0]
        check("versione-7z.dll", got == lock["version"], str(got))

    manifest = (ROOT / "third_party" / "7zip.sha256").read_text(encoding="utf-8").splitlines()
    wanted_hashes = dict(line.split("  ", 1)[::-1] for line in manifest)
    with zipfile.ZipFile(source) as z:
        prefix = "7-Zip-26.07-source/"
        packed = {n[len(prefix):]: n for n in z.namelist() if n.startswith(prefix) and not n.endswith("/")}
        wrong = [n for n, h in wanted_hashes.items()
                 if "third_party/7zip/" + n not in packed or digest(z.read(packed["third_party/7zip/" + n])) != h]
        check("sorgenti-7zip-uguali-al-manifesto", not wrong, f"{len(wanted_hashes)} file, diversi={wrong[:3]}")
        check("sorgenti-script-e-licenze",
              {"scripts/build-7zip.ps1", "scripts/vsenv.ps1", "scripts/fetch-7zip.ps1",
               "third_party/7zip.lock.json", "third_party/7zip.sha256",
               *("licenses/" + n for n in LICENSES)} <= set(packed))

    print(f"\n{'pacchetti verificati' if not failures else 'VERIFICA FALLITA'}: {version}")
    return 1 if failures else 0


if __name__ == "__main__":
    sys.stdout.reconfigure(encoding="utf-8")
    sys.exit(main())
