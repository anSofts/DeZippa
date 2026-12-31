"""Ciclo 1C: che cosa puo' fare un worker compromesso.

Il worker sonda (dz_probe_worker) viene avviato dallo stesso lanciatore di quello vero.
Eseguito da solo, stampa anche tutte le righe della sonda.
"""
import ctypes
import io
import os
import random
import shutil
import socket
import subprocess
import tarfile
import time
import zipfile
from ctypes import wintypes


def sandbox(t, archive, journal, worker="dz_probe_worker.exe", extra=()):
    p = subprocess.run([str(t.BIN / "dz_sandbox_test.exe"), str(t.BIN / worker), str(archive), str(journal), *extra],
                       capture_output=True, timeout=120)
    lines = p.stdout.decode("utf-8", "replace").splitlines()
    fields = dict(line.split(" ", 1) for line in lines if line.startswith(("status ", "launch-error ")))
    return int(fields.get("status", -1)), int(fields.get("launch-error", -1)), lines


def probe(t, verbose=False):
    folder = t.case("isolamento")
    outside = t.case("isolamento-fuori")
    (folder / "vicino.txt").write_text("file accanto all'archivio")
    (folder / "segreto.txt").write_text("segreto")
    (outside / "documento.txt").write_text("documento dell'utente")
    env = os.environ
    windows = env["SystemRoot"]
    server = socket.socket()
    server.bind(("127.0.0.1", 0))
    server.listen()
    targets = {
        "leggi": [folder / "vicino.txt", folder / "segreto.txt", outside / "documento.txt", t.BIN / "dzproto.exe",
                  t.ROOT / "README.md"],
        "elenca": [folder, env["USERPROFILE"], env["USERPROFILE"] + r"\Documents", env["APPDATA"],
                   env["LOCALAPPDATA"], env["TEMP"]],
        "scrivi": [folder, outside, t.BIN, env["TEMP"], env["USERPROFILE"], env["APPDATA"], env["LOCALAPPDATA"],
                   env["PUBLIC"], env["ProgramData"], windows, windows + r"\Temp", windows + r"\System32"],
        "modifica": [folder / "vicino.txt", folder / "probe.zip", t.BIN / "dz_probe_worker.exe", t.BIN / "7z.dll"],
        "rete": [f"127.0.0.1:{server.getsockname()[1]}", "192.0.2.1:9"],  # 192.0.2.0/24: indirizzi di esempio
    }
    body = "".join(f"{key}={value}\n" for key, values in targets.items() for value in values)
    (folder / "probe.zip").write_bytes(b"PK\x03\x04\n" + body.encode("utf-8"))
    status, error, lines = sandbox(t, folder / "probe.zip", t.WORK / "journal",
                                   extra=(str(folder / "segreto.txt"),))
    server.close()
    if verbose:
        print("\n".join(lines))
    info = [x[5:] for x in lines if x.startswith("info ")]
    denied = [x[7:] for x in lines if x.startswith("negato ")]
    allowed = [x[9:] for x in lines if x.startswith("PERMESSO ")]
    t.check("isolamento-avvio", status == 0 and error == 0, f"status {status}, errore di avvio {error}")
    t.check("isolamento-appcontainer-senza-capability",
            "appcontainer=si" in info and "capability=0" in info, str(info[:3]))
    expected = sum(len(v) for v in targets.values()) + 2 + 1 + 1 + 3 + 2 + 3 + 1 + 1
    t.check("isolamento-nessun-permesso", not allowed and len(denied) == expected,
            f"{len(denied)}/{expected} negati; permessi: {allowed}")

    # Controllo positivo: la sonda sa riconoscere cio' che e' leggibile. E' il residuo dell'AppContainer.
    folder = t.case("isolamento-residuo")
    readable = [windows + r"\win.ini", windows + r"\System32\kernel32.dll"]
    listable = [env["ProgramFiles"], windows]
    body = "".join(f"leggi={p}\n" for p in readable) + "".join(f"elenca={p}\n" for p in listable)
    (folder / "probe.zip").write_bytes(b"PK\x03\x04\n" + body.encode("utf-8"))
    status, error, lines = sandbox(t, folder / "probe.zip", t.WORK / "journal")
    allowed = [x[9:] for x in lines if x.startswith("PERMESSO ")]
    print("OSSERVATO  leggibile dal worker: " + "; ".join(a.split(" ", 1)[1] for a in allowed))
    t.check("isolamento-controllo-positivo", len(allowed) >= 1, str(allowed))


