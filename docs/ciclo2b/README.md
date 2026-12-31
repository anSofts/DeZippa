# Ciclo 2B — Irrobustimento di sicurezza e affidabilità

Data: 31/12/2026. Commit di partenza: `3720311` (ciclo 2). Ramo: `hardening/ciclo-2b`. Nessun push, nessuna unione in `main`, nessun rilascio.

Architettura invariata: nessuna dipendenza, backend, servizio o processo nuovo; 7-Zip non modificato; protocollo IPC alla versione 1.

## Metodo

Ogni finding è stato verificato sul codice, lungo la catena di chiamate. Per i difetti riproducibili la prova è stata scritta **prima** della correzione: sul codice del ciclo 2, 10 prove su 16 fallivano (ciclo di vita del protocollo, cartella di appoggio, Mark of the Web, nomi NT). Le correzioni senza prova specifica sono indicate come «revisione».

Gravità: **alta** = perdita di dati, di un confine di sicurezza o di configurazione dell'utente in condizioni realistiche; **media** = richiede un worker compromesso, un programma concorrente o un guasto raro; **bassa** = difesa in profondità o diagnostica.

## Sintesi

29 finding esaminati: 19 confermati (di cui F-14 rinviato e documentato), 4 parzialmente confermati (F-02, F-03, F-10, F-15), F-05 falso positivo salvo un caso minore, 3 falsi positivi (F-12, F-19, F-24), 2 già risolti (F-09, F-20). Trovati inoltre 2 difetti nuovi (N-01, N-02).

## Matrice dei finding

