"""Genera gli archivi di prova ed esercita dzproto. Solo libreria standard.

Serve: build/bin (dzproto, 7z.dll, dz-rar.dll), build/tools/7zz.exe e, per RAR,
WinRAR installato (Rar.exe crea i soli archivi di prova).
"""
import hashlib
import io
import os
import random
import shutil
import subprocess
import sys
import tarfile
import time
import zipfile
from pathlib import Path

import corpus_tests
import gui_tests
import hardening_tests
import isolation_tests
import large_tests
import resource_tests
import unc_tests

ROOT = Path(__file__).resolve().parent.parent
BIN = Path(os.environ.get("DZ_BIN", ROOT / "build" / "bin"))  # DZ_BIN: binari strumentati
SEVENZZ = ROOT / "build" / "tools" / "7zz.exe"
RAR = Path(os.environ.get("ProgramFiles", r"C:\Program Files")) / "WinRAR" / "Rar.exe"
WORK = ROOT / "build" / "tests"
PASSWORD = "Segreta-è-123"

HEADLESS = "--headless" in sys.argv  # CI: niente finestre, niente WinRAR

results = []


def sha(path):
    return hashlib.sha256(Path(path).read_bytes()).hexdigest()


def tree(root):
    root = Path(root)
    if root.is_file():
        return {"": sha(root)}
    return {p.relative_to(root).as_posix(): (sha(p) if p.is_file() else "<dir>") for p in root.rglob("*")}


def check(name, ok, detail=""):
    results.append((name, ok, detail))


def run(archive, password=None, extra=(), exe=None, timeout=120):
    # Registro dei residui isolato: i test non toccano il profilo dell'utente.
    args = [str(exe or BIN / "dzproto.exe"), "--journal", str(WORK / "journal"), *extra]
    if password is not None:
        args.append("--password-stdin")
    args.append(str(archive))
    p = subprocess.run(args, input=((password or "") + "\n").encode(), capture_output=True, timeout=timeout)
    fields = {"warnings": []}
    for line in p.stdout.decode("utf-8", "replace").splitlines():
        key, _, value = line.partition(" ")
        if key == "warning":
            fields["warnings"].append(value)
        else:
            fields[key] = value
    fields.setdefault("status", f"crash {p.returncode}")
    return fields


def case(name):
    folder = WORK / "case" / name
    folder.mkdir(parents=True)
    return folder


def leftovers(folder):
    return [p.name for p in folder.iterdir() if p.name.startswith(".dezippa-")]


def expect_tree(name, archive_path, source, password=None, output_name="payload"):
    """Copia l'archivio (e i volumi) in una cartella pulita, estrae e confronta."""
    folder = case(name)
    for volume in sorted(archive_path.parent.iterdir()):
        shutil.copy(volume, folder / volume.name)
    r = run(folder / archive_path.name, password)
    ok = r["status"] == "ok"
    detail = r["status"]
    if ok:
        out = Path(r["output"])
        ok = out.name == output_name and tree(out) == tree(source) and not leftovers(folder)
        detail = "ok" if ok else f"contenuto o nome diverso: {out.name}"
    check(name, ok, detail)


def expect_status(name, archive, status, password=None, extra=(), only_archive=True):
    folder = case(name)
    target = folder / archive.name
    shutil.copy(archive, target)
    r = run(target, password, extra)
    others = [p.name for p in folder.iterdir() if p.name != target.name]
    ok = r["status"] == status and (not only_archive or not others)
    check(name, ok, f"{r['status']} residui={others}" if not ok else r["status"])


def fixture(name):
    folder = WORK / "fixtures" / name
    folder.mkdir(parents=True)
    return folder


def tool(args, cwd):
    subprocess.run([str(a) for a in args], cwd=cwd, check=True, capture_output=True, timeout=300)


def make_payload():
    base = WORK / "source" / "payload"
    (base / "sub" / "deep").mkdir(parents=True)
    (base / "vuota").mkdir()
    rng = random.Random(1)
    (base / "a.txt").write_bytes(b"ciao\n" * 1000)
    (base / "sub" / "b.bin").write_bytes(rng.randbytes(3_000_000))
    (base / "sub" / "deep" / "ünïcode è 日本.txt").write_text("unicode", encoding="utf-8")
    (base / "sub" / "zero").write_bytes(b"")
    (base / "sub" / ("n" * 90 + ".txt")).write_bytes(b"nome lungo")
    return base


