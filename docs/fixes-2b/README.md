# Correzioni alla review del ciclo 2B

Data: 31/12/2026. Ramo: `fixes/ciclo-2b-review`, da `2448d75`. `main` non modificato; nessun push, tag o rilascio.

## Esito: CONDITIONAL PASS

Tutto ciò che è stato eseguito passa. Restano verifiche richieste che qui **non si sono potute eseguire**: finché non sono fatte, i gate della pre-release non sono superati per intero.

## Voci della review

| Voce | Correzione | Prova di regressione | Stato |
|---|---|---|---|
| TOCTOU su appoggio e rinomina | dimensione e data di ogni file registrate alla chiusura; controllo ripetuto dopo la rinomina, con ritorno indietro | `pubblicazione-*` (compresi 60 giri di inserimenti concorrenti) | **Parzialmente verificato**: la finestra è ridotta, non chiusa |
| Collegamenti tra volumi, hard link | volume successivo con più nomi rifiutato | `volumi-ordinari`, `volume-collegato-fisicamente` | **Verificato** su NTFS |
| Rollback delle associazioni | transazione del registro (KTM) | `assoc-*`, compresa la terminazione del processo a metà | **Verificato** nell'ambiente reale dell'utente |
| Tema chiaro e scuro | scelta dell'icona | `assoc-icona-tema-*` | **Verificato** per la scelta; l'aspetto in Explorer no |
| Errori di frontend e risorse | nessuna modifica al codice | `gui-errore-senza-worker`, `-senza-7z`, `-processo-negato` | **Verificato** |
| Accessibilità e disposizione | nessuna modifica al codice | `gui-accessibilita-*`, `gui-disposizione-*` | **Parzialmente verificato**: MSAA al 100%; DPI 125–200%, contrasto elevato e lettore di schermo no |
| Watchdog | il tempo si misura per messaggio intero | worker ostile `trickle`, `watchdog-annullamento` | **Verificato** |
| Riapertura di file solo online | nessuna modifica al codice | `cloud-volumi` (segnaposto veri, fornitore di prova) | **Verificato** con il fornitore di prova; OneDrive no |
| `7z.dll` strumentata | variante `asan` di `build-7zip.ps1`, `sanitize.ps1 -InstrumentDll` | suite ASan | **Parzialmente verificato**: assembler non strumentato; nessun fuzzing dei decoder |
| Doppia build pulita | `/Brepro` anche nel collegamento di `7z.dll` | hash a confronto | **Verificato** per la stessa cartella e toolchain; non per cartelle o macchine diverse |
| Explorer: doppio clic, selezione multipla, «Apri con», rimozione | — | `tests/explorer-manual.ps1` | **Non verificato**: da eseguire a mano |
| FAT32, exFAT, ReFS, disco pieno, Program Files, UNC/SMB | — | `tests/admin-tests.ps1` | **Non verificato**: richiede l'amministratore; lo script non è mai stato eseguito |
| Supporti rimovibili, Windows 10 | — | — | **Non verificabile** con questo ambiente |
| Utente standard | — | le prove girano senza elevazione | **Parzialmente verificato**: l'account è membro degli amministratori |

Nessuna funzionalità nuova.

## Difetto introdotto e corretto durante il lavoro

La prima versione del controllo dopo la rinomina riapriva la cartella pubblicata: l'apertura falliva sempre, perché l'handle con diritto di cancellazione non la condivide, e **ogni archivio con un'unica cartella principale dava `unsafe-entry`**. Le prove in processo non lo vedevano (i casi con una sola cartella si aspettavano un rifiuto) e le prove di isolamento usano file singoli; l'ha trovato la suite completa (283/326). Ora il controllo usa lo stesso handle e tre prove nuove verificano che, senza interferenze, si pubblichi (`pubblicazione-unica-cartella`, `-unico-file`, `-piu-elementi`).

## Risultati sul codice finale

| Verifica | Esito |
|---|---|
| Suite completa con `--large` (ambiente reale) | 329/329 |
| Suite con AddressSanitizer, `7z.dll` strumentata | 320/320, nessuna segnalazione |
| Fuzzing, 180 s ciascuno | nomi 304.956, destinazione 42.306, registro 13.081, protocollo 799.975 esecuzioni; nessun errore |
| Concorrenza | `estrazioni-concorrenti`, `avvii-contemporanei`, `assoc-concorrenti`, inserimenti continui: superate |
| Sostituzione di `7z.dll` | verificata |
| Doppia build pulita | tutti gli `.exe` identici; `7z.dll` differiva, corretta con `/Brepro`: poi identica in due compilazioni (`E4A4B8BC…29B7C`) |

`/Brepro` per `7z.dll` è stato aggiunto dopo la suite: cambia solo il collegamento, non i sorgenti.

## Benchmark contro il ciclo 2B (`2448d75`)

`tests/bench.py`, stessa macchina, versioni alternate; mediana di `DeZippa.exe` in ms [scarto interquartile]. **I casi da 4,5 GB hanno una sola misura e il 7z tre: sono solo indicativi.**

| Caso | n | `2448d75` | Correzioni | Differenza |
|---|---|---|---|---|
| Primo avvio | 7 | 457 [13] | 450 [15] | −2% |
| ZIP di pochi KB | 30 | 175 [51] | 161 [59] | −8% |
| ZIP 1 MiB | 30 | 165 [37] | 162 [43] | −2% |
| ZIP 10 MiB | 15 | 160 [24] | 161 [12] | 0% |
| ZIP 100 MiB | 9 | 221 [19] | 212 [31] | −4% |
| ZIP comprimibile 500 MiB | 5 | 2439 [241] | 2569 [145] | +5% |
| ZIP, 2.000 file | 7 | 3400 [554] | 3628 [256] | +7% |
| ZIP64 4500 MiB | 1 | 32112 | 32150 | 0% |
| TAR.GZ 4500 MiB | 1 | 31893 | 32732 | +3% |
| 7z, dizionario 256 MiB | 3 | 1833 [635] | 1802 [723] | −2% |

Nessuna differenza esce dalla dispersione. Con 2.000 file c'è lavoro in più (controllo ripetuto dopo la rinomina): il +7% è compatibile con quel costo ma anche con il rumore, e `dzproto` sullo stesso caso dà il segno opposto.

## Residui

Dopo le prove: nessun processo `DeZippa*` o `dz*` in esecuzione; nessuna chiave `DeZippa*` di prova in `HKCU\Software` e nessun valore in `RegisteredApplications`. Restano, per progetto, il profilo AppContainer e i permessi di lettura. Sotto `build/` le prove lasciano cartelle di appoggio solo dove lo scenario le prevede (pubblicazione rifiutata per oggetti altrui, junction, fuzzing).

## Rischi residui

- Dopo il controllo che segue la rinomina un programma dello stesso utente può ancora cambiare il contenuto; una modifica che conservi dimensione e data non si vede.
- Su FAT32 ed exFAT non c'è controllo della cartella di appoggio.
- Le transazioni del registro appartengono alla famiglia TxF/KTM che Microsoft sconsiglia. Dove il registro è virtualizzato `--register` fallisce senza scrivere.
- Il profilo AppContainer e i permessi di lettura restano: li toglierà il disinstallatore.

## Per chiudere i gate

1. `powershell -ExecutionPolicy Bypass -File tests\explorer-manual.ps1`
2. Da un PowerShell come amministratore: `powershell -ExecutionPolicy Bypass -File tests\admin-tests.ps1`
3. Ripetere `gui-disposizione-*` con la scala dello schermo al 125–200%.
4. Windows 10 e un supporto rimovibile, se disponibili.
