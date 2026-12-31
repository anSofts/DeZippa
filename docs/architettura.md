# Architettura (A + DAL, decoder isolato)

Sostituisce il documento 04 della fase 1 dove differiscono.

```
dzproto (processo principale)                    DeZippaWorker.exe (AppContainer, Job)
  engine       riconosce, coordina                 main        protocollo, sink remoto
  Destination  unico a creare file                 decode      DecoderSet, TAR in streaming
  host         apre archivio e volumi     ◄pipe►   Pipe        tubo tra decompressore e TAR
  serve        convalida ogni messaggio            sevenzip    adapter
  sandbox      avvia il worker                     7z.dll
```

| Libreria | Contenuto | Collegata a |
|---|---|---|
| `dzipc` | protocollo | entrambi |
| `dzdetect` | riconoscimento del formato | entrambi |
| `dzcore` | destinazione, registro, percorsi, lanciatore, lettore del protocollo | processo principale |
| `dzdecode` | decodifica e adapter 7-Zip | worker |

Il processo principale non contiene l'adapter e non carica `7z.dll` (verificato sui moduli caricati durante un'estrazione).

## Applicazione (`src/gui`)

`DeZippa.exe` e `dzproto.exe` sono due facce dello stesso `dzcore`: stesse regole di destinazione, limiti e isolamento.

- Ogni argomento è un archivio; si estraggono uno alla volta. Esplora file avvia un processo per archivio.
- L'estrazione gira in un thread; il thread dell'interfaccia mostra la finestra solo dopo 500 ms, senza attivarla, e legge l'avanzamento da due contatori atomici. La barra è determinata solo se l'archivio dichiara il totale.
- La password si chiede quando il worker la richiede. Se è errata, il tentativo è già annullato per intero e si ripete l'estrazione con una nuova richiesta.
- Annulla, Esc, chiusura della finestra e rinuncia alla password segnalano lo stesso evento usato dalla CLI: il worker è terminato e l'uscita è annullata. Nessun messaggio.
- Testi e dialoghi stanno in `resources/ui.rc`: una traduzione aggiunge un blocco `LANGUAGE`. Il manifest dichiara `asInvoker`, controlli comuni 6, DPI per monitor e percorsi lunghi.

Le associazioni per utente sono descritte in [associazioni-windows.md](associazioni-windows.md). Di un RAR si accetta solo il primo volume.

Codice di uscita: il valore di `dz::Status` (0 riuscito, 1 annullato), 64 senza argomenti.

Dopo un'estrazione riuscita c'è un avviso solo in due casi: collegamenti presenti nell'archivio e non creati; archivio scaricato da Internet su un volume che non può conservare il marchio. Gli altri avvisi (recupero o registro non disponibili) sono diagnostici e restano alla sola CLI. Il recupero dei residui avviene **dopo** l'estrazione, perché una cartella di rete irraggiungibile annotata nel registro non ritardi l'apertura.

**Proprietà dei dati tra i due thread** (documentata anche in `main.cpp`): percorso, nome ed eventi sono scritti prima di avviare il thread; l'avanzamento è atomico; password e richiesta di ripetizione passano attraverso gli eventi; esito e avvisi si leggono solo dopo `join`. Il punto di non ritorno è la pubblicazione: da lì annullare non ha effetto.

**Nomi mostrati:** ogni testo che contiene il nome di un archivio passa da `paths::Display`; il percorso usato sul disco non cambia.

## Decoder Abstraction Layer (`src/core/types.h`)

- `Decoder::Extract(richiesta, sink)`: da volumi forniti, con ricerca libera.
- `Decoder::ExtractStream(formato, ByteReader, limiti, sink)`: da flusso sequenziale.
- `VolumeSource::Open(nome)`: il decoder chiede volumi per nome e riceve handle; non conosce percorsi.
- `EntrySink`: `Expect` / `Begin` / `Write` / `End`. Nel worker è remoto, nel padre è `Destination`.
- `DecoderSet::Use(formato, decoder)`: sostituzione selettiva.

Solo `sevenzip.cpp` include header di 7-Zip. Restano proprie dell'adapter, e andranno riscritte da un decoder sostitutivo: la ricerca dei volumi RAR e il concatenamento dei volumi `.001`.

## Isolamento del decoder

Il worker si considera compromettibile. Requisito: [decisione 0002](decisioni/0002-isolamento-dei-decoder.md). Protocollo: [protocollo-ipc.md](protocollo-ipc.md).

