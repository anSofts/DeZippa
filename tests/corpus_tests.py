"""Ciclo 1B: interoperabilita' con archivi prodotti da altri.

Corpus esterno: scripts/fetch-corpus.py. Riferimenti indipendenti da 7-Zip:
Rar.exe (WinRAR), zipfile di Python, gli archivi gemelli non divisi.
"""
import shutil
import subprocess
import zipfile
from pathlib import Path

PASSWORD = "password"  # quella degli archivi cifrati di libarchive
HOSTILE = ("_invalid1", "_overflow", "_ppmd_use_after_free", "_huge", "_incomplete_block",
           "_unbound_staticdata", "_seek_data_cursor0", "_noeof")


def files(t, root):
    root = Path(root)
    return {p.relative_to(root).as_posix(): t.sha(p) for p in root.rglob("*") if p.is_file() and not p.is_symlink()}


def extracted(t, result):
    """File estratti, con percorsi relativi alla cartella dell'archivio."""
    out = Path(result["output"])
    if out.is_file():
        return {out.name: t.sha(out)}
    return {f"{out.name}/{k}": v for k, v in files(t, out).items()}


def matches(t, result, reference):
    """Il contenuto coincide, a meno della cartella che DeZippa aggiunge se gli elementi sono piu' d'uno."""
    got = extracted(t, result)
    return got == reference or {k.partition("/")[2]: v for k, v in got.items()} == reference


def rar_reference(t, archive, name, password=None):
    ref = t.fixture("rif-" + name)
    if t.HEADLESS and not t.RAR.exists():
        return None, {}  # nessun riferimento: il confronto del contenuto non si fa
    args = [t.RAR, "x", "-y", "-ol-", f"-p{password}" if password else "-p-", archive, str(ref) + "\\"]
    p = subprocess.run([str(a) for a in args], capture_output=True, timeout=60)
    return p.returncode, files(t, ref)


def extract_copy(t, name, sources, password=None):
    folder = t.case(name)
    for source in sources:
        shutil.copy(source, folder / source.name)
    r = t.run(folder / sources[0].name, password)
    return folder, r


def rar4(t, corpus):
    for archive in sorted((corpus / "libarchive").iterdir()):
        stem = archive.name.replace("test_read_format_", "")
        name = "corpus-" + stem
        if "part000" in stem and "part0001" not in stem:
            continue
        sources = sorted(archive.parent.glob("*multivolume.part*")) if "part0001" in stem else [archive]
        if any(marker in stem for marker in HOSTILE):
            folder, r = extract_copy(t, name, sources)
            ok = not r["status"].startswith("crash") and not t.leftovers(folder)
            t.check(name, ok, "malformato: " + r["status"])
            continue
        encrypted = "encrypt" in stem
        if encrypted:
            folder, r = extract_copy(t, name + "-senza-password", sources)
            only_archive = sorted(p.name for p in folder.iterdir()) == [archive.name]
            partial = "partially" in stem
            t.check(name + "-senza-password", r["status"] == "password-required" and only_archive, r["status"])
        password = PASSWORD if encrypted else None
        code, reference = rar_reference(t, archive, stem, password)
        folder, r = extract_copy(t, name, sources, password)
        if code is None:
            # Senza WinRAR si prova soltanto che l'estrazione non va in crash: il nome lo dice.
            t.check(name + "-senza-riferimento", not r["status"].startswith("crash"), r["status"])
        elif code != 0:
            t.check(name, not r["status"].startswith("crash"), f"riferimento WinRAR non disponibile; {r['status']}")
        else:
            ok = r["status"] == "ok" and matches(t, r, reference)
            if "unicode" in stem and r["status"] == "ok":
                # Un nome e' UTF-8 senza flag: WinRAR e 7-Zip lo leggono male in modi diversi.
                ok = sorted(extracted(t, r).values()) == sorted(reference.values()) and any(
                    "新規テキスト" in k for k in extracted(t, r))
            t.check(name, ok, f"{r['status']}, {len(reference)} file")


def zip_reference(t, archive, name):
    ref = t.fixture("rif-" + name)
    try:
        with zipfile.ZipFile(archive) as z:
            # I link simbolici non vengono creati (scelta di progetto): fuori dal riferimento.
            members = [i for i in z.infolist() if (i.external_attr >> 16) & 0o170000 != 0o120000]
            for i in members:
                # Archivi Unix con nomi UTF-8 senza il flag: zipfile li leggerebbe come cp437.
                if i.create_system == 3 and not i.flag_bits & 0x800:
                    try:
                        i.filename = i.orig_filename.encode("cp437").decode("utf-8")
                    except UnicodeError:
                        pass
            z.extractall(ref, members)
        return files(t, ref)
    except (NotImplementedError, zipfile.BadZipFile, OSError):
        code, reference = rar_reference(t, archive, name + "-rar")
        return reference if code == 0 else None