def good_formats(payload):
    src = payload.parent
    seven = {
        "zip-deflate": ("a.zip", ["-tzip"]),
        "zip-deflate64": ("a.zip", ["-tzip", "-mm=Deflate64"]),
        "zip-zipcrypto": ("a.zip", ["-tzip", "-mem=ZipCrypto"], True),
        "zip-aes128": ("a.zip", ["-tzip", "-mem=AES128"], True),
        "zip-aes192": ("a.zip", ["-tzip", "-mem=AES192"], True),
        "zip-aes256": ("a.zip", ["-tzip", "-mem=AES256"], True),
        "7z": ("a.7z", []),
        "7z-cifrato": ("a.7z", [], True),
        "7z-intestazioni-cifrate": ("a.7z", ["-mhe=on"], True),
        "7z-volumi": ("a.7z", ["-v1m"]),
        "zip-volumi": ("a.zip", ["-tzip", "-v1m"]),
    }
    for name, (file, options, *encrypted) in seven.items():
        folder = fixture(name)
        # 7-Zip non accetta password non ASCII quando crea uno ZIP.
        password = "Segreta-123" if file.endswith(".zip") else PASSWORD
        secret = [f"-p{password}"] if encrypted else []
        tool([SEVENZZ, "a", folder / file, "payload", *options, *secret], src)
        first = sorted(folder.iterdir())[0]
        expect_tree(name, first, payload, password if encrypted else None)
        if encrypted:
            expect_status(name + "-senza-password", first, "password-required")
            expect_status(name + "-password-errata", first, "wrong-password-or-corrupt", "sbagliata")

    for name, mode, extension in [("tar-ustar", "w", ".tar"), ("tar-gnu", "w", ".tar"), ("tar-pax", "w", ".tar"),
                                  ("tar-gz", "w:gz", ".tar.gz"), ("tar-bz2", "w:bz2", ".tar.bz2"),
                                  ("tar-xz", "w:xz", ".tar.xz"), ("tar-zst", "w:zst", ".tar.zst")]:
        folder = fixture(name)
        fmt = {"tar-ustar": tarfile.USTAR_FORMAT, "tar-gnu": tarfile.GNU_FORMAT}.get(name, tarfile.PAX_FORMAT)
        with tarfile.open(folder / ("a" + extension), mode, format=fmt) as t:
            t.add(payload, "payload")
        expect_tree(name, folder / ("a" + extension), payload)

    for name, extension, fmt in [("gzip-singolo", ".gz", "gzip"), ("xz-singolo", ".xz", "xz")]:
        folder = fixture(name)
        tool([SEVENZZ, "a", f"-t{fmt}", folder / ("a.txt" + extension), "a.txt"], payload)
        expect_tree(name, folder / ("a.txt" + extension), payload / "a.txt", output_name="a.txt")


def rar_formats(payload):
    if not RAR.exists():
        if HEADLESS:
            print("NON VERIFICATO  rar: Rar.exe assente")
        else:
            check("rar", False, "Rar.exe assente: RAR non verificato")
        return
    src = payload.parent
    variants = {
        "rar5": ([], False),
        "rar5-solid": (["-s"], False),
        "rar5-store": (["-m0"], False),
        "rar5-cifrato": ([f"-p{PASSWORD}"], True),
        "rar5-intestazioni-cifrate": ([f"-hp{PASSWORD}"], True),
        "rar5-volumi": (["-v1m"], False),
        "rar5-volumi-cifrati": (["-v1m", f"-hp{PASSWORD}"], True),
    }
    password = PASSWORD
    for name, (options, encrypted) in variants.items():
        folder = fixture(name)
        tool([RAR, "a", "-r", "-idq", "-scFR", *options, folder / "a.rar", "payload"], src)
        first = sorted(folder.iterdir())[0]
        expect_tree(name, first, payload, password if encrypted else None)
        if encrypted:
            expect_status(name + "-senza-password", first, "password-required")
            expect_status(name + "-password-errata", first, "wrong-password-or-corrupt", "sbagliata")
    volumes = sorted((WORK / "fixtures" / "rar5-volumi").iterdir())
    expect_status("rar5-volume-mancante", volumes[0], "missing-volume")
    # Volume successivo al primo: non deve pubblicare la sola coda, anche se li' inizia un file.
    for index, volume in enumerate(volumes[1:], 2):
        folder = case(f"rar5-volume-{index}")
        for each in volumes:
            shutil.copy(each, folder / each.name)
        r = run(folder / volume.name)
        others = sorted(p.name for p in folder.iterdir() if p.suffix != ".rar")
        check(f"rar5-volume-successivo-{index}", r["status"] == "missing-volume" and not others,
              f"{r['status']} residui={others}")


