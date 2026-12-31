"""Scarica il corpus di prova esterno in build/corpus e ne verifica i SHA-256.

Gli archivi non sono nel repository. Provenienza, licenza e hash sono in
tests/corpus.json. Con --write-manifest rigenera il manifest (solo quando si
cambia deliberatamente l'elenco o il commit di origine).
"""
import binascii
import hashlib
import json
import sys
import urllib.request
from pathlib import Path

ROOT = Path(__file__).resolve().parent.parent
OUT = ROOT / "build" / "corpus"
MANIFEST = ROOT / "tests" / "corpus.json"

SOURCES = {
    "libarchive": {
        "repo": "libarchive/libarchive",
        "commit": "68acf70c1fb6e490e45bbd0c29590945c29a069d",
        "tag": "v3.8.12",
        "license": "BSD-2-Clause (file COPYING del progetto)",
        "base": "libarchive/test/",
        "files": [f"test_read_format_rar{n}.uu" for n in """
            .rar _windows.rar _unicode.rar _compress_best.rar _compress_normal.rar _binary_data.rar
            _filter.rar _multi_lzss_blocks.rar _ppmd_lzss_conversion.rar _subblock.rar _noeof.rar
            _multivolume.part0001.rar _multivolume.part0002.rar _multivolume.part0003.rar _multivolume.part0004.rar
            4_encrypted.rar 4_encrypted_filenames.rar 4_solid_encrypted.rar 4_solid_encrypted_filenames.rar
            _encryption_data.rar _encryption_header.rar _encryption_partially.rar
            _invalid1.rar _overflow.rar _ppmd_use_after_free.rar _ppmd_use_after_free2.rar
            _endarc_huge.rar _newsub_huge.rar _symlink_huge.rar _filter_incomplete_block.rar
            _unbound_staticdata.rar _seek_data_cursor0.rar""".split()],
    },
    "go": {
        "repo": "golang/go",
        "commit": "08118a942518cc18db507ec182acffe7364a92a3",
        "tag": "go1.25.14",
        "license": "BSD-3-Clause (file LICENSE del progetto)",
        "base": "src/archive/zip/testdata/",
        "files": [f"{n}.zip" for n in """
            test dd dupdir subdir symlink unix winxp zip64 zip64-2 crc32-not-streamed go-with-datadesc-sig
            test-baddirsz test-badbase test-trailing-junk test-prefix comment-truncated readme
            time-22738 time-7zip time-go time-infozip time-osx time-win7 time-winrar time-winzip
            utf8-7zip utf8-infozip utf8-osx utf8-winrar utf8-winzip""".split()],
    },
    "commons": {
        "repo": "apache/commons-compress",
        "commit": "852d9c23b94127feafc1649d9c7f13d4df338845",
        "tag": "rel/commons-compress-1.28.0",
        "license": "Apache-2.0 (file LICENSE.txt del progetto)",
        "base": "src/test/resources/",
        "files": [f"COMPRESS-477/split_zip_created_by_winrar/{n}" for n in (
            "split_zip_created_by_winrar.z01", "split_zip_created_by_winrar.z02",
            "split_zip_created_by_winrar.zip", "zip_to_compare_created_by_winrar.zip")]
        + [f"COMPRESS-477/split_zip_created_by_zip/{n}" for n in (
            "split_zip_created_by_zip.z01", "split_zip_created_by_zip.z02", "split_zip_created_by_zip.zip",
            "split_zip_created_by_zip_zip64.z01", "split_zip_created_by_zip_zip64.z02",
            "split_zip_created_by_zip_zip64.zip", "zip_to_compare_created_by_zip.zip",
            "zip_to_compare_created_by_zip_zip64.zip")]
        + ["OSX_ArchiveWithNestedArchive.zip", "COMPRESS-214_unix_symlinks.zip", "test-winzip.zip",
           "utf8-7zip-test.zip", "utf8-winzip-test.zip", "bzip2-zip.zip", "SHRUNK.ZIP",
           "imploding-8Kdict-3trees.zip", "moby-imploded.zip", "bla-stored-dd.zip",
           "bla-stored-dd-nosig.zip", "archive_with_bytes_after_data.zip"],
    },
}


def download(source, name):
    url = f"https://raw.githubusercontent.com/{source['repo']}/{source['commit']}/{source['base']}{name}"
    request = urllib.request.Request(url, headers={"User-Agent": "corpus-fetch"})
    with urllib.request.urlopen(request, timeout=60) as response:
        return url, response.read()


def uudecode(data):
    out, inside = bytearray(), False
    for line in data.splitlines():
        if line.startswith(b"begin "):
            inside = True
        elif line == b"end":
            break
        elif inside and line:
            length = (line[0] - 32) & 63
            out += binascii.a2b_uu(line[: 1 + (length + 2) // 3 * 4])
    return bytes(out)


def main():
    write = "--write-manifest" in sys.argv
    known = {} if write else {e["path"]: e for e in json.loads(MANIFEST.read_text(encoding="utf-8"))["files"]}
    entries, bad = [], []
    for key, source in SOURCES.items():
        for name in source["files"]:
            local = name[:-3] if name.endswith(".uu") else name.replace("COMPRESS-477/", "")
            path = f"{key}/{local}"
            target = OUT / path
            expected = known.get(path, {}).get("sha256")
            if target.is_file() and hashlib.sha256(target.read_bytes()).hexdigest() == expected:
                continue
            url, data = download(source, name)
            if name.endswith(".uu"):
                data = uudecode(data)
            digest = hashlib.sha256(data).hexdigest()
            if not write and digest != expected:
                bad.append(path)
                continue
            target.parent.mkdir(parents=True, exist_ok=True)
            target.write_bytes(data)
            entries.append({"path": path, "url": url, "sha256": digest})
    if bad:
        sys.exit("SHA-256 non corrispondente, file non salvati: " + ", ".join(bad))
    if write:
        meta = {k: {f: v[f] for f in ("repo", "tag", "commit", "license")} for k, v in SOURCES.items()}
        MANIFEST.write_text(json.dumps({"sources": meta, "files": entries}, indent=1) + "\n",
                            encoding="utf-8", newline="\n")
    print(f"corpus pronto in {OUT}: {len(entries)} file scaricati ora")


if __name__ == "__main__":
    main()
