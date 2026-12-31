# Dipendenze di terze parti

## Distinta

| Componente | Versione e origine | Uso | Licenza |
|---|---|---|---|
| 7-Zip (`7z.dll`) | 26.07, [ip7z/7zip](https://github.com/ip7z/7zip), commit `c1cca6e5e2f62b5db537c5ab7c2d918e6718cc9b` | DLL separata, compilata senza modifiche | LGPL-2.1+; parti con restrizione unRAR; parti BSD 2 e 3 clausole; file di pubblico dominio |
| Header di interfaccia 7-Zip | stesso commit | compilati in `DeZippaWorker.exe`, solo dall'adapter | LGPL-2.1+ (nessuna intestazione propria, vale `License.txt`) |
| CRT MSVC e Windows SDK | MSVC 14.52.37025, SDK 10.0.26100.0 | collegamento statico, API di sistema | condizioni Microsoft |

Corpus di prova scaricato su richiesta e **non distribuito**: file di libarchive (BSD-2-Clause), Go (BSD-3-Clause) e Apache Commons Compress (Apache-2.0), con provenienza e SHA-256 in `tests/corpus.json`.

Strumenti di sviluppo non distribuiti (compreso il runtime di AddressSanitizer e libFuzzer di MSVC, solo per le verifiche): `7zz.exe` (stessi sorgenti) e WinRAR (`Rar.exe`, installato dallo sviluppatore) per creare gli archivi di prova; Python 3.14; CMake e Ninja di Visual Studio. GoogleTest, autorizzato, **non è stato scaricato né usato**.

## File sorgenti e hash

- Elenco e SHA-256 di tutti i file del commit: `third_party/7zip.sha256` (1295 file). `scripts/fetch-7zip.ps1` si ferma se anche uno solo non corrisponde.
- SHA-256 del manifesto: `5028ab2cedc81c89183712bca57e47e4a6d646e22c0a3a4d50cd4724f297385c`.
- File oggetto della DLL: 285, quelli del makefile ufficiale `CPP/7zip/Bundles/Format7zF` (elenco generato in `build/7z-dll.objects.txt`).
- Header compilati nel worker: `C/{7zTypes,7zWindows,Compiler}.h`, `CPP/7zip/{IDecl,IPassword,IProgress,IStream,PropID}.h`, `CPP/7zip/Archive/IArchive.h`, `CPP/Common/{Common0,MyInitGuid,MyTypes,MyUnknown,MyWindows,NewHandler}.h`.
- `7z.dll` ottenuta il 31/12/2026: 1.667.584 byte, SHA-256 `e4a4b8bc8574d0d6f1d43daaa29da5a557ed2c7bba28106146103283f9629b7c`. Con `/Brepro` nel collegamento due compilazioni nella stessa cartella e con la stessa toolchain danno gli stessi byte; non verificato su cartelle o macchine diverse.

## Risorse grafiche

Icone, marchi e loghi in `assets/` sono di anSofts e non rientrano nella licenza Apache-2.0 del codice finché anSofts non decide diversamente; il Brand Pack 0.1 li dichiara preliminari e non verificati come marchio (`assets/branding/guidelines/brand-pack-0.1.md`). Il logo è una ricostruzione vettoriale con il carattere Poppins (SIL OFL): nessun file di font è incluso.

## Avvisi da riportare nel pacchetto

- DeZippa usa 7-Zip, Copyright (C) Igor Pavlov, <https://www.7-zip.org>, distribuito secondo la GNU LGPL.
- Il codice unRAR non può essere usato per ricreare l'algoritmo di compressione RAR né per sviluppare un compressore compatibile con RAR (WinRAR). Testo: `licenses/unRAR-License.txt`.
- Testi completi: `licenses/7-Zip-License.txt` (include le clausole BSD), `licenses/LGPL-2.1.txt`, `licenses/unRAR-License.txt`.

## Obblighi di redistribuzione (da rispettare al primo rilascio)

1. Avviso ben visibile dell'uso di 7-Zip e testi di licenza nel pacchetto.
2. Sorgente corrispondente della `7z.dll` (archivio del commit esatto e script di build) pubblicato **nello stesso luogo** dei binari, non solo un link al progetto originale.
3. DLL sostituibile: DeZippa la carica dalla propria cartella senza verificarne hash o firma; un utente può ricompilarla e sostituirla. La carica il solo `DeZippaWorker.exe`, che per farlo concede al proprio AppContainer la lettura di quel file. Verificato nel ciclo 1C con `scripts/verify-dll-replacement.ps1`: eseguibili invariati e DLL modificata.
4. Nessuna condizione che vieti la modifica per uso proprio o il reverse engineering per il debug.

Non è una consulenza legale. Il pacchetto prodotto andrà ricontrollato contro questa distinta prima della pubblicazione.

## Aggiornamento

1. Controllare le note di versione e le vulnerabilità su <https://www.7-zip.org/history.txt>.
2. Cambiare `tag` e `commit` in `third_party/7zip.lock.json`, cancellare `third_party/7zip`.
3. `scripts/fetch-7zip.ps1 -WriteManifest` e rivedere il diff del manifesto.
4. `build-7zip.ps1`, `build.ps1`, suite completa; aggiornare questa pagina.
