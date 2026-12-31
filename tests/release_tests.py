"""Verifiche prima del tag, sulla versione installata dal vero setup.

    python -X utf8 tests\\release_tests.py [dist\\<versione>\\...-setup.exe]

Installa e disinstalla DeZippa per l'utente corrente: si ferma subito se e' gia' installato o registrato.
Con --installata prova soltanto l'estrazione (cifrati, annullamento, arresti) sulla versione gia'
installata, senza toccare installazione e associazioni.
Durante la prova compaiono finestre vere. Va eseguita in un terminale normale (non con registro virtualizzato).
"""
import ctypes
import os
import shutil
import subprocess
import sys
import time
import winreg
from ctypes import wintypes
from pathlib import Path

import gui_tests as g
import isolation_tests as iso
import run_prototype_tests as t

LOCAL = Path(os.environ["LOCALAPPDATA"])
INSTALL = LOCAL / "Programs" / "DeZippa"
ZIP_PASSWORD = "Riservata-123"  # 7-Zip non accetta lettere accentate nella password di uno ZIP
UNINSTALL = "Software\\Microsoft\\Windows\\CurrentVersion\\Uninstall\\DeZippa"
PROFILE_KEY = ("Software\\Classes\\Local Settings\\Software\\Microsoft\\Windows\\CurrentVersion\\"
               "AppContainer\\Storage\\ansofts.dezippa.worker")
PROFILE_FOLDER = LOCAL / "Packages" / "ansofts.dezippa.worker"


def profile():
    return (g.dump(PROFILE_KEY) is not None, PROFILE_FOLDER.exists())


def processes():
    """(pid, padre, nome) di ogni processo di DeZippa, compresi setup e disinstallatore."""
    found = []
    kernel32 = ctypes.WinDLL("kernel32")
    kernel32.CreateToolhelp32Snapshot.restype = wintypes.HANDLE
    snapshot = wintypes.HANDLE(kernel32.CreateToolhelp32Snapshot(2, 0))

    class Entry(ctypes.Structure):
        _fields_ = [("dwSize", wintypes.DWORD), ("cntUsage", wintypes.DWORD), ("pid", wintypes.DWORD),
                    ("heap", ctypes.c_size_t), ("module", wintypes.DWORD), ("threads", wintypes.DWORD),
                    ("parent", wintypes.DWORD), ("priority", wintypes.LONG), ("flags", wintypes.DWORD),
                    ("name", ctypes.c_wchar * 260)]

    entry = Entry(dwSize=ctypes.sizeof(Entry))
    more = kernel32.Process32FirstW(snapshot, ctypes.byref(entry))
    while more:
        name = entry.name.lower()
        if name.startswith(("dezippa", "uninstall.exe")):
            found.append((entry.pid, entry.parent, name))
        more = kernel32.Process32NextW(snapshot, ctypes.byref(entry))
    kernel32.CloseHandle(snapshot)
    return found


def quiet_processes(timeout=15):
    end = time.monotonic() + timeout
    while processes() and time.monotonic() < end:
        time.sleep(0.2)
    return processes()


def setup_run(setup):
    return subprocess.run([str(setup), "--quiet"], timeout=120).returncode


def installation_residue():
    return [s for s in (".new", ".old", ".trash") if Path(str(INSTALL) + s).exists()]


def shell_type(extension):
    """Il nome nella colonna Tipo di Explorer."""
    name = ctypes.create_unicode_buffer(1024)
    size = wintypes.DWORD(len(name))
    ctypes.windll.shlwapi.AssocQueryStringW(0, 3, extension, None, name, ctypes.byref(size))
    return name.value


def opens_with(extension, exe):
    """True se Windows, scelte dell'utente comprese, apre l'estensione con questo programma."""
    path = ctypes.create_unicode_buffer(1024)
    size = wintypes.DWORD(len(path))
    result = ctypes.windll.shlwapi.AssocQueryStringW(0, 2, extension, "open", path, ctypes.byref(size))
    return result == 0 and path.value.lower() == str(exe).lower()


def answer(app, password):
    """Scrive la password nella finestra aperta e attende che si chiuda."""
    dialog = app.wait("password")
    if not dialog:
        return False
    edit = g.user32.GetDlgItem(dialog, g.EDIT)
    g.user32.SendMessageW(edit, g.WM_SETTEXT, 0, ctypes.create_unicode_buffer(password))
    g.user32.PostMessageW(dialog, g.WM_COMMAND, g.IDOK, 0)
    return g.gone(dialog)


