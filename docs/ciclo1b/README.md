# Ciclo 1B — Core Hardening

31/12/2026. Windows 11 Pro 10.0.26300 x64, NTFS, Ryzen 5 7533HS, MSVC 14.52, 7-Zip 26.07.

## Riprodurre

```powershell
scripts\build-7zip.ps1
```
```powershell
scripts\build.ps1
```
```powershell
python -X utf8 scripts\fetch-corpus.py
```
```powershell
python -X utf8 tests\run_prototype_tests.py --large
```
```powershell
scripts\sanitize.ps1
```
```powershell
scripts\verify-dll-replacement.ps1
```

## Modifiche

- **Pulizia e rollback relativi agli handle** (`fs.cpp`): si elimina solo ciò che `Destination` ha creato, riconosciuto per identificativo del file; reparse point mai attraversati; oggetti estranei lasciati dove sono.
- **Registro dei residui e recupero** (`journal.cpp`): un file per estrazione, bloccato finché il processo vive; solo NTFS e ReFS.
- **Rapporto di espansione**, indipendente dai limiti assoluti; nuovi esiti `ratio-exceeded` e `disk-full`.
- **Disco pieno**: controllo sulla dimensione dichiarata, riserva libera, ricontrollo ogni 64 MiB.
- **ZIP** riconosciuto anche dal catalogo in coda (diviso `.z01`, dati in testa); nomi non UTF-8 letti nella pagina OEM, come Esplora file.
- **XZ** con dizionario dichiarato oltre il limite: esito corretto invece di «corrotto».

## Valori predefiniti

| Limite | Valore |
|---|---|
| Byte estratti | 256 GiB |
| Voci | 1.000.000 |
| Rapporto di espansione | 1000:1, solo oltre 1 GiB estratto |
| Memoria dei decoder | il minore tra 4 GiB e metà della RAM; Job del processo: +512 MiB |
| Spazio libero da lasciare | 256 MiB |

Sono proposte, da confermare.

## Risultati

| Verifica | Esito |
|---|---|
| Suite completa con prove grandi | 190/190 |
| Suite con AddressSanitizer (senza prove grandi) | tutte le prove applicabili superate; il limite di memoria via Job Object non si applica. Nessuna segnalazione di ASan. `7z.dll` non è strumentata |
| Fuzzing nomi e riconoscimento | 389.270 esecuzioni in 180 s, nessun errore |
| Fuzzing destinazione | 45.933 esecuzioni, nessuna scrittura fuori cartella, nessun residuo |
| Fuzzing registro | 11.762 esecuzioni, dati di controllo intatti |
| Sostituzione di `7z.dll` | DLL ricompilata e modificata caricata dallo stesso `dzproto.exe` |

Il fuzzing è breve e mirato ai componenti propri; **non copre i parser di 7-Zip**.

### Prove grandi

| Caso | Tempo | Memoria impegnata |
|---|---|---|
| ZIP64, file di 4,5 GiB | 57 s | 3 MB |
| TAR.GZ, file di 4,5 GiB | 28 s | 4 MB |
| ZIP, 20.000 file | 62 s | 8 MB |
| 7z, dizionario 256 MiB | 2 s | 318 MB |

### La metrica dei «circa 3 MB»

Era `PeakPagefileUsage`: il picco di **memoria privata impegnata** (commit) del processo. Non è la memoria residente. La CLI ora riporta entrambe: per il TAR.GZ da 600 MB, commit 4,0 MB e **working set 10,1 MB** (pagine residenti, DLL comprese). La cache dei file di Windows non è inclusa in nessuna delle due.

## Corpus esterno

86 file da libarchive v3.8.12 (BSD-2), Go 1.25.14 (BSD-3) e Apache Commons Compress 1.28.0 (Apache-2.0): commit, URL e SHA-256 in [`tests/corpus.json`](../../tests/corpus.json). Non sono nel repository. Gli hash sono stati registrati al primo download da commit fissati. In più, ZIP creati da Esplora file, `Compress-Archive` e `tar.exe`.

Coperti: RAR4 (anche solid, cifrato, multivolume, PPMd, filtri), ZIP `.z01` di WinRAR e Info-ZIP, ZIP di macOS, WinZip, Info-ZIP, 7-Zip, Go. Gli archivi RAR4 malformati non causano arresti né residui.

## Criticità residue

- Decoder non isolato: ciclo 1C.
- RAR4 cifrati: quattro archivi di libarchive non si aprono né con la password provata né con WinRAR; verificato solo il rifiuto.
- RAR4 `_unicode`: un nome senza flag di codifica è illeggibile sia per DeZippa sia per WinRAR.
- Più severi di altri estrattori (rifiutati): ZIP con commento troncato, dati dopo il flusso compresso, catalogo con dimensioni o base errate.
- `tar.exe` e simili: i nomi accentati dipendono dalla pagina OEM della macchina che estrae.
- Un archivio con un solo elemento di tipo link produce una cartella vuota con avviso.
- Aprire direttamente il file `.z01` non è supportato: si apre il `.zip`.
- Nei TAR compressi divisi in volumi il rapporto di espansione nella destinazione considera il solo primo volume.
- Disco realmente pieno non provato (servirebbe un volume di prova con privilegi amministrativi).
- Non verificati: RAR 2.x, FAT32, exFAT, ReFS, SMB/UNC, Windows 10, ARM64, password ZIP non ASCII, riproducibilità della DLL, interruzione di corrente.
- Non implementati: interfaccia, password interattiva, avanzamento, annullamento, associazioni, configurazione.

## Passo successivo (richiede approvazione)

[Ciclo 1C — Decoder Isolation](../ciclo1c/PROPOSTA.md). Il ciclo 2 (interfaccia) viene dopo.