def zips(t, corpus):
    split = corpus / "commons"
    for twin, folder_name, base in [
        ("zip_to_compare_created_by_winrar", "split_zip_created_by_winrar", "split_zip_created_by_winrar"),
        ("zip_to_compare_created_by_zip", "split_zip_created_by_zip", "split_zip_created_by_zip"),
        ("zip_to_compare_created_by_zip_zip64", "split_zip_created_by_zip", "split_zip_created_by_zip_zip64"),
    ]:
        source = split / folder_name
        parts = [source / f"{base}.zip", source / f"{base}.z01", source / f"{base}.z02"]
        name = "corpus-z01-" + base
        folder, r = extract_copy(t, name, parts)
        reference = zip_reference(t, source / f"{twin}.zip", twin)
        ok = r["status"] == "ok" and matches(t, r, reference)
        t.check(name, ok, f"{r['status']}, {len(reference)} file")
        folder, r = extract_copy(t, name + "-volume-mancante", [parts[0], parts[2]])
        t.check(name + "-volume-mancante", r["status"] in ("missing-volume", "corrupt") and
                sorted(p.name for p in folder.iterdir()) == sorted([parts[0].name, parts[2].name]), r["status"])

    plain = sorted((corpus / "go").iterdir()) + sorted(p for p in split.iterdir() if p.is_file())
    for archive in plain:
        name = f"corpus-{archive.parent.name}-{archive.name}"
        folder, r = extract_copy(t, name, [archive])
        if archive.name.startswith("utf8-"):
            # Il nome atteso e' quello dichiarato dal test di Go e Commons Compress.
            got = sorted(extracted(t, r)) if r["status"] == "ok" else []
            t.check(name, r["status"] == "ok" and any(ord(c) > 127 for c in "".join(got)), f"{r['status']} {got}")
            continue
        if archive.name in ("comment-truncated.zip", "archive_with_bytes_after_data.zip"):
            # Piu' severi di zipfile, come 7-Zip: dati dichiarati incoerenti, nulla viene pubblicato.
            only_archive = [p.name for p in folder.iterdir()] == [archive.name]
            t.check(name, r["status"] == "corrupt" and only_archive, r["status"])
            continue
        reference = zip_reference(t, archive, name)
        if reference is None:
            t.check(name, not r["status"].startswith("crash"), "senza riferimento: " + r["status"])
        elif not reference:
            t.check(name, r["status"] == "ok", r["status"] + ", nessun file")
        else:
            ok = r["status"] == "ok" and matches(t, r, reference)
            t.check(name, ok, f"{r['status']}, {len(reference)} file {'' if ok else r.get('output', '')}")


def windows_creators(t):
    """ZIP creati su questa macchina da implementazioni diverse da 7-Zip."""
    source = t.fixture("sorgente-windows")
    payload = source / "payload"
    (payload / "sotto cartella").mkdir(parents=True)
    (payload / "città è.txt").write_text("accenti", encoding="utf-8")
    (payload / "sotto cartella" / "dati.bin").write_bytes(bytes(range(256)) * 4000)
    (payload / "vuoto.txt").write_bytes(b"")
    reference = {f"payload/{k}": v for k, v in files(t, payload).items()}

    def powershell(script):
        subprocess.run(["powershell", "-NoProfile", "-NonInteractive", "-Command", script], cwd=source,
                       capture_output=True, timeout=90, check=True)

    explorer = (
        "$d=(Get-Location).Path; [IO.File]::WriteAllBytes(\"$d\\esplora.zip\", "
        "[byte[]](80,75,5,6,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0)); "
        "$z=(New-Object -ComObject Shell.Application).NameSpace(\"$d\\esplora.zip\"); "
        "$z.CopyHere(\"$d\\payload\"); "
        "for($i=0;$i -lt 100;$i++){ Start-Sleep -Milliseconds 300; "
        "try{ Add-Type -A System.IO.Compression.FileSystem; "
        "$a=[IO.Compression.ZipFile]::OpenRead(\"$d\\esplora.zip\"); $n=$a.Entries.Count; $a.Dispose(); "
        "if($n -ge 3){break} }catch{} }; Start-Sleep -Seconds 1")
    creators = {
        "esplora-file": lambda: powershell(explorer),
        "compress-archive": lambda: powershell("Compress-Archive -Path payload -DestinationPath compress.zip"),
        "tar-exe": lambda: subprocess.run([r"C:\Windows\System32\tar.exe", "-a", "-cf", "bsdtar.zip", "payload"],
                                          cwd=source, check=True, capture_output=True),
    }
    produced = {"esplora-file": "esplora.zip", "compress-archive": "compress.zip", "tar-exe": "bsdtar.zip"}
    for label, create in creators.items():
        name = "creato-da-" + label
        create()
        folder, r = extract_copy(t, name, [source / produced[label]])
        ok = r["status"] == "ok" and extracted(t, r) == reference
        t.check(name, ok, f"{r['status']} {sorted(extracted(t, r)) if r['status'] == 'ok' else ''}")


def run(t):
    corpus = t.ROOT / "build" / "corpus"
    windows_creators(t)
    if not corpus.is_dir():
        print("NON VERIFICATO  corpus esterno assente: eseguire scripts/fetch-corpus.py")
        return
    rar4(t, corpus)
    zips(t, corpus)