def encrypted(exe):
    source = t.fixture("cifrati")
    (source / "nascosto.txt").write_text("contenuto riservato")
    t.tool([t.SEVENZZ, "a", "-p" + ZIP_PASSWORD, "-mem=AES256", "aes.zip", "nascosto.txt"], source)
    t.tool([t.SEVENZZ, "a", "-mhe=on", "-p" + t.PASSWORD, "teste.7z", "nascosto.txt"], source)
    archives = [source / "aes.zip", source / "teste.7z"]
    if t.RAR.exists():
        t.tool([t.RAR, "a", "-ma5", "-hp" + t.PASSWORD, "rar5.rar", "nascosto.txt"], source)
        archives.append(source / "rar5.rar")
    for archive in archives:
        folder, copy = g.prepare(t, "cifrato-" + archive.suffix[1:], archive)
        app = g.App(t, copy, exe=exe)
        wrong = answer(app, "sbagliata")
        again = answer(app, ZIP_PASSWORD if archive.suffix == ".zip" else t.PASSWORD)
        code = app.finish()
        made = folder / "nascosto.txt"
        t.check("cifrato-" + archive.name, wrong and again and code == 0 and made.exists()
                and made.read_text() == "contenuto riservato" and not t.leftovers(folder), f"uscita={code}")
    folder, copy = g.prepare(t, "cifrato-rinuncia", archives[0])
    app = g.App(t, copy, exe=exe)
    dialog = app.wait("password")
    if dialog:
        g.user32.PostMessageW(dialog, g.WM_COMMAND, g.IDCANCEL, 0)
    code = app.finish()
    t.check("cifrato-password-annullata", bool(dialog) and code == 1 and g.others(folder, copy.name) == [],
            f"uscita={code}")


def interruptions(exe, big):
    folder, archive = g.prepare(t, "annulla", big)
    app = g.App(t, archive, exe=exe)
    window = app.wait("progress")
    if window:
        time.sleep(0.5)
        g.user32.PostMessageW(window, g.WM_COMMAND, g.IDCANCEL, 0)
    code = app.finish()
    t.check("annullamento", bool(window) and code == 1 and g.others(folder, archive.name) == [], f"uscita={code}")

    folder, archive = g.prepare(t, "crash-worker", big)
    app = g.App(t, archive, exe=exe)
    window = app.wait("progress")
    workers, end = [], time.monotonic() + 10
    while window and not workers and time.monotonic() < end:
        workers = [pid for pid, parent, name in processes()
                   if name == "dezippaworker.exe" and parent == app.process.pid]
    for pid in workers:
        os.kill(pid, 9)
    box = app.wait("message")
    shown = g.text(box, g.MESSAGE) if box else ""
    if box:
        g.user32.PostMessageW(box, g.WM_CLOSE, 0, 0)
    code = app.finish()
    t.check("crash-del-worker", bool(workers) and bool(box) and code not in (0, "bloccato")
            and g.others(folder, archive.name) == [], f"uscita={code} messaggio={shown!r}")

    folder, archive = g.prepare(t, "arresto", big)
    app = g.App(t, archive, exe=exe)
    window = app.wait("progress")
    time.sleep(0.5)
    app.process.kill()
    app.process.wait(30)
    partial = [n for n in g.others(folder, archive.name) if not n.startswith(".dezippa-")]
    t.check("arresto-forzato-nulla-pubblicato", bool(window) and not partial, str(partial))
    t.check("arresto-forzato-worker-terminato", not quiet_processes(), str(processes()))
    (folder / "dopo.txt").write_text("x")
    t.tool([t.SEVENZZ, "a", "dopo.zip", "dopo.txt"], folder)
    (folder / "dopo.txt").unlink()
    code = g.App(t, folder / "dopo.zip", exe=exe).finish()
    t.check("arresto-forzato-residuo-recuperato", code == 0 and not t.leftovers(folder), f"uscita={code}")


def report():
    for name, ok, detail in t.results:
        print(f"{'PASS' if ok else 'FAIL'}  {name}  [{detail}]")
    print(f"{sum(ok for _, ok, _ in t.results)}/{len(t.results)} superati")
    return 0 if all(ok for _, ok, _ in t.results) else 1


def installed_only():
    exe = INSTALL / "DeZippa.exe"
    if not exe.exists() or processes():
        print("DeZippa non e' installato, oppure e' in esecuzione: la prova non parte.")
        return 2
    t.WORK = t.ROOT / "build" / "release-tests"
    shutil.rmtree(t.WORK, ignore_errors=True)
    t.WORK.mkdir(parents=True)
    for name in ("DeZippa.exe", "DeZippaWorker.exe", "7z.dll"):
        print(f"{name} sha256 {t.sha(INSTALL / name)}")
    encrypted(exe)
    interruptions(exe, g.make_big(t.fixture("grandi") / "grande.zip", 1000))
    t.check("nessun-processo-residuo", not quiet_processes(), str(processes()))
    return report()


