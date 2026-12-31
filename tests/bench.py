"""Confronta questa build con una di riferimento (per il 2B: il ciclo 2, commit 3720311).

Uso: python -X utf8 tests/bench.py CARTELLA_BIN_DI_RIFERIMENTO [--quick] [NOME_ARCHIVIO...]
Le due versioni si alternano, nell'ordine scambiato a ogni giro. Si riportano mediana e
scarto interquartile. "Primo avvio": copia mai eseguita dei binari (permessi da concedere,
file mai visto dall'antivirus); non e' una cache fredda, che senza riavvio non si ottiene.
Antivirus, mitigazioni e isolamento restano attivi.
"""
import io
import os
import random
import shutil
import statistics
import subprocess
import sys
import tarfile
import time
import zipfile
from pathlib import Path

import large_tests
import run_prototype_tests as suite

WORK = suite.ROOT / "build" / "bench"
MIB = 1 << 20


def mixed(size, seed=5):
    """Meta' casuale e meta' testo: comprime come un documento qualunque."""
    rng = random.Random(seed)
    half = size // 2
    line = b"DeZippa: una riga di testo ripetitiva quanto basta.\n"
    return rng.randbytes(half) + (line * ((size - half) // len(line) + 1))[:size - half]


def archives(quick):
    out = WORK / "archives"
    out.mkdir()
    cases = []  # (percorso, file contenuti, byte estratti, ripetizioni)

    def zipped(name, files, runs):
        with zipfile.ZipFile(out / name, "w", zipfile.ZIP_DEFLATED) as z:
            for inner, data in files:
                z.writestr(inner, data)
        cases.append((out / name, len(files), sum(len(d) for _, d in files), runs))

    zipped("pochi-kb.zip", [("nota.txt", mixed(4096))], 30)
    zipped("1-mib.zip", [("d.bin", mixed(MIB))], 30)
    zipped("10-mib.zip", [("d.bin", mixed(10 * MIB))], 15)
    zipped("100-mib.zip", [("d.bin", mixed(100 * MIB))], 9)
    zipped("comprimibile-500-mib.zip", [("zeri.bin", bytes(500 * MIB))], 5)
    zipped("2000-file.zip", [(f"d{i % 20:02}/f{i:04}.txt", f"riga {i}\n" * 100) for i in range(2000)], 7)
    cases[-1] = (cases[-1][0], 2000, sum(len(f"riga {i}\n" * 100) for i in range(2000)), 7)
    if quick:
        return cases

    big = large_tests.BIG
    with zipfile.ZipFile(out / "zip64-4500-mib.zip", "w", zipfile.ZIP_DEFLATED, compresslevel=1) as z:
        with z.open("grande.bin", "w", force_zip64=True) as f:
            for block in large_tests.chunks(big):
                f.write(block)
    cases.append((out / "zip64-4500-mib.zip", 1, big * MIB, 1))
    info = tarfile.TarInfo("grande.bin")
    info.size = big * MIB
    with tarfile.open(out / "targz-4500-mib.tar.gz", "w:gz", compresslevel=1, format=tarfile.PAX_FORMAT) as t:
        t.addfile(info, io.BufferedReader(large_tests.Generated(big), MIB))
    cases.append((out / "targz-4500-mib.tar.gz", 1, big * MIB, 1))
    with open(out / "d.bin", "wb") as f:
        for block in large_tests.chunks(300):
            f.write(block)
    suite.tool([suite.SEVENZZ, "a", "-mx1", "-md=256m", out / "7z-dizionario-256m.7z", "d.bin"], out)
    (out / "d.bin").unlink()
    cases.append((out / "7z-dizionario-256m.7z", 1, 300 * MIB, 3))
    return cases


def once(exe, archive):
    folder = WORK / "run"
    folder.mkdir()
    target = folder / archive.name
    try:
        os.link(archive, target)  # niente copia di gigabyte a ogni giro
    except OSError:
        shutil.copy(archive, target)
    env = dict(os.environ, LOCALAPPDATA=str(WORK / "appdata"))
    extra = [] if exe.name == "DeZippa.exe" else ["--journal", str(WORK / "appdata" / "journal"), "--max-ratio", "0"]
    start = time.perf_counter()
    p = subprocess.run([str(exe), *extra, str(target)], capture_output=True, timeout=900, env=env)
    seconds = time.perf_counter() - start
    if p.returncode:
        raise RuntimeError(f"{exe} {archive.name}: {p.returncode} {p.stdout.decode(errors='replace')}")
    fields = dict(line.split(" ", 1) for line in p.stdout.decode("utf-8", "replace").splitlines())
    shutil.rmtree(folder)
    return seconds, {k: float(v) for k, v in fields.items() if k.startswith(("peak-", "worker-"))}


def spread(values):
    if len(values) < 4:
        return max(values) - min(values)
    q = statistics.quantiles(values, n=4)
    return q[2] - q[0]


def main():
    bins = {"C2": Path(sys.argv[1]).resolve(), "2B": suite.BIN}
    quick = "--quick" in sys.argv
    shutil.rmtree(WORK, ignore_errors=True)
    (WORK / "appdata").mkdir(parents=True)

    cases = archives(quick)
    small = cases[0][0]
    only = [a for a in sys.argv[2:] if not a.startswith("--")]
    first = {k: [] for k in bins}
    for i in range(0 if only else 7):
        for label, folder in (list(bins.items()) if i % 2 == 0 else list(bins.items())[::-1]):
            fresh = WORK / f"fresco-{label}-{i}"
            fresh.mkdir()
            for name in ("DeZippa.exe", "DeZippaWorker.exe", "7z.dll"):
                shutil.copy(folder / name, fresh / name)
            first[label].append(once(fresh / "DeZippa.exe", small)[0] * 1000)
    if not only:
        print("primo avvio DeZippa.exe (ms): " + ", ".join(
            f"{k} {statistics.median(v):.0f} [{spread(v):.0f}]" for k, v in first.items()), flush=True)

    print("caso | file | compresso B | estratto B | rapporto | n | DeZippa C2 ms [iqr] | DeZippa 2B ms [iqr] | delta | "
          "dzproto C2 ms | dzproto 2B ms | avvio worker C2/2B ms | commit padre C2/2B MB | commit worker C2/2B MB")
    for archive, files, size, runs in cases:
        if only and archive.name not in only:
            continue
        times = {(k, e): [] for k in bins for e in ("DeZippa.exe", "dzproto.exe")}
        stats = {k: [] for k in bins}
        once(bins["2B"] / "dzproto.exe", archive)  # giro di riscaldamento, scartato
        for i in range(runs):
            order = list(bins.items()) if i % 2 == 0 else list(bins.items())[::-1]
            for label, folder in order:
                times[label, "DeZippa.exe"].append(once(folder / "DeZippa.exe", archive)[0] * 1000)
                seconds, fields = once(folder / "dzproto.exe", archive)
                times[label, "dzproto.exe"].append(seconds * 1000)
                stats[label].append(fields)
        median = {key: statistics.median(v) for key, v in times.items()}

        def value(label, key):
            return statistics.median(s.get(key, 0) for s in stats[label])

        packed = archive.stat().st_size
        old, new = median["C2", "DeZippa.exe"], median["2B", "DeZippa.exe"]
        print(f"{archive.name} | {files} | {packed} | {size} | {size / packed:.1f} | {runs} | "
              f"{old:.0f} [{spread(times['C2', 'DeZippa.exe']):.0f}] | "
              f"{new:.0f} [{spread(times['2B', 'DeZippa.exe']):.0f}] | {new - old:+.0f} ({(new / old - 1) * 100:+.0f}%) | "
              f"{median['C2', 'dzproto.exe']:.0f} | {median['2B', 'dzproto.exe']:.0f} | "
              f"{value('C2', 'worker-start-ms'):.0f}/{value('2B', 'worker-start-ms'):.0f} | "
              f"{value('C2', 'peak-commit') / 1e6:.1f}/{value('2B', 'peak-commit') / 1e6:.1f} | "
              f"{value('C2', 'worker-peak-commit') / 1e6:.1f}/{value('2B', 'worker-peak-commit') / 1e6:.1f}", flush=True)
    shutil.rmtree(WORK, ignore_errors=True)


if __name__ == "__main__":
    sys.stdout.reconfigure(encoding="utf-8")
    main()