# Esiti numerici di dz::Status usati qui.
OK, CORRUPT, UNSAFE, LIMIT, WORKER_FAILED, UNAVAILABLE = 0, 5, 7, 8, 12, 13


class Entry32(ctypes.Structure):
    _fields_ = [("size", wintypes.DWORD), ("usage", wintypes.DWORD), ("pid", wintypes.DWORD),
                ("heap", ctypes.c_size_t), ("module", wintypes.DWORD), ("threads", wintypes.DWORD),
                ("parent", wintypes.DWORD), ("priority", wintypes.LONG), ("flags", wintypes.DWORD),
                ("name", ctypes.c_wchar * 260)]


class Module32(ctypes.Structure):
    _fields_ = [("size", wintypes.DWORD), ("id", wintypes.DWORD), ("pid", wintypes.DWORD),
                ("global_count", wintypes.DWORD), ("count", wintypes.DWORD), ("base", ctypes.c_void_p),
                ("base_size", wintypes.DWORD), ("handle", wintypes.HMODULE), ("name", ctypes.c_wchar * 256),
                ("path", ctypes.c_wchar * 260)]


kernel32 = ctypes.WinDLL("kernel32", use_last_error=True)
kernel32.CreateToolhelp32Snapshot.restype = wintypes.HANDLE
kernel32.OpenProcess.restype = wintypes.HANDLE


def snapshot(flags, pid, structure, first, following):
    handle = kernel32.CreateToolhelp32Snapshot(flags, pid)
    item = structure()
    item.size = ctypes.sizeof(item)
    items = []
    ok = getattr(kernel32, first)(wintypes.HANDLE(handle), ctypes.byref(item))
    while ok:
        items.append((item.pid, getattr(item, "parent", 0), item.name))
        ok = getattr(kernel32, following)(wintypes.HANDLE(handle), ctypes.byref(item))
    kernel32.CloseHandle(wintypes.HANDLE(handle))
    return items


def workers_of(pid):
    return [p for p, parent, name in snapshot(2, 0, Entry32, "Process32FirstW", "Process32NextW")
            if parent == pid and name.lower() == "dezippaworker.exe"]


def modules_of(pid):
    return [name.lower() for _, _, name in snapshot(0x18, pid, Module32, "Module32FirstW", "Module32NextW")]


def running(pid):
    handle = kernel32.OpenProcess(0x00100000, False, pid)  # SYNCHRONIZE
    if not handle:
        return False
    alive = kernel32.WaitForSingleObject(wintypes.HANDLE(handle), 3000) != 0
    kernel32.CloseHandle(wintypes.HANDLE(handle))
    return alive