def main():
    if sys.argv[1:] == ["--installata"]:
        return installed_only()
    setup = Path(sys.argv[1]) if len(sys.argv) > 1 else next((t.ROOT / "dist").glob("*/*-setup.exe"))
    if (INSTALL.exists() or g.dump(UNINSTALL) is not None
            or g.value("Software\\RegisteredApplications", "DeZippa") is not None):
        print("DeZippa e' gia' installato o registrato: la prova non parte per non toccarlo.")
        return 2
    t.WORK = t.ROOT / "build" / "release-tests"
    shutil.rmtree(t.WORK, ignore_errors=True)
    t.WORK.mkdir(parents=True)
    before = g.snapshot()
    exe = INSTALL / "DeZippa.exe"
    print(f"setup: {setup.name} sha256 {t.sha(setup)}; profilo prima: {profile()}")

    try:
        code = setup_run(setup)
        files = ["DeZippa.exe", "DeZippaWorker.exe", "7z.dll", "uninstall.exe", "LICENSE.txt", "NOTICE.txt",
                 "README.txt", "THIRD-PARTY.md", "licenses\\LGPL-2.1.txt"]
        missing = [f for f in files if not (INSTALL / f).exists()]
        t.check("installazione-pulita", code == 0 and not missing and g.dump(UNINSTALL) is not None
                and not installation_residue(), f"uscita={code} mancanti={missing}")
        command = f'"{exe}" "%1"'
        wrong = [e for e in g.EXTENSIONS
                 if g.value(g.CLASSES + f"anSofts.DeZippa{e}\\shell\\open\\command") != command]
        t.check("associazioni-registrate", not wrong and g.snapshot()["scelte"] == before["scelte"], str(wrong))
        taken = [e for e in g.EXTENSIONS if g.value(g.CLASSES + e) != f"anSofts.DeZippa{e}"]
        named = [e for e in g.EXTENSIONS
                 if g.value(g.CLASSES + f"anSofts.DeZippa{e}") != f"DeZippa {e[1:].upper()} File"]
        t.check("estensioni-abbinate", not taken, str(taken))
        t.check("nome-del-tipo", not named, str(named))
        print("aperte da Windows con DeZippa: " + " ".join(e for e in g.EXTENSIONS if opens_with(e, exe)))
        print("colonna Tipo: " + "; ".join(f"{e}={shell_type(e)}" for e in g.EXTENSIONS))
        t.check("profilo-creato", profile() == (True, True), str(profile()))

        small = g.make_zip(t.fixture("piccoli") / "piccolo.zip", "ciao.txt", b"ciao")
        folder, archive = g.prepare(t, "apertura-dalla-shell", small)
        result = g.shell_open(archive, "anSofts.DeZippa.zip")
        t.check("apertura-dalla-shell", result == 0 and (folder / "ciao.txt").exists(), f"esito={result}")
        encrypted(exe)
        big = g.make_big(t.fixture("grandi") / "grande.zip", 1000)
        interruptions(exe, big)

        # Aggiornamento sopra l'installazione, prima con DeZippa aperto e poi chiuso.
        (INSTALL / "README.txt").write_text("alterato")
        folder, archive = g.prepare(t, "aperto", t.WORK / "fixtures" / "cifrati" / "aes.zip")
        app = g.App(t, archive, exe=exe)
        dialog = app.wait("password")
        code = setup_run(setup)
        t.check("aggiornamento-con-programma-aperto", bool(dialog) and code == 2 and not installation_residue()
                and (INSTALL / "README.txt").read_text() == "alterato", f"uscita={code}")
        if dialog:
            g.user32.PostMessageW(dialog, g.WM_COMMAND, g.IDCANCEL, 0)
        app.finish()
        quiet_processes()
        code = setup_run(setup)
        t.check("aggiornamento-sopra-installazione", code == 0 and not installation_residue()
                and (INSTALL / "README.txt").read_text() != "alterato", f"uscita={code}")
        folder, archive = g.prepare(t, "dopo-aggiornamento", small)
        t.check("estrazione-dopo-aggiornamento", g.App(t, archive, exe=exe).finish() == 0
                and (folder / "ciao.txt").exists(), "")
        t.check("nessun-processo-residuo", not quiet_processes(), str(processes()))
    finally:
        if (INSTALL / "uninstall.exe").exists():
            subprocess.run([str(INSTALL / "uninstall.exe"), "--uninstall", "--quiet"], timeout=60)
            end = time.monotonic() + 40
            temp = Path(os.environ["TEMP"])
            while time.monotonic() < end and (INSTALL.exists() or processes()
                                              or list(temp.glob("dezippa-uninstall-*.exe"))):
                time.sleep(0.5)
            after = g.snapshot()
            changed = [k for k in before if before[k] != after[k]]
            copies = [p.name for p in temp.glob("dezippa-uninstall-*.exe")]
            t.check("disinstallazione-completa", not INSTALL.exists() and not installation_residue()
                    and g.dump(UNINSTALL) is None and not copies, f"copie={copies}")
            t.check("associazioni-reversibili", not changed, str(changed))
            t.check("profilo-rimosso", profile() == (False, False), str(profile()))
            t.check("nessun-processo-dopo-disinstallazione", not processes(), str(processes()))

        code = report()
    return code


if __name__ == "__main__":
    sys.exit(main())