| ID | Finding | Esito verifica | Gravità effettiva | Evidenza | Correzione | Test | Stato |
|---|---|---|---|---|---|---|---|
| F-01 | Registrazione parziale delle associazioni | Confermato | Media | `associations.cpp`, `Register`: la catena `ok = ok && Set(...)` si fermava senza ripristino | Ripristino compensativo, elenco delle chiavi create, mutex | `assoc-ripristino-*`, errore iniettato a ogni scrittura | Corretto |
| F-02 | La rimozione tocca configurazione altrui | Parzialmente confermato | Media | `Unregister`: `RegDeleteTreeW` sulle proprie chiavi (cancellava aggiunte altrui al loro interno); chiavi di estensione vuote preesistenti eliminate | Solo valori propri; chiavi solo se vuote e create da noi | `assoc-modifiche-successive-conservate`, `assoc-configurazione-altrui` | Corretto |
| F-03 | Quoting del comando e percorsi particolari | Parzialmente confermato | Bassa | Quoting corretto; un `%` nel percorso di installazione sarebbe interpretato dalla shell (dedotto, non provato in Explorer) | Registrazione rifiutata | `assoc-percorso-con-segnaposto-rifiutato` | Corretto |
| F-04 | Dimensione dichiarata e byte ricevuti non confrontati | Confermato | Media | `serve.cpp`: nessun conteggio per voce | Conteggio senza overflow; eccesso o chiusura anticipata = `corrupt` | `ipc-dati-oltre-il-dichiarato`, `ipc-voce-chiusa-troppo-presto`, worker ostile `size-long`/`size-short` | Corretto |
| F-05 | Macchina a stati del protocollo | Falso positivo, tranne `Line` | Bassa | Ordine, limiti, messaggi ignoti, annidamento e troncamento già controllati; `Line` era accettata anche senza richiesta | `Line` solo se richiesta | `ipc-diagnostica-solo-se-richiesta` | Corretto |
| F-06 | Il worker può simulare esiti del padre | Confermato (`cancelled`) | Media | `FromWorker` accettava `Cancelled`: fallimento silenzioso | Elenco esplicito degli esiti del worker | `ipc-esiti-riservati-al-padre` (tutti i valori), `ostile-forged-*` | Corretto |
| F-07 | Errori di `GrantRead` ignorati | Confermato | Bassa | `sandbox.cpp`: risultati non controllati | Verifica dell'accesso esistente, poi concessione; altrimenti `isolation-unavailable` | `acl-non-modificabile`, `acl-gia-sufficiente` | Corretto |
| F-08 | 7z.dll assente o incompatibile: diagnosi errata | Confermato | Bassa | Il worker rispondeva «formato non supportato» | Esito `decoder-unavailable` | `dll-assente`, `dll-non-valida` | Corretto |
| F-09 | Provenienza e sostituibilità di 7z.dll | Già risolto | — | `third_party/7zip.lock.json`, `7zip.sha256`, `scripts/verify-dll-replacement.ps1`; caricamento solo nel worker | Nessuna | `decoder-solo-nel-worker`, sostituzione della DLL | Invariato |
| F-10 | Diritti degli handle dei volumi | Parzialmente confermato | Bassa | Duplicati con `FILE_GENERIC_READ` | Solo dati, attributi e sincronizzazione | sonda: diritti dell'handle ricevuto | Corretto |
| F-11 | Primitive di sincronizzazione del guardiano non controllate | Confermato | Media | `Watchdog`: `CreateEventW` non verificata; con `WAIT_FAILED` la sorveglianza cessava | Estrazione rifiutata o worker terminato | revisione | Corretto, non provato |
| F-12 | Broker dei volumi: nomi ambigui, ADS, reparse | Falso positivo | — | `IsVolumeName` ammette solo i nomi della serie; apertura con sola condivisione in lettura | Nessuna | `volumi-nomi-ambigui-rifiutati`, fuzzing | Invariato |
| F-13 | Riapertura dei file cloud: finestra di sostituzione | Confermato | Bassa | `host.cpp`: seconda apertura per percorso senza confronto | Confronto degli identificativi, primo handle tenuto aperto | revisione (manca un file cloud di prova) | Corretto, non provato |
| F-14 | Volume successivo come collegamento fisico a un altro file | Confermato | Bassa | Richiede di poter già scrivere nella cartella dell'archivio | Nessuna: un collegamento fisico non si distingue dall'originale | — | Rinviato, documentato |
| F-15 | Troncamento a 16 bit in `UNICODE_STRING` | Parzialmente confermato | Bassa | I nomi dell'archivio sono ≤ 255; il nome della cartella di appoggio letto dal registro no | `OpenAt` rifiuta oltre 32.767; registro ≤ 255 | `fs-nome-troppo-lungo-rifiutato` | Corretto |
| F-16 | Classificazione degli errori | Confermato | Bassa | `Destination::Begin` declassava `UnsafeEntry` a `IoError` (introdotto nel ciclo 2); `GetLastError` letto dopo altri oggetti | Corretti | revisione (il ramo non è raggiungibile dalle prove); `gui-errore-accesso-negato` | Corretto |
| F-17 | Identità dell'archivio tra riconoscimento, marchio e decoder | Confermato | Media | Quattro aperture per percorso | Un solo handle per tutta l'estrazione | suite del Mark of the Web sul percorso nuovo; sostituzione concorrente: revisione | Corretto |
| F-18 | Oggetti estranei pubblicati dalla cartella di appoggio | Confermato | Media | `Publish` rinominava tutto il contenuto | Controllo degli identificativi prima di pubblicare (NTFS, ReFS) | `staging-oggetto-estraneo`, `-interno` | Corretto con rischio residuo |
| F-19 | Compatibilità delle API NT | Falso positivo | — | Strutture e allineamento corretti; `OBJ_DONT_REPARSE` richiede Windows 10 1709 e fallisce in modo chiuso | Nessuna | — | Documentato |
| F-20 | Registro dei residui: troncamento, identità, concorrenza | Già risolto | — | `journal.cpp` e fuzzing | Vedi F-15 | suite di recupero, fuzzing | Invariato |
| F-21 | Mark of the Web troncato a 4 KiB | Confermato | Media | Una sola lettura di 4.096 byte | Lettura completa fino a 64 KiB, oltre si rifiuta | `motw-lungo-*`, `motw-oltre-il-limite-*` | Corretto |
| F-22 | Volumi con provenienze diverse | Confermato | Media | Solo il marchio del primo volume | Vince la zona meno fidata | `motw-dal-volume-piu-restrittivo` | Corretto |
| F-23 | Avvisi di sicurezza invisibili nella GUI | Confermato | Bassa | Collegamenti saltati e marchio non applicabile senza messaggio | Avviso solo in questi due casi | `gui-collegamenti-segnalati`; marchio non applicabile: revisione | Corretto |
| F-24 | Corse tra thread nel frontend | Falso positivo | — | Accessi ordinati da eventi, atomici o `join` | Contratto documentato in `main.cpp` | — | Invariato |
| F-25 | Errori di risorse nel frontend | Confermato | Bassa | Eventi e thread non verificati (ciclo di attesa a vuoto, `terminate`); dialogo non creato trattato come annullamento | RAII, esiti controllati | revisione | Corretto, non provato |
| F-26 | Copie della password non azzerate | Confermato | Bassa | Annullamento, `move` di stringhe corte, buffer di ricezione del worker | Azzeramento per intera capacità, buffer svuotati | `segreti-azzerata-tutta-la-capacita`; il resto revisione | Corretto |
| F-27 | Nomi ingannevoli con caratteri bidirezionali | Confermato | Media | Nome dell'archivio mostrato com'era | `paths::Display` | `nomi-*`, `gui-nome-ingannevole-neutralizzato`, fuzzing | Corretto |
| F-28 | `Seek` dell'adapter: overflow con segno e origine non valida | Confermato | Bassa | `sevenzip.cpp` | Controlli ed errore | revisione | Corretto, non provato |
| F-29 | Adapter: `PROPVARIANT` copiabile, ordine di distruzione | Confermato | Bassa | Copia implicita con distruttore; sessione distrutta prima dell'archivio | Copia vietata; ordine invertito | compilazione, suite ASan | Corretto |