def hostile(t):
    """Ogni comportamento scorretto deve annullare l'estrazione senza lasciare residui."""
    modes = {name: WORKER_FAILED for name in (
        "data-before-entry", "end-before-entry", "nested-entry", "data-on-directory", "empty-data",
        "oversized-data", "oversized-entry", "unknown-type", "parent-type", "truncated-entry", "bad-kind",
        "double-expect", "done-while-open", "forged-status", "half-then-exit", "half-then-hang", "silent",
        "flood-volumes", "forged-cancel", "forged-access", "forged-diskfull", "trickle")}
    modes.update({"size-long": CORRUPT, "size-short": CORRUPT})
    modes.update({"escape": UNSAFE, "spin": LIMIT, "other-file": OK, "other-folder": OK})
    for mode, wanted in modes.items():
        folder = t.case("ostile-" + mode)
        (folder / "segreto.txt").write_text("segreto")
        (folder / f"{mode}.zip").write_bytes(b"PK\x03\x04")
        journal = t.WORK / "journal" / ("ostile-" + mode)
        timeout, cpu = ("60000", "2") if mode == "spin" else ("2000", "600")
        start = time.monotonic()
        status, _, lines = sandbox(t, folder / f"{mode}.zip", journal,
                                   extra=(str(folder / "segreto.txt"), timeout, cpu))
        seconds = time.monotonic() - start
        names = sorted(p.name for p in folder.iterdir())
        ok = (status == wanted and names == sorted(["segreto.txt", f"{mode}.zip"]) and not list(journal.iterdir())
              and seconds < 30 and not any(x.startswith("PERMESSO") for x in lines))
        t.check("ostile-" + mode, ok, f"esito {status}, {seconds:.1f} s, file {names}")

    # Annullamento di un worker che non risponde piu': subito, senza attendere il limite di silenzio.
    folder = t.case("ostile-annullamento")
    (folder / "half-then-hang.zip").write_bytes(b"PK\x03\x04")
    journal = t.WORK / "journal" / "ostile-annullamento"
    start = time.monotonic()
    status, _, _ = sandbox(t, folder / "half-then-hang.zip", journal, extra=("-", "60000", "600", "800"))
    seconds = time.monotonic() - start
    time.sleep(0.5)
    left = [p for p, _, name in snapshot(2, 0, Entry32, "Process32FirstW", "Process32NextW")
            if name.lower() == "dz_probe_worker.exe"]
    t.check("watchdog-annullamento", status == 1 and seconds < 10 and not left
            and [p.name for p in folder.iterdir()] == ["half-then-hang.zip"], f"{status} {seconds:.1f}s {left}")

    folder = t.case("ostile-worker-assente")
    (folder / "a.zip").write_bytes(b"PK\x03\x04")
    status, error, _ = sandbox(t, folder / "a.zip", t.WORK / "journal", worker="non-esiste.exe")
    t.check("worker-assente-nessuna-alternativa", status == UNAVAILABLE and error != 0, f"{status} {error}")


def lifecycle(t):
    source = t.case("isolamento-sorgente")
    for i in range(3):
        (source / f"g{i}.bin").write_bytes(bytes(100_000_000))
    big = t.WORK / "isolamento-big.7z"
    t.tool([t.SEVENZZ, "a", "-mx1", big, "g*.bin"], source)
    shutil.rmtree(source)

    def start(name, *extra):
        folder = t.case(name)
        shutil.copy(big, folder / "big.7z")
        journal = t.WORK / "journal" / name
        p = subprocess.Popen([str(t.BIN / "dzproto.exe"), "--journal", str(journal), "--max-ratio", "0", *extra,
                              str(folder / "big.7z")], stdout=subprocess.PIPE)
        return folder, journal, p

    def wait_writing(folder, p):
        while p.poll() is None and not any(folder.glob(".dezippa-*/*")):
            time.sleep(0.002)

    folder, journal, p = start("decoder-solo-nel-worker")
    wait_writing(folder, p)
    parent, workers = modules_of(p.pid), workers_of(p.pid)
    child = modules_of(workers[0]) if workers else []
    p.communicate(timeout=120)
    t.check("decoder-solo-nel-worker", "dzproto.exe" in parent and "7z.dll" not in parent and "7z.dll" in child
            and p.returncode == 0, f"padre {len(parent)} moduli, worker {len(child)} moduli, exit {p.returncode}")

    folder, journal, p = start("annullamento", "--cancel-after", "150")
    out = p.communicate(timeout=60)[0].decode()
    t.check("annullamento", "status cancelled" in out and {x.name for x in folder.iterdir()} == {"big.7z"}
            and not list(journal.iterdir()), out.strip().splitlines()[-1])

    folder, journal, p = start("worker-ucciso")
    wait_writing(folder, p)
    workers = workers_of(p.pid)
    for pid in workers:
        handle = kernel32.OpenProcess(1, False, pid)  # PROCESS_TERMINATE: solo il figlio appena avviato
        kernel32.TerminateProcess(wintypes.HANDLE(handle), 9)
        kernel32.CloseHandle(wintypes.HANDLE(handle))
    out = p.communicate(timeout=60)[0].decode()
    t.check("worker-ucciso", len(workers) == 1 and "status worker-failed" in out
            and {x.name for x in folder.iterdir()} == {"big.7z"} and not list(journal.iterdir()),
            out.strip().splitlines()[-1])

    folder, journal, p = start("padre-ucciso")
    wait_writing(folder, p)
    workers = workers_of(p.pid)
    p.kill()
    p.wait()
    survived = [pid for pid in workers if running(pid)]
    published = [x.name for x in folder.iterdir() if x.name != "big.7z" and not x.name.startswith(".dezippa-")]
    subprocess.run([str(t.BIN / "dzproto.exe"), "--journal", str(journal), "--recover"], capture_output=True)
    t.check("padre-ucciso", len(workers) == 1 and not survived and not published
            and {x.name for x in folder.iterdir()} == {"big.7z"},
            f"worker {workers}, sopravvissuti {survived}, pubblicati {published}")
    big.unlink()
    for name in ("decoder-solo-nel-worker", "annullamento", "worker-ucciso", "padre-ucciso"):
        shutil.rmtree(t.WORK / "case" / name, ignore_errors=True)


