"""Ciclo 1B: recupero dopo arresto forzato e limiti delle risorse.

Usato da run_prototype_tests.py, che passa il proprio modulo come `t`.
"""
import gzip
import os
import shutil
import subprocess
import time


def snapshot(folder):
    return {p.name for p in folder.iterdir()}


def junction(link, target):
    subprocess.run(["cmd", "/c", "mklink", "/J", str(link), str(target)], check=True, capture_output=True)


def killed_extraction(t, name):
    """Avvia un'estrazione lunga e la termina appena esistono file parziali."""
    folder = t.case(name)
    shutil.copy(t.WORK / "big.7z", folder / "big.7z")
    journal = t.WORK / "journal" / name
    for _ in range(20):
        p = subprocess.Popen([str(t.BIN / "dzproto.exe"), "--journal", str(journal), "--max-ratio", "0",
                              str(folder / "big.7z")], stdout=subprocess.PIPE)
        while p.poll() is None and not any(folder.glob(".dezippa-*/*")):
            time.sleep(0.001)
        p.kill()
        p.wait()
        if t.leftovers(folder):
            return folder, journal, folder / t.leftovers(folder)[0]
    raise RuntimeError("impossibile interrompere l'estrazione in tempo")


def recover(t, journal):
    p = subprocess.run([str(t.BIN / "dzproto.exe"), "--journal", str(journal), "--recover"], capture_output=True,
                       timeout=120)
    return p.stdout.decode().strip()


def crash_recovery(t):
    source = t.case("sorgente-grande")
    for i in range(4):
        (source / f"g{i}.bin").write_bytes(bytes(100_000_000))
    t.tool([t.SEVENZZ, "a", "-mx1", t.WORK / "big.7z", "g*.bin"], source)
    shutil.rmtree(source)

    name = "recupero-semplice"
    folder, journal, staging = killed_extraction(t, name)
    published = any(folder.glob("big*/")) or any(folder.glob("g*.bin"))
    out = recover(t, journal)
    ok = not published and "cleaned=1" in out and snapshot(folder) == {"big.7z"} and not list(journal.iterdir())
    t.check(name, ok, f"{out} {snapshot(folder)}")

    name = "recupero-al-successivo-avvio"
    folder, journal, staging = killed_extraction(t, name)
    shutil.copy(t.WORK / "fixtures" / "zip-deflate" / "a.zip", folder / "a.zip")
    r = t.run(folder / "a.zip", extra=("--journal", str(journal)))
    t.check(name, r["status"] == "ok" and not t.leftovers(folder), f"{r['status']} {snapshot(folder)}")

    name = "recupero-conserva-dati-estranei"
    folder, journal, staging = killed_extraction(t, name)
    outside = t.case(name + "-fuori")
    (outside / "sentinella.txt").write_text("resta")
    (outside / "vittima.txt").write_text("resta")
    (staging / "estraneo.txt").write_text("mio")
    (staging / "cartella-mia").mkdir()
    (staging / "cartella-mia" / "dati.txt").write_text("mio")
    junction(staging / "junction", outside)
    os.link(outside / "vittima.txt", staging / "hardlink.txt")
    # Un file nostro sostituito da uno altrui con lo stesso nome.
    ours = next(p for p in staging.iterdir() if p.suffix == ".bin")
    ours.unlink()
    ours.write_text("sostituto")
    out = recover(t, journal)
    kept = sorted(p.name for p in staging.iterdir())
    ok = ("kept=1" in out and kept == sorted(["estraneo.txt", "cartella-mia", "junction", "hardlink.txt", ours.name])
          and (outside / "sentinella.txt").exists() and (outside / "vittima.txt").read_text() == "resta"
          and ours.read_text() == "sostituto" and (staging / "cartella-mia" / "dati.txt").exists())
    t.check(name, ok, f"{out} {kept}")
    os.rmdir(staging / "junction")

    name = "recupero-cartella-sostituita-da-junction"
    folder, journal, staging = killed_extraction(t, name)
    victim = t.case(name + "-vittima")
    (victim / "dati.txt").write_text("resta")
    staging.rename(folder / "spostata")
    junction(staging, victim)
    out = recover(t, journal)
    t.check(name, (victim / "dati.txt").read_text() == "resta" and "cleaned=0" in out, out)
    os.rmdir(staging)

    name = "recupero-cartella-sostituita-da-un-altra"
    folder, journal, staging = killed_extraction(t, name)
    staging.rename(folder / "spostata")
    staging.mkdir()
    (staging / "g0.bin").write_text("non mio")
    out = recover(t, journal)
    t.check(name, (staging / "g0.bin").read_text() == "non mio" and "kept=1" in out, out)

    name = "recupero-file-in-uso"
    folder, journal, staging = killed_extraction(t, name)
    victim = next(p for p in staging.iterdir())
    with open(victim, "rb"):
        first = recover(t, journal)
    second = recover(t, journal)
    t.check(name, "busy=1" in first and "cleaned=1" in second and not t.leftovers(folder), f"{first} / {second}")

    name = "recupero-non-tocca-estrazioni-in-corso"
    folder = t.case(name)
    shutil.copy(t.WORK / "big.7z", folder / "big.7z")
    journal = t.WORK / "journal" / name
    p = subprocess.Popen([str(t.BIN / "dzproto.exe"), "--journal", str(journal), "--max-ratio", "0",
                          str(folder / "big.7z")], stdout=subprocess.PIPE)
    while p.poll() is None and not t.leftovers(folder):
        time.sleep(0.001)
    out = recover(t, journal)
    code = p.wait(timeout=120)
    ok = code == 0 and "busy=1" in out and not t.leftovers(folder) and not list(journal.iterdir())
    t.check(name, ok, out)

    name = "registro-manomesso"
    journal = t.WORK / "journal" / name
    journal.mkdir(parents=True)
    target = t.case(name)
    (target / "dati.txt").write_text("resta")

    def text(s):
        return len(s).to_bytes(2, "little") + s.encode("utf-16-le")

    bad_names = [os.pardir, "dati.txt", os.path.join(".dezippa-x", os.pardir, os.pardir), ""]
    for i, staging_name in enumerate(bad_names):
        (journal / f"{i}.dzj").write_bytes(b"DZJ1" + text(str(target)) + text(staging_name) + bytes(48))
    (journal / "troncato.dzj").write_bytes(b"DZJ1\xff\xff")
    (journal / "spazzatura.dzj").write_bytes(os.urandom(500))
    recover(t, journal)
    t.check(name, (target / "dati.txt").read_text() == "resta" and not list(journal.iterdir()))

    (t.WORK / "big.7z").unlink()
    for folder in (t.WORK / "case").glob("recupero-*"):
        shutil.rmtree(folder, ignore_errors=True)