def zip_of(name, entries):
    path = fixture(name) / "a.zip"
    with zipfile.ZipFile(path, "w") as z:
        for entry, data in entries:
            info = zipfile.ZipInfo("x")
            info.filename = entry  # evita la normalizzazione di ZipInfo
            z.writestr(info, data)
    return path


def layout_and_safety(payload):
    r_name = "disposizione-piu-elementi"
    folder = case(r_name)
    shutil.copy(zip_of(r_name, [("uno.txt", "1"), ("due.txt", "2")]), folder / "pacco.zip")
    r = run(folder / "pacco.zip")
    check(r_name, r["status"] == "ok" and Path(r["output"]).name == "pacco", r.get("output", r["status"]))

    name = "collisioni-senza-sovrascrivere"
    folder = case(name)
    shutil.copy(zip_of(name, [("uno.txt", "nuovo")]), folder / "a.zip")
    (folder / "uno.txt").write_text("originale")
    outs = [Path(run(folder / "a.zip").get("output", "?")).name for _ in range(2)]
    check(name, outs == ["uno 2.txt", "uno 3.txt"] and (folder / "uno.txt").read_text() == "originale", str(outs))

    name = "maiuscole-minuscole"
    folder = case(name)
    shutil.copy(zip_of(name, [("d/A.txt", "A"), ("d/a.txt", "a")]), folder / "a.zip")
    r = run(folder / "a.zip")
    got = sorted(p.name for p in Path(r["output"]).iterdir()) if r["status"] == "ok" else r["status"]
    check(name, got == ["A.txt", "a 2.txt"], str(got))

    for label, entry in [("zip-slip", "../evaso.txt"), ("zip-slip-annidato", "d/../../evaso.txt"),
                         ("zip-slip-backslash", "..\\evaso.txt"), ("percorso-assoluto", "/evaso.txt"),
                         ("percorso-unc", "\\\\server\\share\\evaso.txt"), ("percorso-unita", "C:/evaso.txt")]:
        expect_status(label, zip_of(label, [("prima.txt", "ok"), (entry, "no")]), "unsafe-entry")
    check("nulla-fuori-destinazione", not list(WORK.rglob("evaso.txt")))

    name = "nomi-windows"
    folder = case(name)
    entries = [("d/CON", "1"), ("d/nul.txt", "2"), ("d/file:stream", "3"), ("d/punto.", "4"), ("d/spazio ", "5")]
    shutil.copy(zip_of(name, entries), folder / "a.zip")
    r = run(folder / "a.zip")
    got = sorted(p.name for p in Path(r["output"]).iterdir()) if r["status"] == "ok" else r["status"]
    check(name, got == sorted(["_CON", "_nul.txt", "file_stream", "punto_", "spazio_"]), str(got))

    name = "tar-link-ignorati"
    path = fixture(name) / "a.tar"
    with tarfile.open(path, "w") as t:
        for n, kind, link in [("d/s", tarfile.SYMTYPE, "C:/Windows"), ("d/h", tarfile.LNKTYPE, "../x")]:
            info = tarfile.TarInfo(n)
            info.type, info.linkname = kind, link
            t.addfile(info)
        info = tarfile.TarInfo("d/f")
        info.size = 2
        t.addfile(info, io.BytesIO(b"ok"))
    folder = case(name)
    shutil.copy(path, folder / "a.tar")
    r = run(folder / "a.tar")
    got = sorted(p.name for p in Path(r["output"]).iterdir()) if r["status"] == "ok" else r["status"]
    check(name, got == ["f"] and len(r["warnings"]) == 2, f"{got} {r['warnings']}")

    name = "tar-traversal"
    path = fixture(name) / "a.tar"
    with tarfile.open(path, "w") as t:
        info = tarfile.TarInfo("../evaso.txt")
        t.addfile(info, io.BytesIO(b""))
    expect_status(name, path, "unsafe-entry")

    big = WORK / "fixtures" / "tar-gnu" / "a.tar"
    for label, size in [("tar-troncato-nei-dati", len(big.read_bytes()) // 2), ("tar-troncato-intestazione", 700)]:
        path = fixture(label) / "a.tar"
        path.write_bytes(big.read_bytes()[:size])
        expect_status(label, path, "corrupt")
    path = fixture("tar-checksum") / "a.tar"
    data = bytearray(big.read_bytes())
    data[512] ^= 0x55
    path.write_bytes(data)
    expect_status("tar-checksum", path, "corrupt")

    zipped = WORK / "fixtures" / "zip-deflate" / "a.zip"
    path = fixture("zip-troncato") / "a.zip"
    path.write_bytes(zipped.read_bytes()[:200_000])
    expect_status("zip-troncato", path, "corrupt")
    path = fixture("tar-gz-troncato") / "a.tar.gz"
    path.write_bytes((WORK / "fixtures" / "tar-gz" / "a.tar.gz").read_bytes()[:200_000])
    expect_status("tar-gz-troncato", path, "corrupt")

    expect_status("limite-byte", zipped, "limit-exceeded", extra=("--max-bytes", "100000"))
    expect_status("limite-byte-tar-gz", WORK / "fixtures" / "tar-gz" / "a.tar.gz", "limit-exceeded",
                  extra=("--max-bytes", "100000"))
    path = fixture("non-archivio") / "a.zip"
    path.write_bytes(b"non sono uno zip")
    expect_status("non-archivio", path, "unsupported")


def mark_of_the_web(payload):
    zone = "[ZoneTransfer]\r\nZoneId=3\r\n"
    for label, source in [("motw-zip", "zip-deflate/a.zip"), ("motw-tar-gz", "tar-gz/a.tar.gz"),
                          ("motw-rar5", "rar5/a.rar")]:
        path = WORK / "fixtures" / source
        if not path.exists():
            continue
        folder = case(label)
        target = folder / path.name
        shutil.copy(path, target)
        with open(str(target) + ":Zone.Identifier", "w", newline="") as s:
            s.write(zone)
        r = run(target)
        marked, total = 0, 0
        if r["status"] == "ok":
            for f in Path(r["output"]).rglob("*"):
                if f.is_file():
                    total += 1
                    try:
                        with open(str(f) + ":Zone.Identifier", newline="") as s:
                            marked += s.read() == zone
                    except OSError:
                        pass
        check(label, total > 0 and marked == total, f"{r['status']} {marked}/{total}")


def streaming_limits_and_robustness(payload):
    # TAR dentro ogni compressore, piu' lungo del tubo e con voci "./" come tar -C dir .
    name = "tar-gz-punto"
    path = fixture(name) / "a.tar.gz"
    with tarfile.open(path, "w:gz") as t:
        t.add(payload, ".")
    expect_tree(name, path, payload, output_name="a")

    name = "tar-gz-crc-finale-errato"
    data = bytearray((WORK / "fixtures" / "tar-gz" / "a.tar.gz").read_bytes())
    data[-6] ^= 0xFF
    path = fixture(name) / "a.tar.gz"
    path.write_bytes(data)
    expect_status(name, path, "corrupt")

    name = "tar-gz-grande-memoria"
    size = 600_000_000
    path = fixture(name) / "a.tar.gz"

    class Zeros(io.RawIOBase):
        def readable(self):
            return True

        def readinto(self, b):
            b[:] = bytes(len(b))
            return len(b)

    with tarfile.open(path, "w:gz", compresslevel=1) as t:
        info = tarfile.TarInfo("grande.bin")
        info.size = size
        t.addfile(info, io.BufferedReader(Zeros()))
    folder = case(name)
    shutil.copy(path, folder / "a.tar.gz")
    r = run(folder / "a.tar.gz")
    peak = int(r.get("peak-commit", 0))
    working = int(r.get("peak-working-set", 0))
    ok = r["status"] == "ok" and Path(r["output"]).stat().st_size == size and 0 < peak < 100_000_000
    check(name, ok, f"{r['status']}, commit {peak / 1e6:.1f} MB, working set {working / 1e6:.1f} MB, estratti {size // 1_000_000} MB")
    shutil.rmtree(folder)

    name = "limite-memoria-decoder"
    big = fixture(name)
    (big / "g.bin").write_bytes(bytes(100_000_000))
    tool([SEVENZZ, "a", "-md=96m", "-mx5", big / "a.7z", "g.bin"], big)
    if "DZ_BIN" in os.environ:  # con ASan il Job Object, che applica questo limite, e' disattivato
        print("NON VERIFICATO  limite-memoria-decoder: non applicabile ai binari strumentati")
    else:
        expect_status(name, big / "a.7z", "limit-exceeded", extra=("--max-memory", "48000000"))
    (big / "g.bin").unlink()

    name = "zip-symlink"
    path = fixture(name) / "a.zip"
    with zipfile.ZipFile(path, "w") as z:
        info = zipfile.ZipInfo("d/link")
        info.create_system = 3
        info.external_attr = 0o120777 << 16
        z.writestr(info, "C:/Windows")
        z.writestr("d/f", "ok")
    folder = case(name)
    shutil.copy(path, folder / "a.zip")
    r = run(folder / "a.zip")
    got = sorted(p.name for p in Path(r["output"]).iterdir()) if r["status"] == "ok" else r["status"]
    check(name, got == ["f"], f"{got} {r['warnings']}")

    name = "percorso-lungo"
    deep = "/".join(["cartella-con-un-nome-abbastanza-lungo"] * 9) + "/file.txt"
    folder = case(name)
    shutil.copy(zip_of(name, [(deep, "lungo")]), folder / "a.zip")
    r = run(folder / "a.zip")
    target = "\\\\?\\" + str(folder / deep.replace("/", "\\"))
    check(name, r["status"] == "ok" and len(target) > 300 and os.path.isfile(target), f"{r['status']} {len(target)}")

    name = "estrazioni-concorrenti"
    folder = case(name)
    shutil.copy(WORK / "fixtures" / "tar-gz" / "a.tar.gz", folder / "a.tar.gz")
    processes = [subprocess.Popen([str(BIN / "dzproto.exe"), "--journal", str(WORK / "journal"),
                                   str(folder / "a.tar.gz")], stdout=subprocess.PIPE)
                 for _ in range(6)]
    codes = [p.wait(timeout=120) for p in processes]
    made = [p for p in folder.iterdir() if p.is_dir()]
    ok = codes == [0] * 6 and len(made) == 6 and all(tree(p) == tree(payload) for p in made) and not leftovers(folder)
    check(name, ok, f"{codes} cartelle={len(made)}")

    name = "junction-durante-estrazione"
    folder = case(name)
    outside = WORK / "fuori"
    outside.mkdir()
    (outside / "sentinella.txt").write_text("resta")
    (folder / "a.zip").write_bytes(b"PK\x05\x06" + bytes(18))
    p = subprocess.run([str(BIN / "dz_reparse_test.exe"), str(folder / "a.zip"), str(outside)], capture_output=True)
    check(name, p.returncode == 0 and len(leftovers(folder)) == 1, f"exit {p.returncode}")


def unit_tests():
    """Prove in processo: protocollo, appoggio, marchio, nomi, volumi, associazioni."""
    folder = WORK / "unit"
    folder.mkdir()
    p = subprocess.run([str(BIN / "dz_unit_test.exe"), str(folder)], capture_output=True, timeout=600)
    lines = [x.split(" ", 1) for x in p.stdout.decode().splitlines() if x.startswith(("PASS ", "FAIL "))]
    for outcome, name in lines:
        check("unita-" + name, outcome == "PASS")
    check("unita-completate", p.returncode == 0 and len(lines) >= 30, f"exit {p.returncode}, {len(lines)} prove")


def main():
    if WORK.exists():
        shutil.rmtree("\\\\?\\" + str(WORK))  # ci sono percorsi oltre 260 caratteri
    WORK.mkdir(parents=True)
    unit_tests()
    payload = make_payload()
    good_formats(payload)
    rar_formats(payload)
    layout_and_safety(payload)
    mark_of_the_web(payload)
    streaming_limits_and_robustness(payload)
    corpus_tests.run(sys.modules[__name__])
    hardening_tests.resource_limits(sys.modules[__name__])
    hardening_tests.crash_recovery(sys.modules[__name__])
    isolation_tests.run(sys.modules[__name__])
    resource_tests.run(sys.modules[__name__])
    unc_tests.run(sys.modules[__name__])
    if HEADLESS:
        print("NON VERIFICATO  interfaccia grafica: esecuzione senza finestre")
    else:
        gui_tests.run(sys.modules[__name__])
    if "--large" in sys.argv:
        large_tests.run(sys.modules[__name__])

    failed = [r for r in results if not r[1]]
    for name, ok, detail in results:
        print(f"{'PASS' if ok else 'FAIL'}  {name}  [{detail}]")
    print(f"\n{len(results) - len(failed)}/{len(results)} superati")
    return 1 if failed else 0


if __name__ == "__main__":
    sys.stdout.reconfigure(encoding="utf-8")
    sys.exit(main())
