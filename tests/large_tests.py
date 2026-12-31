"""Ciclo 1B: prove grandi (--large). Servono circa 12 GB liberi e alcuni minuti."""
import binascii
import hashlib
import io
import shutil
import tarfile
import time
import zipfile

CHUNK = 1 << 20
BIG = 4500  # MiB: oltre il limite dei 4 GiB


def chunks(count):
    """Blocchi tutti diversi: un blocco saltato o ripetuto cambia l'hash."""
    zeros = bytes(CHUNK - 8)
    for i in range(count):
        yield i.to_bytes(8, "little") + zeros


class Generated(io.RawIOBase):
    def __init__(self, count):
        self.source, self.rest = chunks(count), b""

    def readable(self):
        return True

    def readinto(self, b):
        if not self.rest:
            self.rest = next(self.source, b"")
        n = min(len(b), len(self.rest))
        b[:n], self.rest = self.rest[:n], self.rest[n:]
        return n


def file_hash(path):
    h = hashlib.sha256()
    with open(path, "rb") as f:
        while block := f.read(CHUNK):
            h.update(block)
    return h.hexdigest()


def timed(t, name, folder, archive, extra=()):
    start = time.monotonic()
    r = t.run(folder / archive, extra=extra, timeout=900)
    seconds = time.monotonic() - start
    return r, f"{r['status']}, {seconds:.1f} s, commit {int(r.get('peak-commit', 0)) / 1e6:.0f} MB"


def over_4_gib(t):
    expected = hashlib.sha256()
    for block in chunks(BIG):
        expected.update(block)
    for label, archive in (("zip64", "a.zip"), ("tar-gz", "a.tar.gz")):
        name = f"oltre-4-gib-{label}"
        folder = t.case(name)
        if label == "zip64":
            with zipfile.ZipFile(folder / archive, "w", zipfile.ZIP_DEFLATED, compresslevel=1) as z:
                with z.open("grande.bin", "w", force_zip64=True) as out:
                    for block in chunks(BIG):
                        out.write(block)
        else:
            info = tarfile.TarInfo("grande.bin")
            info.size = BIG * CHUNK
            with tarfile.open(folder / archive, "w:gz", compresslevel=1, format=tarfile.PAX_FORMAT) as tar:
                tar.addfile(info, io.BufferedReader(Generated(BIG), CHUNK))
        r, detail = timed(t, name, folder, archive)
        ok = r["status"] == "ok"
        if ok:
            out = folder / "grande.bin"
            ok = out.stat().st_size == BIG * CHUNK and file_hash(out) == expected.hexdigest()
        t.check(name, ok, detail)
        shutil.rmtree(folder)


def many_entries(t):
    name = "ventimila-voci"
    folder = t.case(name)
    with zipfile.ZipFile(folder / "a.zip", "w") as z:
        for i in range(20_000):
            z.writestr(f"d{i % 200:03}/f{i:05}.txt", str(i))
    r, detail = timed(t, name, folder, "a.zip")
    ok = r["status"] == "ok"
    if ok:
        found = sorted((folder / "a").rglob("*.txt"))
        ok = len(found) == 20_000 and all(int(p.read_text()) == int(p.stem[1:]) for p in found)
    t.check(name, ok and not t.leftovers(folder), detail)
    shutil.rmtree(folder)


def patch_xz_dictionary(data, prop):
    """Riscrive la dimensione del dizionario dichiarata nel primo blocco e il suo CRC32."""
    data = bytearray(data)
    size = (data[12] + 1) * 4
    header = data[12:12 + size]
    at = header.index(b"\x21\x01", 2)
    header[at + 2] = prop
    header[-4:] = binascii.crc32(header[:-4]).to_bytes(4, "little")
    data[12:12 + size] = header
    return bytes(data)


def large_dictionaries(t):
    source = t.fixture("dizionario")
    with open(source / "d.bin", "wb") as f:
        for block in chunks(300):
            f.write(block)
    t.tool([t.SEVENZZ, "a", "-mx1", "-md=256m", source / "d.7z", "d.bin"], source)
    expected = file_hash(source / "d.bin")
    for label, extra, status in (("dizionario-256m", (), "ok"),
                                 ("dizionario-256m-oltre-il-limite", ("--max-memory", "134217728"),
                                  "limit-exceeded")):
        folder = t.case(label)
        shutil.copy(source / "d.7z", folder / "d.7z")
        r, detail = timed(t, label, folder, "d.7z", extra)
        ok = r["status"] == status and not t.leftovers(folder)
        if ok and status == "ok":
            ok = file_hash(folder / "d.bin") == expected
        t.check(label, ok, detail)
        shutil.rmtree(folder)
    (source / "d.bin").unlink()

    (source / "p.txt").write_bytes(b"prova " * 1000)
    t.tool([t.SEVENZZ, "a", "-txz", source / "p.txt.xz", "p.txt"], source)
    plain = (source / "p.txt.xz").read_bytes()
    # Proprieta' 38 = 2 GiB dichiarati, 40 = 4 GiB - 1. Il contenuto resta di pochi KB.
    for label, prop, extra in (("xz-dizionario-2g-limite-1g", 38, ("--max-memory", "1073741824")),
                               ("xz-dizionario-4g-limite-1g", 40, ("--max-memory", "1073741824")),
                               ("xz-dizionario-4g-predefinito", 40, ())):
        folder = t.case(label)
        (folder / "p.txt.xz").write_bytes(patch_xz_dictionary(plain, prop))
        r, detail = timed(t, label, folder, "p.txt.xz", extra)
        allowed = ("limit-exceeded",) if extra else ("ok", "limit-exceeded")
        t.check(label, r["status"] in allowed and not t.leftovers(folder), detail)


def run(t):
    free = shutil.disk_usage(t.WORK).free
    if free < 12 * 10**9:
        print(f"NON VERIFICATO  prove grandi: solo {free // 10**9} GB liberi")
        return
    over_4_gib(t)
    many_entries(t)
    large_dictionaries(t)