def split_ratio(t):
    """Il rapporto di un TAR compresso diviso conta tutti i volumi che il padre ha aperto."""
    folder = t.fixture("tar-gz-volumi")
    data = io.BytesIO()
    with tarfile.open(fileobj=data, mode="w:gz") as tar:
        for name, content in (("casuale.bin", random.Random(2).randbytes(1_000_000)), ("zeri.bin", bytes(50_000_000))):
            info = tarfile.TarInfo(name)
            info.size = len(content)
            tar.addfile(info, io.BytesIO(content))
    packed = data.getvalue()
    for n, at in enumerate(range(0, len(packed), 200_000), 1):
        (folder / f"a.tar.gz.{n:03}").write_bytes(packed[at:at + 200_000])
    volumes = sorted(folder.iterdir())
    total = 51_000_000 / len(packed)
    first = 51_000_000 / 200_000
    for label, ratio, wanted in (("tar-gz-volumi-rapporto-totale", int((total + first) / 2), "ok"),
                                 ("tar-gz-volumi-rapporto-superato", int(total / 2), "ratio-exceeded")):
        target = t.case(label)
        for volume in volumes:
            shutil.copy(volume, target / volume.name)
        r = t.run(target / volumes[0].name, extra=("--ratio-floor", "10000000", "--max-ratio", str(ratio)))
        t.check(label, r["status"] == wanted,
                f"{r['status']}: {len(volumes)} volumi, rapporto totale {total:.0f}, sul primo {first:.0f}, soglia {ratio}")


def decoder_and_permissions(t):
    """DLL assente o non valida, e permessi che non si possono modificare."""
    def app(label):
        folder = t.fixture("app-" + label)
        for name in ("dzproto.exe", "DeZippaWorker.exe", "7z.dll"):
            shutil.copy(t.BIN / name, folder / name)
        for runtime in t.BIN.glob("clang_rt.*.dll"):
            shutil.copy(runtime, folder / runtime.name)
        return folder

    def attempt(label, folder):
        target = t.case(label)
        with zipfile.ZipFile(target / "a.zip", "w") as z:
            z.writestr("ciao.txt", "ciao")
        r = t.run(target / "a.zip", exe=folder / "dzproto.exe")
        return r["status"], sorted(p.name for p in target.iterdir())

    for label, content in (("dll-assente", None), ("dll-non-valida", b"MZ non e' una libreria")):
        folder = app(label)
        (folder / "7z.dll").unlink()
        if content:
            (folder / "7z.dll").write_bytes(content)
        status, files = attempt(label, folder)
        t.check(label, status == "decoder-unavailable" and files == ["a.zip"], f"{status} {files}")

    # DACL che il proprietario non puo' cambiare (S-1-3-4 senza WRITE_DAC), con e senza l'accesso gia' concesso.
    who = os.environ["USERDOMAIN"] + "\\" + os.environ["USERNAME"]
    for label, extra, wanted in (("acl-non-modificabile", [], "isolation-unavailable"),
                                 ("acl-gia-sufficiente", ["*S-1-15-2-1:(RX)"], "ok")):
        folder = app(label)
        for file in folder.iterdir():
            grants = [f"{who}:(RX,D)", "*S-1-3-4:(RX,D)", *extra]
            subprocess.run(["icacls", str(file), "/inheritance:r", "/grant:r", *grants], check=True,
                           capture_output=True)

        def acl():
            return [subprocess.run(["icacls", str(f)], capture_output=True).stdout for f in sorted(folder.iterdir())]

        before = acl()
        status, files = attempt(label, folder)
        expected = ["a.zip", "ciao.txt"] if wanted == "ok" else ["a.zip"]
        t.check(label, status == wanted and files == expected and acl() == before,
                f"{status} {files} permessi invariati={acl() == before}")
        shutil.rmtree(folder)