### Difetti nuovi, non presenti nelle review

| ID | Finding | Gravità | Evidenza | Correzione | Test | Stato |
|---|---|---|---|---|---|---|
| N-01 | Avvii contemporanei del worker falliti (`isolation-unavailable`) | Media | Riprodotto: circa 1 su 60 con 4 processi insieme, errori 5, 3 e `0x8000FFFF` alla preparazione del profilo | Preparazione serializzata; profilo creato solo se manca | `avvii-contemporanei` (240 avvii); 1.200 su 1.200 nella verifica | Corretto |
| N-02 | Il recupero dei residui precedeva l'estrazione nella GUI | Bassa | Un percorso di rete irraggiungibile nel registro avrebbe ritardato ogni apertura (dedotto dal codice) | Recupero dopo l'estrazione | revisione | Corretto, non provato |

## Risultati

| Verifica | Esito | Codice su cui è stata fatta |
|---|---|---|
| Suite completa con `--large` | 306/306 | codice finale dell'applicazione; dopo è cambiata solo una funzione di una prova unitaria |
| Suite con AddressSanitizer | 297/297, nessuna segnalazione; `limite-memoria-decoder` non applicabile ai binari strumentati, prove grandi non incluse | codice finale |
| Prove in processo (`dz_unit_test`) | 31/31, anche con ASan | codice finale |
| Fuzzing, 181 s ciascuno | nomi 254.448, destinazione 35.660, registro 12.461, protocollo 512.201 esecuzioni; nessun errore | codice finale |
| Avvii contemporanei | 1.200/1.200 nella verifica della correzione; 240 nella suite | |
| Sostituzione di `7z.dll` | `verify-dll-replacement.ps1`: DLL ricompilata e modificata caricata dagli stessi eseguibili | codice finale |
| Doppia build pulita | **non eseguita**: rinviata alla validazione della release | |

