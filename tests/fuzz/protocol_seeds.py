"""Semi per fuzz_protocol: senza, il fuzzer faticherebbe a indovinare l'intestazione dei messaggi."""
import struct
import sys
from pathlib import Path


def message(kind, data=b""):
    return struct.pack("<II", kind, len(data)) + data


def text(s):
    return struct.pack("<I", len(s)) + s.encode("utf-16-le")


def entry(kind, path, size=3):
    return message(102, struct.pack("<BBQQ", kind, 3, size, 0) + text(path))


hello = message(100, struct.pack("<I", 1))
done = message(108, struct.pack("<I", 0))
seeds = [
    hello + done,
    hello + message(101, struct.pack("<Q", 3)) + entry(0, "a") + message(103, b"abc") + message(104) + done,
    hello + entry(1, "d", 0) + message(104) + entry(2, "d\\l") + message(104) + done,
    hello + message(105, text("a.z01")) + message(106) + message(107, text("riga")) + done,
    hello + entry(0, "a") + done,
]
for n, seed in enumerate(seeds):
    (Path(sys.argv[1]) / f"seme{n}").write_bytes(seed)