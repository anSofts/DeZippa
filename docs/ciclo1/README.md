# Ciclo 1 — prototipi e validazione dell'architettura

> Storico. Lo stato aggiornato è nel [ciclo 1B](../ciclo1b/README.md).

31/12/2026. Windows 11 Pro 10.0.26300 x64, NTFS, MSVC 14.52, 7-Zip 26.07.

**Esito proposto: l'architettura A + DAL regge. Il prototipo non è un prodotto:** c'è solo una CLI di prova.

## Riprodurre

```powershell
scripts\build-7zip.ps1
```
```powershell
scripts\build.ps1
```
```powershell
python -X utf8 tests\run_prototype_tests.py
```

## Verificato (suite 79/79)

| Area | Cosa |
|---|---|
| Build | `7z.dll` completa dai sorgenti non modificati, compilata senza errori; 1.295 file verificati con SHA-256 |
| ZIP | deflate, Deflate64, ZipCrypto, AES-128/192/256, volumi `.001` |
| 7z | normale, cifrato, intestazioni cifrate, volumi `.001` |
| RAR5 | normale, solid, non compresso, cifrato, intestazioni cifrate, volumi anche cifrati, volume mancante |
| TAR | ustar, GNU, PAX; dentro gzip, bzip2, xz, Zstandard; voci `./` |
| Flussi singoli | gzip, xz |
| Errori | password assente o errata, troncati, CRC finale errato, checksum TAR, non archivio |
| Sicurezza | traversal, assoluti, UNC, unità, nomi riservati, ADS, link ZIP e TAR ignorati, junction comparsa durante l'estrazione |
| Comportamento | disposizione, collisioni senza sovrascrittura, maiuscole/minuscole, 6 estrazioni concorrenti, percorso di 424 caratteri |
| Risorse | 600 MB estratti da TAR.GZ con picco di circa 3 MB di memoria del processo; limiti di byte e di memoria rispettati |
| Mark of the Web | 5/5 file marcati per ZIP, TAR.GZ e RAR5 |

L'integrità è controllata confrontando gli SHA-256 di tutti i file estratti con gli originali. «Password errata» e «dati corrotti» per le voci cifrate non sono distinguibili e hanno lo stesso esito.

Le prove RAR usano archivi creati con WinRAR 7.13 in prova; ZIP e 7z archivi creati con `7zz` compilato dagli stessi sorgenti, quindi **non sono prove di interoperabilità** con altri produttori.

## Non verificato

- **RAR4** (WinRAR 7 non lo crea) e RAR 2.x. Servono archivi di prova forniti o un download autorizzato.
- ZIP diviso `.z01`, ZIP creati da Esplora file, WinZip o macOS.
- Password ZIP con caratteri non ASCII: 7-Zip non le accetta in creazione; la decodifica è da verificare.
- Dizionari RAR5 molto grandi, file oltre 4 GiB, migliaia di voci.
- FAT32, exFAT, ReFS, SMB/UNC, Windows 10, ARM64, utente senza privilegi su un'altra macchina.
- AddressSanitizer, fuzzing, riproducibilità della DLL, sostituzione della DLL da parte dell'utente.
- Disco pieno.

## Non implementato

Interfaccia grafica, finestra password, avanzamento e annullamento, associazioni, configurazione, pulizia dei residui dopo arresto forzato, controllo del rapporto di espansione, worker isolato, conservazione di attributi e date delle cartelle.

## Limitazioni trovate

- Un arresto forzato lascia una cartella `.dezippa-*`.
- La pulizia opera su percorsi: va resa relativa agli handle.
- `--max-bytes` per i TAR compressi conta il flusso decompresso, intestazioni incluse.
- Per i flussi singoli il nome originale salvato nel gzip non viene usato.

## Cambiamenti rispetto ai documenti precedenti

- Una sola `7z.dll`; rimossi parser TAR e build senza RAR (vedi [decisione 0001](../decisioni/0001-motore-di-estrazione.md)).
- Al posto del buffer circolare ipotizzato in fase 1.1 c'è `Pipe`, con la stessa funzione.
- GoogleTest non usato: suite in Python (libreria standard) più un piccolo eseguibile C++.

## Proposta per il passo successivo (richiede approvazione)

Chiudere il ciclo 1 con un **ciclo 1.1 di irrobustimento**, prima dell'interfaccia del ciclo 2:

1. pulizia relativa agli handle e registro dei residui;
2. controllo del rapporto di espansione, disco pieno, valori predefiniti dei limiti;
3. archivi di prova esterni (RAR4, `.z01`, ZIP di Esplora e macOS);
4. AddressSanitizer e fuzzing del riconoscimento e della destinazione.
