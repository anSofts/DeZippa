"""Percorsi UNC (SMB): la condivisione amministrativa di questo stesso computer, sulle sole cartelle di prova.

Non e' un server di rete vero: stesso computer, stesso NTFS, stesso SMB di Windows. Se la condivisione
non e' accessibile la prova si dichiara non verificata e non fallisce. Nessun disco viene riempito.

    python -X utf8 tests\\unc_tests.py          (dopo build.ps1 e build-7zip.ps1)
"""
import os
import shutil
import subprocess
import sys
import time
import zipfile
from pathlib import Path


def unc(path):
    drive, rest = os.path.splitdrive(str(Path(path).resolve()))
    return Path("\\\\localhost\\" + drive[0] + "$" + rest)


def zip_at(path, entries, method=zipfile.ZIP_STORED):
    with zipfile.ZipFile(path, "w", method) as z:
        for name, data in entries:
            z.writestr(name, data)


def names(folder):
    return sorted(p.name for p in folder.iterdir())


def run(t):
    local = t.fixture("unc")
    share = unc(local)
    if not share.is_dir():
        print("NON VERIFICATO  unc: la condivisione amministrativa locale non e' accessibile")
        return

    def case(name, entries, archive="a.zip"):
        (local / name).mkdir()
        zip_at(local / name / archive, entries)
        return share / name, share / name / archive

    folder, archive = case("singolo", [("uno.txt", "contenuto")])
    r = t.run(archive)
    t.check("unc-file-singolo", r["status"] == "ok" and r.get("output", "").startswith("\\\\localhost\\")
            and (folder / "uno.txt").read_text() == "contenuto" and names(folder) == ["a.zip", "uno.txt"],
            f"{r['status']} {r.get('output')}")
    r = t.run(archive)
    t.check("unc-collisione", r["status"] == "ok" and names(folder) == ["a.zip", "uno 2.txt", "uno.txt"],
            str(names(folder)))

    folder, archive = case("cartella", [("uno.txt", "1"), ("d/due è 日本.txt", "2")], "Pacco è 日本.zip")
    r = t.run(archive)
    t.check("unc-piu-elementi-unicode", r["status"] == "ok"
            and (folder / "Pacco è 日本" / "d" / "due è 日本.txt").read_text() == "2" and not t.leftovers(folder),
            f"{r['status']} {names(folder)}")

    deep = "/".join(["cartella-con-un-nome-abbastanza-lungo"] * 8) + "/file.txt"
    folder, archive = case("lungo", [(deep, "lungo")])
    r = t.run(archive)
    long_target = "\\\\?\\" + str(local / "lungo" / deep.replace("/", "\\"))
    t.check("unc-percorso-lungo", r["status"] == "ok" and os.path.isfile(long_target) and len(long_target) > 300,
            f"{r['status']} {len(long_target)}")

    folder, archive = case("marchio", [("uno.txt", "1")])
    zone = "[ZoneTransfer]\r\nZoneId=3\r\n"
    with open(str(local / "marchio" / "a.zip") + ":Zone.Identifier", "w", newline="") as s:
        s.write(zone)
    r = t.run(archive)
    try:
        with open(str(local / "marchio" / "uno.txt") + ":Zone.Identifier", newline="") as s:
            got = s.read()
    except OSError:
        got = ""
    t.check("unc-mark-of-the-web", r["status"] == "ok" and got == zone, f"{r['status']} marchio={got!r}")

    folder, archive = case("fuga", [("prima.txt", "ok"), ("../evaso.txt", "no")])
    r = t.run(archive)
    t.check("unc-zip-slip", r["status"] == "unsafe-entry" and names(folder) == ["a.zip"]
            and not (local / "evaso.txt").exists(), f"{r['status']} {names(folder)}")

    (local / "rotto").mkdir()
    zip_at(local / "rotto" / "a.zip", [("uno.bin", os.urandom(1 << 20))])
    data = (local / "rotto" / "a.zip").read_bytes()
    (local / "rotto" / "a.zip").write_bytes(data[:len(data) // 2])
    r = t.run(share / "rotto" / "a.zip")
    t.check("unc-troncato-nulla-resta", r["status"] == "corrupt" and names(local / "rotto") == ["a.zip"],
            f"{r['status']} {names(local / 'rotto')}")

    folder, archive = case("negato", [("uno.txt", "1")])
    who = os.environ["USERDOMAIN"] + "\\" + os.environ["USERNAME"]
    subprocess.run(["icacls", str(local / "negato"), "/deny", f"{who}:(AD,WD)"], check=True, capture_output=True)
    try:
        r = t.run(archive)
        t.check("unc-sola-lettura", r["status"] == "access-denied" and names(folder) == ["a.zip"],
                f"{r['status']} {names(folder)}")
    finally:
        subprocess.run(["icacls", str(local / "negato"), "/remove:d", who], check=True, capture_output=True)

    folder, archive = case("spazio", [("uno.txt", "1")])
    r = t.run(archive, extra=("--min-free", str(1 << 62)))
    t.check("unc-spazio-insufficiente", r["status"] == "disk-full" and names(folder) == ["a.zip"],
            f"{r['status']} (riserva richiesta enorme: nessun disco riempito)")

    # Processo ucciso a meta': nulla di pubblicato, e il residuo si recupera alla volta dopo.
    (local / "interrotto").mkdir()
    zip_at(local / "interrotto" / "a.zip", [("grande.bin", bytes(600_000_000))], zipfile.ZIP_DEFLATED)
    journal = t.WORK / "unc-journal"
    process = subprocess.Popen([str(t.BIN / "dzproto.exe"), "--journal", str(journal), "--max-ratio", "0",
                                str(share / "interrotto" / "a.zip")], stdout=subprocess.PIPE)
    end = time.monotonic() + 30
    while not t.leftovers(local / "interrotto") and time.monotonic() < end and process.poll() is None:
        time.sleep(0.01)
    time.sleep(0.2)
    process.kill()
    process.wait()
    partial = t.leftovers(local / "interrotto")
    t.check("unc-arresto-nulla-pubblicato", bool(partial) and not (local / "interrotto" / "grande.bin").exists(),
            str(names(local / "interrotto")))
    time.sleep(2)  # il server SMB chiude gli handle del processo terminato
    out = subprocess.run([str(t.BIN / "dzproto.exe"), "--journal", str(journal), "--recover"], capture_output=True)
    t.check("unc-arresto-residuo-recuperato", not t.leftovers(local / "interrotto"),
            out.stdout.decode(errors="replace").strip())
    (local / "interrotto" / "a.zip").unlink()


if __name__ == "__main__":
    sys.stdout.reconfigure(encoding="utf-8")
    import run_prototype_tests as t
    if t.WORK.exists():
        shutil.rmtree("\\\\?\\" + str(t.WORK))
    t.WORK.mkdir(parents=True)
    run(t)
    for name, ok, detail in t.results:
        print(f"{'PASS' if ok else 'FAIL'}  {name}  [{detail}]")
    sys.exit(0 if all(ok for _, ok, _ in t.results) else 1)
