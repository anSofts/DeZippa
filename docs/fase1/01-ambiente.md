# 01 — Ambiente locale

Ricognizione in sola lettura del 31/12/2026.

## Sistema

- Windows 11 Pro 10.0.26300, x64
- AMD Ryzen 5 7533HS (6 core / 12 thread), 13,3 GB di RAM
- Un solo volume: C: NTFS, 33 GB liberi
- `LongPathsEnabled = 0` (percorsi lunghi non abilitati a livello di sistema)

## Disponibile

| Strumento | Dettaglio |
|---|---|
| Visual Studio Community 2026 (18.13) | MSVC 14.52.37025, compilatori x64 e x86, AddressSanitizer, libFuzzer |
| CMake, Ninja, vcpkg | inclusi in Visual Studio, non nel `PATH` |
| Windows SDK | 10.0.26100.0, con librerie ARM64 e `signtool.exe` |
| .NET SDK | 11.0.101 |
| Git, Python 3.14, Node 24, winget | nel `PATH` |
| `tar.exe` di Windows | bsdtar/libarchive 3.8.9 |
| WinRAR 7.13 | utile per creare archivi di prova RAR (con la sua licenza) |

## Mancante

- **Compilatore C++ ARM64** (ci sono le librerie, non i binari `Hostx64\arm64`)
- 7-Zip, Inno Setup, WiX, `clang-cl`, Rust, `gh`

Il registro elenca anche «Build Tools 2026», che `vswhere` non rileva: non ci si fa affidamento.

## Cosa non si può verificare qui

Windows 10, hardware ARM64, volumi ReFS, exFAT e FAT32, e condivisioni di rete non predisposte per i test. Queste verifiche andranno dichiarate come non eseguite finché non ci sarà un ambiente adatto.