Errori trovati durante la validazione e risolti: il fuzzer dei nomi ha trovato che `IsVolumeName` accettava un nome con carattere NUL identico al principale (non raggiungibile da un file reale; ora rifiutato, con prova); la prima passata ASan ha segnalato una lettura voluta oltre la lunghezza in una prova unitaria (difetto della prova, non dell'applicazione).

`7z.dll` usata (7-Zip 26.07 non modificato), SHA-256 `600f6f53a4fa797faa8496ed421a6cad4d3f39bc68b8393a320bc5e17af93803`.

### Benchmark contro il ciclo 2

`tests/bench.py`, stessa macchina, antivirus e isolamento attivi, versioni alternate. Mediana di `DeZippa.exe` in millisecondi [scarto interquartile]. Il riferimento è il commit `3720311` ricompilato. **I casi da 4,5 GB hanno una sola misura e il 7z da 256 MiB tre: sono indicativi e non permettono di distinguere differenze piccole dal rumore.**

Primo avvio (copia mai eseguita dei binari, 7 misure): ciclo 2 447 ms [46], 2B 433 ms [55].

| Caso | File | Compresso | Estratto | Rapporto | n | Ciclo 2 | 2B | Differenza |
|---|---|---|---|---|---|---|---|---|
| ZIP di pochi KB | 1 | 2,3 KB | 4 KiB | 1,8 | 30 | 220 [90] | 180 [65] | −18% |
| ZIP 1 MiB | 1 | 0,5 MB | 1 MiB | 2 | 30 | 193 [55] | 176 [56] | −9% |
| ZIP 10 MiB | 1 | 5,3 MB | 10 MiB | 2 | 15 | 216 [75] | 187 [79] | −13% |
| ZIP 100 MiB | 1 | 52,6 MB | 100 MiB | 2 | 9 | 248 [24] | 212 [22] | −15% |
| ZIP comprimibile | 1 | 0,5 MB | 500 MiB | 1029 | 5 | 2300 [174] | 2399 [136] | +4% |
| ZIP, 2.000 file | 2000 | 0,25 MB | 1,9 MB | 7,7 | 7 | 2898 [654] | 2702 [230] | −7% |
| ZIP64 4500 MiB | 1 | 45,6 MB | 4,7 GB | 103 | **1** | 30265 | 28676 | −5% |
| TAR.GZ 4500 MiB | 1 | 45,6 MB | 4,7 GB | 104 | **1** | 27551 | 30050 | +9% |
| 7z, dizionario 256 MiB | 1 | 47 KB | 300 MiB | 6684 | 12 | 1222 [13] | 1207 [544] | −1% |

Il 7z, alla prima passata con 3 misure, dava +48% (scarto di oltre un secondo): ripetuto con 12 misure le mediane coincidono, con picchi isolati fino a 1,9 s in entrambe le versioni. Il +9% del TAR.GZ viene da una misura sola, con lo ZIP64 della stessa taglia a −5%: non è stato né confermato né escluso, e va rimisurato alla validazione della release.

Il doppio clic in Explorer e l'avvio a cache fredda (serve un riavvio) non sono misurati. La memoria di padre e worker è invariata (2,2 MB e 3,1–3,6 MB di commit). Nei casi ripetuti non emergono regressioni; l'avvio del worker scende da circa 60 a circa 32 ms perché il profilo AppContainer non viene più ricreato a ogni estrazione (effetto della correzione N-01). Il +4% sull'archivio comprimibile da 500 MiB è dentro la dispersione.


## File modificati

- Core: `src/core/{destination,engine,fs,host,journal,paths,sandbox,serve,types}`, `src/ipc/protocol.h`
- Worker, adapter, CLI: `src/worker/{main,sevenzip}.cpp`, `src/cli/main.cpp`
- Frontend: `src/gui/{main,associations,resource.h}`, `resources/ui.rc`
- Prove: `tests/unit_test.cpp` e `tests/bench.py` (nuovi), `run_prototype_tests.py`, `isolation_tests.py`, `gui_tests.py`, `probe_worker.cpp`, `fuzz/fuzz_names.cpp`, `CMakeLists.txt`
- Documenti: `README.md`, `docs/{architettura,associazioni-windows,protocollo-ipc,threat-model}.md`, questo rapporto

Cambi di comportamento visibili: nuovo esito `decoder-unavailable` (15); un archivio le cui voci non rispettano le dimensioni dichiarate ora fallisce; `--register` rifiuta percorsi con `%` e distingue il ripristino incompleto (codice 2); un avviso dopo l'estrazione per collegamenti saltati o marchio non conservabile.

## Limiti dell'ambiente e verifiche di rilascio

| Verifica | Stato | Motivo |
|---|---|---|
| Doppio clic reale in Explorer | Provato sulla build del ciclo 2 (ZIP), non sulla 2B | richiede l'utente |
| Selezione multipla, «Apri con», app predefinite, icone chiare e scure | Non provato | richiede prova manuale |
| DPI 125–200%, più monitor, lettore di schermo, contrasto elevato | Non provato | richiede prova manuale o hardware |
| Windows 10, ARM64 | Non provato | ambiente non disponibile (compilato solo x64) |
| Program Files, utente standard, più utenti | Non provato | richiede installazione o altri account; il caso dei permessi non modificabili è simulato |
| Antivirus di terzi, accesso controllato alle cartelle | Non provato | non configurati |
| UNC/SMB, supporti rimovibili, FAT32/exFAT, ReFS, disco realmente pieno | Non provato | ambienti non disponibili |
| Traffico di rete del worker (DNS, IPv6) | Non catturato | richiede strumenti di rete |
| Guasto delle primitive di sincronizzazione | Non simulato | servirebbero punti di iniezione nel codice |
| Fuzzing del worker, strumentazione dei decoder | Non fatto | `7z.dll` non è strumentata |
| Doppia build pulita | Rinviata | decisione del responsabile del progetto: alla validazione della release |
| Firma, installer, disinstallatore, rimozione di profilo e permessi | Fuori dal ciclo | |

## Rischi residui

- Un programma dello stesso utente può ancora inserire o alterare file nella cartella di appoggio nell'intervallo tra il controllo e la rinomina. Il controllo può inoltre fallire per errore se qualcosa (per esempio Esplora file) crea un file dentro la cartella di appoggio nascosta mentre si estrae.
- Su FAT32 ed exFAT il controllo della cartella di appoggio non c'è; il comportamento del rollback con identificativi instabili non è stato provato.
- Il ripristino delle associazioni non è una transazione contro l'arresto del processo.
- Restano fuori controllo le copie della password nel controllo di modifica di Windows, nella `BSTR` e dentro 7-Zip.
- `7z.dll` non è strumentata: ASan e fuzzing riguardano il codice di DeZippa. Non è stato aggiunto un bersaglio di fuzzing per l'adapter: senza strumentare la DLL la copertura sarebbe cieca.
- Caratteri simili tra alfabeti diversi nei nomi non sono segnalati.
