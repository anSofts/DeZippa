# 03 — Formati, crittografie e licenze

## Matrice prevista

**Stato attuale di ogni riga: non implementato, non verificato.** «Motore» indica ciò che `7z.dll` dichiara di saper fare.

| Formato | Firma | Motore | Cifratura | Multivolume | Ciclo |
|---|---|---|---|---|---|
| ZIP, ZIP64 | `PK` | sì | ZipCrypto, AES-128/192/256 | `.z01` da verificare; `.zip.001` | 1–3 |
| 7z | `37 7A BC AF 27 1C` | sì | AES-256, anche intestazioni | `.001` | 1–3 |
| RAR 4 | `Rar!\x1A\x07\x00` | sì | sì, anche intestazioni | `.rar/.r00`, `.partN.rar` | 1–3 |
| RAR 5 | `Rar!\x1A\x07\x01\x00` | sì | sì, anche intestazioni | `.partN.rar` | 1–3 |
| TAR | `ustar` a offset 257 | sì | — | da verificare | 1 |
| GZIP | `1F 8B` | sì | — | — | 1 |
| BZIP2 | `BZh` | sì | — | — | 1 |
| XZ | `FD 37 7A 58 5A 00` | sì | — | — | 1 |
| Zstandard | `28 B5 2F FD` | sì (dalla 24.01) | — | — | 1 |
| TAR.GZ/BZ2/XZ/ZST | strato esterno + TAR | sì, due passaggi | — | — | 1 |
| LZMA | **nessuna firma affidabile** | sì | — | — | 4 |
| CAB | `MSCF` | sì | — | da verificare | 4 |
| ISO | `CD001` a offset 0x8001 | sì | — | — | 4 |
| LZH | `-lh?-` a offset 2 | sì | — | — | 4 |
| CPIO | `070701`, `070707` | sì | — | — | 4 |

Note:

- ZIP con *PKWARE Strong Encryption* e cifrature diverse da quelle elencate: dichiarati **non supportati**.
- LZMA e i TAR senza `ustar` richiedono estensione più controllo strutturale.
- Un flusso singolo (`.gz`, `.xz`…) produce un file; se il contenuto è un TAR si estrae il TAR. Si annida **un solo livello**: un archivio dentro un archivio resta un file.
- Archivi autoestraenti (`.exe`) esclusi.

## Licenze

| Componente | Licenza | Obblighi principali | Uso |
|---|---|---|---|
| DeZippa | Apache-2.0 (file `LICENSE`) | avvisi e testo della licenza | codice nostro |
| `7z.dll` | LGPL 2.1+, parti con [restrizione unRAR](https://www.7-zip.org/license.txt), parti BSD 2/3 clausole | riportare le informazioni di licenza, offrire il sorgente della parte LGPL, permettere la sostituzione della DLL | DLL separata, caricata a runtime |
| Interfacce C++ dal [LZMA SDK](https://www.7-zip.org/sdk.html) | pubblico dominio | — | da verificare che bastino (ciclo 1) |
| CRT e Windows SDK | condizioni Microsoft | — | collegamento statico |
| Inno Setup | [gratuita, anche per uso commerciale](https://jrsoftware.org/files/is/license.txt) | mantenere gli avvisi | installer |

**RAR.** Il codice unRAR può essere usato per estrarre, non per creare un compressore RAR: *«may not be used to develop a RAR (WinRAR) compatible archiver»*. DeZippa estrae soltanto. La restrizione va citata in `THIRD-PARTY-NOTICES` e nella documentazione.

**Compatibilità.** Apache-2.0 per il nostro codice più una DLL LGPL separata è una combinazione ritenuta praticabile. Il pacchetto distribuito però **non è interamente sotto licenze approvate OSI**, per la restrizione unRAR: questo può escludere la firma gratuita di [SignPath Foundation](https://signpath.org/terms), che la richiede per tutti i componenti. Questa non è una consulenza legale.