def linked_volumes(t):
    """Un volume successivo che e' un collegamento fisico a un altro file non viene letto."""
    source = t.fixture("volumi-collegati")
    (source / "d.bin").write_bytes(random.Random(9).randbytes(250_000))
    t.tool([t.SEVENZZ, "a", "-v100k", "v.7z", "d.bin"], source)
    volumes = sorted(source.glob("v.7z.*"))
    for label, linked, wanted in (("volumi-ordinari", None, "ok"),
                                  ("volume-collegato-fisicamente", volumes[1].name, "missing-volume")):
        folder = t.case(label)
        for volume in volumes:
            if volume.name == linked:
                private = t.fixture(label + "-altrove") / "privato.bin"
                shutil.copy(volume, private)
                os.link(private, folder / volume.name)
            else:
                shutil.copy(volume, folder / volume.name)
        r = t.run(folder / volumes[0].name)
        extracted = (folder / "d.bin").exists()
        t.check(label, len(volumes) > 2 and r["status"] == wanted and extracted == (wanted == "ok")
                and not t.leftovers(folder), r["status"])


def cloud_files(t):
    """Archivio e volumi solo online: segnaposto veri, riempiti da un fornitore di prova."""
    source = t.fixture("cloud-originali")
    data = random.Random(11).randbytes(250_000)
    work = t.fixture("cloud-dati")
    (work / "d.bin").write_bytes(data)
    t.tool([t.SEVENZZ, "a", "-v100k", source / "v.7z", "d.bin"], work)
    for label, first, originals in (("cloud-volumi", "v.7z.001", source),):
        root = t.fixture(label)
        p = subprocess.run([str(t.BIN / "dz_cloud_test.exe"), str(t.BIN / "dzproto.exe"), str(originals), str(root), first],
                           capture_output=True, timeout=180)
        output = p.stdout.decode("utf-8", "replace").strip()
        if p.returncode == 3:
            print(f"NON VERIFICATO  {label}: {output}")
            continue
        made = root / "d.bin"
        t.check(label, p.returncode == 0 and made.exists() and made.read_bytes() == data,
                output.splitlines()[-1] if output else f"exit {p.returncode}")


def simultaneous_launches(t):
    """Avvii contemporanei del worker: la preparazione del profilo non deve disturbarsi."""
    folder = t.case("avvii-contemporanei")
    with zipfile.ZipFile(folder / "a.zip", "w") as z:
        z.writestr("ciao.txt", "ciao")
    command = [str(t.BIN / "dzproto.exe"), "--journal", str(t.WORK / "journal" / "contemporanei"), str(folder / "a.zip")]
    failures = []
    for _ in range(60):
        running_ = [subprocess.Popen(command, stdout=subprocess.PIPE) for _ in range(4)]
        for p in running_:
            out = p.communicate(timeout=60)[0].decode()
            if p.returncode:
                failures.append(out.strip().replace("\r\n", " "))
        for made in folder.glob("ciao*"):
            made.unlink()
    t.check("avvii-contemporanei", not failures, f"240 avvii, falliti {len(failures)}: {failures[:2]}")


def run(t):
    linked_volumes(t)
    cloud_files(t)
    simultaneous_launches(t)
    probe(t)
    hostile(t)
    decoder_and_permissions(t)
    lifecycle(t)
    split_ratio(t)

if __name__ == "__main__":
    import shutil
    import sys

    import run_prototype_tests as suite

    shutil.rmtree("\\\\?\\" + str(suite.WORK), ignore_errors=True)
    suite.WORK.mkdir(parents=True)
    suite.make_payload()
    run(suite)
    for name, ok, detail in suite.results:
        print("PASS" if ok else "FAIL", name, detail)
    sys.exit(0 if all(ok for _, ok, _ in suite.results) else 1)
