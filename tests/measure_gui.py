"""Costo del frontend: DeZippa.exe contro dzproto del ciclo 1C e contro dzproto attuale.

Uso: python -X utf8 tests/measure_gui.py DZPROTO_1C [--large]
Tempo dall'avvio del processo alla sua fine; le tre versioni si alternano, si riporta la mediana.
"""
import os
import shutil
import statistics
import subprocess
import sys
import time
from pathlib import Path

import measure
import run_prototype_tests as suite


def once(exe, archive):
    folder = measure.WORK / "run"
    folder.mkdir()
    shutil.copy(archive, folder / archive.name)
    env = dict(os.environ, LOCALAPPDATA=str(measure.WORK / "appdata"))
    extra = [] if exe.name == "DeZippa.exe" else ["--journal", str(measure.WORK / "appdata" / "journal")]
    start = time.perf_counter()
    p = subprocess.run([str(exe), *extra, str(folder / archive.name)], capture_output=True, timeout=900, env=env)
    seconds = time.perf_counter() - start
    if p.returncode:
        raise RuntimeError(f"{exe.name} {archive.name}: {p.returncode}")
    shutil.rmtree(folder)
    return seconds


def compare(executables, archives, runs):
    for archive in archives:
        times = {label: [] for label in executables}
        for _ in range(runs):
            for label, exe in executables.items():
                times[label].append(once(exe, archive))
        median = {k: statistics.median(v) for k, v in times.items()}
        print(f"{archive.name}: " + ", ".join(f"{k} {v:.3f} s" for k, v in median.items())
              + f" | DeZippa - 1C {(median['DeZippa'] - median['1C']) * 1000:+.0f} ms "
              f"({(median['DeZippa'] / median['1C'] - 1) * 100:+.0f}%)", flush=True)


if __name__ == "__main__":
    sys.stdout.reconfigure(encoding="utf-8")
    executables = {"1C": Path(sys.argv[1]), "C2-cli": suite.BIN / "dzproto.exe", "DeZippa": suite.BIN / "DeZippa.exe"}
    shutil.rmtree(measure.WORK, ignore_errors=True)
    (measure.WORK / "appdata").mkdir(parents=True)
    compare(executables, measure.small(), 20)
    if "--large" in sys.argv:
        compare(executables, measure.large(), 3)
    shutil.rmtree(measure.WORK, ignore_errors=True)
