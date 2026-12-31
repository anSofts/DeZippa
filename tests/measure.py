"""Confronta tempi e memoria con un binario di riferimento (ciclo 1B), sulla stessa macchina.

Uso: python -X utf8 tests/measure.py RIFERIMENTO_DZPROTO [--large]
Le due versioni si alternano; per i tempi si riporta la mediana.
"""
import io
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

WORK = suite.ROOT / "build" / "measure"


def small():
    rng = random.Random(3)
    source = WORK / "src" / "payload"
    source.mkdir(parents=True)
    for i in range(20):
        (source / f"f{i}.txt").write_text(f"riga {i}\n" * 200)
    (source / "b.bin").write_bytes(rng.randbytes(1_000_000))
    out = WORK / "archives"
    out.mkdir()
    suite.tool([suite.SEVENZZ, "a", out / "piccolo.zip", "payload"], source.parent)
    suite.tool([suite.SEVENZZ, "a", out / "piccolo.7z", "payload"], source.parent)
    with tarfile.open(out / "piccolo.tar.gz", "w:gz") as t:
        t.add(source, "payload")
    if suite.RAR.exists():
        suite.tool([suite.RAR, "a", "-r", "-idq", out / "piccolo.rar", "payload"], source.parent)
    return sorted(out.iterdir())


def large():
    out = WORK / "large"
    out.mkdir()
    with zipfile.ZipFile(out / "zip64-4500MiB.zip", "w", zipfile.ZIP_DEFLATED, compresslevel=1) as z:
        with z.open("grande.bin", "w", force_zip64=True) as f:
            for block in large_tests.chunks(large_tests.BIG):
                f.write(block)
    info = tarfile.TarInfo("grande.bin")
    info.size = large_tests.BIG << 20
    with tarfile.open(out / "targz-4500MiB.tar.gz", "w:gz", compresslevel=1, format=tarfile.PAX_FORMAT) as t:
        t.addfile(info, io.BufferedReader(large_tests.Generated(large_tests.BIG), 1 << 20))
    with zipfile.ZipFile(out / "ventimila-voci.zip", "w") as z:
        for i in range(20_000):
            z.writestr(f"d{i % 200:03}/f{i:05}.txt", str(i))
    with open(out / "d.bin", "wb") as f:
        for block in large_tests.chunks(300):
            f.write(block)
    suite.tool([suite.SEVENZZ, "a", "-mx1", "-md=256m", out / "dizionario-256m.7z", "d.bin"], out)
    (out / "d.bin").unlink()
    return sorted(out.iterdir())


def once(exe, archive):
    folder = WORK / "run"
    folder.mkdir()
    shutil.copy(archive, folder / archive.name)
    start = time.perf_counter()
    p = subprocess.run([str(exe), "--journal", str(WORK / "journal"), str(folder / archive.name)], capture_output=True,
                       timeout=900)
    seconds = time.perf_counter() - start
    if p.returncode:
        raise RuntimeError(f"{exe.name} {archive.name}: {p.stdout.decode()}")
    fields = dict(line.split(" ", 1) for line in p.stdout.decode("utf-8", "replace").splitlines())
    shutil.rmtree(folder)
    return seconds, {k: float(v) for k, v in fields.items() if k.startswith(("peak-", "worker-"))}


def compare(baseline, current, archives, runs):
    for archive in archives:
        times, stats = {"1B": [], "1C": []}, {"1B": [], "1C": []}
        for _ in range(runs):
            for label, exe in (("1B", baseline), ("1C", current)):
                seconds, fields = once(exe, archive)
                times[label].append(seconds)
                stats[label].append(fields)
        before, after = (statistics.median(times[k]) for k in ("1B", "1C"))

        def mb(label, key):
            return max(s.get(key, 0) for s in stats[label]) / 1e6

        start = statistics.median(s["worker-start-ms"] for s in stats["1C"])
        print(f"{archive.name}: 1B {before:.3f} s, 1C {after:.3f} s, differenza {(after - before) * 1000:+.0f} ms "
              f"({(after / before - 1) * 100:+.0f}%), avvio worker {start:.0f} ms")
        print(f"    commit MB: 1B {mb('1B', 'peak-commit'):.1f} | 1C padre {mb('1C', 'peak-commit'):.1f}"
              f" + worker {mb('1C', 'worker-peak-commit'):.1f}"
              f" = {mb('1C', 'peak-commit') + mb('1C', 'worker-peak-commit'):.1f}")
        print(f"    working set MB: 1B {mb('1B', 'peak-working-set'):.1f} | 1C padre {mb('1C', 'peak-working-set'):.1f}"
              f" + worker {mb('1C', 'worker-peak-working-set'):.1f}"
              f" = {mb('1C', 'peak-working-set') + mb('1C', 'worker-peak-working-set'):.1f}", flush=True)


if __name__ == "__main__":
    sys.stdout.reconfigure(encoding="utf-8")
    reference = Path(sys.argv[1])
    this = suite.BIN / "dzproto.exe"
    shutil.rmtree(WORK, ignore_errors=True)
    WORK.mkdir(parents=True)
    compare(reference, this, small(), 20)
    if "--large" in sys.argv:
        compare(reference, this, large(), 3)
    shutil.rmtree(WORK, ignore_errors=True)