def resource_limits(t):
    # Bomba: 200 MB di zeri in pochi KB. Soglie abbassate per non scrivere gigabyte.
    bomb = t.fixture("bomba")
    (bomb / "z.bin").write_bytes(bytes(200_000_000))
    t.tool([t.SEVENZZ, "a", bomb / "b.7z", "z.bin"], bomb)
    t.tool([t.SEVENZZ, "a", "-tbzip2", bomb / "z.bin.bz2", "z.bin"], bomb)
    (bomb / "z.bin").unlink()
    low = ("--ratio-floor", "10000000")
    t.expect_status("rapporto-espansione-7z", bomb / "b.7z", "ratio-exceeded", extra=low)
    t.expect_status("rapporto-espansione-flusso", bomb / "z.bin.bz2", "ratio-exceeded", extra=low)
    t.expect_status("limite-assoluto-senza-rapporto", bomb / "b.7z", "limit-exceeded",
                    extra=("--max-ratio", "0", "--max-bytes", "1000000"))
    for label, extra in [("rapporto-sotto-soglia", ()), ("rapporto-disattivato", (*low, "--max-ratio", "0"))]:
        folder = t.case(label)
        shutil.copy(bomb / "b.7z", folder / "b.7z")
        r = t.run(folder / "b.7z", extra=extra)
        t.check(label, r["status"] == "ok", r["status"])

    # Disco pieno: non si riempie il disco vero, si alza la riserva da lasciare libera.
    zipped = t.WORK / "fixtures" / "zip-deflate" / "a.zip"
    free = shutil.disk_usage(t.WORK).free
    t.expect_status("disco-pieno-prima", zipped, "disk-full", extra=("--min-free", str(free * 2)))
    t.expect_status("disco-pieno-dimensione-dichiarata", bomb / "b.7z", "disk-full",
                    extra=("--min-free", str(free - 50_000_000)))
    # Prova di integrazione sul disco vero, a richiesta (DZ_INTEGRATION=1): dipende dallo spazio libero del
    # momento, che altri processi possono far variare. La stessa condizione e' provata in modo deterministico
    # in unit_test.cpp (disco-pieno-durante-la-scrittura).
    if os.environ.get("DZ_INTEGRATION"):
        big = t.fixture("disco-durante")
        with gzip.open(big / "z.bin.gz", "wb", compresslevel=1) as g:  # flusso: dimensione non nota in anticipo
            for _ in range(1500):
                g.write(bytes(1_000_000))
        free = shutil.disk_usage(t.WORK).free
        t.expect_status("integrazione-disco-pieno-durante", big / "z.bin.gz", "disk-full",
                        extra=("--min-free", str(free - 500_000_000), "--max-ratio", "0"))
    else:
        print("NON ESEGUITA  integrazione-disco-pieno-durante: impostare DZ_INTEGRATION=1")

    t.expect_status("limite-voci", zipped, "limit-exceeded", extra=("--max-entries", "3"))
