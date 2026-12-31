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
import zipfile
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
BIN = ROOT / "build" / "bin"
SEVENZZ = ROOT / "build" / "tools" / "7zz.exe"
RAR = Path(os.environ.get("ProgramFiles", r"C:\Program Files")) / "WinRAR" / "Rar.exe"
WORK = ROOT / "build" / "tests"
PASSWORD = "Segreta-è-123"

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


def run(archive, password=None, extra=(), exe=None):
    args = [str(exe or BIN / "dzproto.exe"), *extra]
    if password is not None:
        args.append("--password-stdin")
    args.append(str(archive))
    p = subprocess.run(args, input=((password or "") + "\n").encode(), capture_output=True, timeout=120)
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

    # Senza dz-rar.dll: messaggio chiaro e nessun output.
    core_only = WORK / "solo-osi"
    core_only.mkdir()
    for f in ("dzproto.exe", "7z.dll"):
        shutil.copy(BIN / f, core_only / f)
    folder = case("rar-senza-componente")
    shutil.copy(WORK / "fixtures" / "rar5" / "a.rar", folder / "a.rar")
    r = run(folder / "a.rar", exe=core_only / "dzproto.exe")
    check("rar-senza-componente", r["status"] == "component-missing", r["status"])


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


def main():
    if WORK.exists():
        shutil.rmtree(WORK)
    WORK.mkdir(parents=True)
    payload = make_payload()
    good_formats(payload)
    rar_formats(payload)
    layout_and_safety(payload)
    mark_of_the_web(payload)

    failed = [r for r in results if not r[1]]
    for name, ok, detail in results:
        print(f"{'PASS' if ok else 'FAIL'}  {name}  [{detail}]")
    print(f"\n{len(results) - len(failed)}/{len(results)} superati")
    return 1 if failed else 0


if __name__ == "__main__":
    sys.stdout.reconfigure(encoding="utf-8")
    sys.exit(main())
