# Architettura (A + DAL)

Sostituisce il documento 04 della fase 1 dove differiscono.

```
dzproto (CLI del prototipo)
   └─ core
       ├─ engine        riconoscimento, DecoderSet, catena di streaming
       ├─ Pipe          tubo limitato tra decompressore e TAR
       ├─ Destination   unico a creare file
       └─ Decoder  ◄─── sevenzip.cpp (adapter) ─── 7z.dll
```

## Decoder Abstraction Layer (`src/core/types.h`)

- `Decoder::Extract(richiesta, sink)`: da file, con ricerca libera e volumi.
- `Decoder::ExtractStream(formato, ByteReader, limiti, sink)`: da flusso sequenziale.
- `EntrySink`: `Begin` / `Write` / `End`.
- `DecoderSet::Use(formato, decoder)`: sostituzione selettiva.

Solo `sevenzip.cpp` include header di 7-Zip. Restano proprie dell'adapter, e andranno riscritte da un decoder sostitutivo: la ricerca dei volumi RAR e il concatenamento dei volumi `.001`.

## TAR compressi

Il decompressore gira in un secondo thread e scrive in un tubo di 1 MiB; il gestore TAR legge dall'altro capo. Se il contenuto non è un TAR si scrive un singolo file. A TAR terminato il flusso viene consumato fino in fondo, così il CRC finale è controllato. Nessun file temporaneo.

## Scrittura e isolamento: due cose diverse

**`Destination` limita dove si scrive; non è una sandbox.** Il DAL separa il codice, non i privilegi: oggi `7z.dll` gira nello stesso processo, con i diritti dell'utente. Un difetto di memoria nel decoder permetterebbe di fare tutto ciò che l'utente può fare, senza passare da `EntrySink`.

Evoluzione prevista (non nel ciclo 1):

1. un processo *worker* con token ristretto o AppContainer, e Job Object per la memoria;
2. riceve gli handle dell'archivio e dei volumi in sola lettura, senza accesso alla rete né scrittura;
3. invia `Begin` / `Write` / `End` e le richieste di password su un canale; il processo principale convalida tutto e scrive.

Il confine è già il `EntrySink`; restano da progettare il protocollo, la richiesta dei volumi e il costo delle copie.

## Confinamento

- Cartella di appoggio nuova, accanto all'archivio; pubblicazione con rinomina relativa che non sostituisce mai.
- Ogni componente è aperto rispetto all'handle del precedente, con `OBJ_DONT_REPARSE`, controllo che non sia un reparse point e senza condivisione in cancellazione. I file si creano con `FILE_CREATE`.
- Percorsi con `..`, assoluti, UNC o con lettera di unità: si annulla l'intera estrazione.
- Limite noto: la pulizia usa percorsi, non handle; non attraversa i reparse point ma non è ancora resistente a una sostituzione contemporanea delle cartelle.

## Limiti di risorse

Byte e voci totali nel core; memoria dei decoder tramite la richiesta di 7-Zip e, come tetto effettivo, un Job Object sul processo (`--max-memory`). Da definire i valori predefiniti del prodotto e un controllo sul rapporto di espansione, **non ancora implementato**.

## Mark of the Web

| Situazione | Comportamento |
|---|---|
| Archivio senza `Zone.Identifier` | nessun marchio |
| NTFS con marchio | copiato su ogni file **prima** della pubblicazione |
| Volume senza stream alternativi (FAT32, exFAT) | si estrae, con avviso `motw-non-supportato` |
| Marchio illeggibile, o scrittura fallita su volume che li supporta | l'estrazione fallisce e viene annullata |
| Cartelle | non marcate |

Legge al massimo 4 KiB di `Zone.Identifier`. L'interfaccia grafica dovrà mostrare l'avviso: proposta, non implementata.

## Residui dopo un arresto forzato

Errori e annullamenti ripuliscono. Se il processo viene terminato, **resta** una cartella `.dezippa-*` (osservato nelle prove) e nessun risultato parziale viene pubblicato.

Proposta, **non implementata**: registro in `%LOCALAPPDATA%\Dezippa` con percorso, volume e identificativo della cartella, più un file di blocco; al successivo avvio si elimina solo ciò che è registrato, non in uso e con identificativo coincidente.