| Misura | Dettaglio |
|---|---|
| AppContainer senza capability | profilo per utente `anSofts.DeZippa.Worker`, creato al primo uso, senza amministratore |
| Profilo sigillato | tolti al pacchetto i permessi su cartella e chiave di registro proprie |
| Handle | solo le due pipe ereditate; archivio e volumi duplicati in sola lettura |
| Job Object | un solo processo, memoria, tempo di CPU, chiusura con il padre, restrizioni dell'interfaccia |
| Mitigazioni | niente processi figli, niente codice dinamico, niente punti di estensione, niente immagini remote o a bassa integrità, controllo stretto degli handle, ASLR, CFG, CET |
| DLL | dipendenze solo da System32 (`/DEPENDENTLOADFLAG`); `7z.dll` da percorso assoluto |
| Ambiente | solo `SystemRoot` e la cartella del profilo (più `TEMP`/`TMP` aggiunte da Windows) |
| Nessuna alternativa | se l'ambiente isolato non si può creare, non si estrae (`isolation-unavailable`) |

Per caricare il proprio eseguibile e `7z.dll`, il padre aggiunge a quei due file un permesso di lettura ed esecuzione per il solo AppContainer. Se il permesso c'è già (per il nostro SID o per tutti i pacchetti, come in `Program Files`) non tocca nulla; se non c'è e non si può aggiungere, non si estrae (`isolation-unavailable`).

Se `7z.dll` manca, non è compatibile o non si carica, l'esito è `decoder-unavailable`. Nessun controllo di hash o firma a tempo di esecuzione: la DLL deve restare sostituibile (LGPL). La provenienza è fissata dal sorgente: `third_party/7zip.lock.json` (versione 26.07 e commit) e `third_party/7zip.sha256` (impronta di ogni file).

### Che cosa il worker può ancora fare

Un AppContainer non è un mondo vuoto:

- legge ciò che Windows concede a tutti i pacchetti (`C:\Windows`, `C:\Program Files`);
- può creare un socket in ascolto, ma senza capability non riceve né apre connessioni;
- legge gli archivi e i volumi che gli sono stati consegnati, e la password se l'ha chiesta;
- può produrre contenuto falso per l'archivio in corso: l'isolamento non garantisce la correttezza dell'output;
- consuma CPU e memoria entro i limiti del Job.

## TAR compressi

Nel worker il decompressore gira in un secondo thread e scrive in un tubo di 1 MiB; il gestore TAR legge dall'altro capo. Se il contenuto non è un TAR si scrive un singolo file. A TAR terminato il flusso viene consumato fino in fondo, così il CRC finale è controllato. Nessun file temporaneo.

## Confinamento della scrittura

- Cartella di appoggio nuova, accanto all'archivio; pubblicazione con rinomina relativa che non sostituisce mai. Il contenuto si ricontrolla dopo la rinomina; se non corrisponde, si torna indietro.
- Ogni componente è aperto rispetto all'handle del precedente, con `OBJ_DONT_REPARSE`, controllo che non sia un reparse point e senza condivisione in cancellazione. I file si creano con `FILE_CREATE`.
- Percorsi con `..`, assoluti, UNC o con lettera di unità: si annulla l'intera estrazione.
- Pulizia e rollback sono relativi agli handle ed eliminano solo gli oggetti registrati alla creazione.

## Limiti di risorse

Byte, voci, rapporto di espansione e spazio libero sono controllati dal processo principale, indipendentemente tra loro; il rapporto usa le dimensioni dei volumi che il padre ha aperto. La memoria è limitata nel worker dalla richiesta di 7-Zip (RAR), dal dizionario dichiarato (XZ) e, come tetto effettivo, dal Job Object, necessario per il 7z. Valori predefiniti nel [ciclo 1B](ciclo1b/README.md), rivalidati nel [ciclo 1C](ciclo1c/README.md).

## Risorse grafiche

`resources/resources.cmake` genera per ogni eseguibile un `.rc` da `resources/dezippa.rc.in` (icone e VERSIONINFO) a partire da `assets/icons/`. Gruppo 1: applicazione; 101 e 102: archivio chiaro e scuro, in `DeZippa.exe` e `dzproto.exe`, per le future associazioni (non registrate). `assets/branding/` e `assets/marketing/` non entrano nei binari. `tests/resource_tests.py` confronta le risorse compilate con i file ICO.

## Mark of the Web

| Situazione | Comportamento |
|---|---|
| Archivio senza `Zone.Identifier` | nessun marchio |
| NTFS con marchio | copiato su ogni file **prima** della pubblicazione |
| Volume senza stream alternativi (FAT32, exFAT) | si estrae, con avviso `motw-non-supportato` |
| Marchio illeggibile, o scrittura fallita su volume che li supporta | l'estrazione fallisce e viene annullata |
| Cartelle | non marcate |

Legge al massimo 4 KiB di `Zone.Identifier`. `DeZippa.exe` non mostra l'avviso.

## Residui dopo un arresto forzato

Ogni estrazione tiene un registro in `%LOCALAPPDATA%\Dezippa\journal`: cartella dell'archivio, nome della cartella di appoggio e identificativi di ciò che viene creato, bloccato finché il processo vive. All'avvio successivo si elimina solo ciò che coincide per identificativo; il resto resta dov'è. Solo NTFS e ReFS.
