# Threat model

Aggiornato dopo le correzioni alla review del ciclo 2B; in precedenza dopo il ciclo 2B, in precedenza dopo il ciclo 2 e in precedenza dopo il ciclo 1C (31/12/2026). Sostituisce il [documento 05](fase1/05-threat-model.md).

**Non fidato:** contenuto e nome dell'archivio, voci, metadati, volumi; **il processo worker**; il registro dei residui viene comunque convalidato. **Fidati:** sistema operativo, utente, processo principale e binari installati.

**Obiettivo dell'attaccante:** scrivere o cancellare fuori dalla destinazione, sovrascrivere, eseguire codice, leggere dati dell'utente, comunicare in rete, restare sul sistema, esaurire risorse.

## Archivio ostile

| Minaccia | Contromisura | Stato della verifica |
|---|---|---|
| Traversal, assoluti, UNC, unità | percorso ricostruito a componenti; si annulla tutto | suite; fuzzing dei nomi |
| Nomi riservati, punti e spazi finali, controlli, ADS | rinomina deterministica | suite; fuzzing dei nomi |
| Symlink, hard link, junction nell'archivio | non creati, con avviso | suite, corpus Unix |
| Reparse point inseriti durante l'estrazione | apertura relativa a handle, `OBJ_DONT_REPARSE` | prova con junction; non una prova di carico concorrente |
| Sovrascrittura | cartella di appoggio nuova, `FILE_CREATE`, rinomina senza sostituzione | suite |
| Pulizia che cancella dati altrui | solo oggetti il cui identificativo è stato registrato alla creazione | suite di recupero; fuzzing di destinazione e registro |
| Residui dopo arresto forzato | registro per estrazione, recupero al successivo avvio | suite; non provata l'interruzione di corrente |
| Bombe di decompressione | limiti di byte e voci, rapporto di espansione, memoria, CPU | suite con soglie abbassate |
| Disco pieno | controllo preventivo, riserva libera, controllo periodico, rollback | simulato con la riserva; disco realmente pieno: `tests/admin-tests.ps1`, **non ancora eseguito** |
| Perdita del Mark of the Web | copia su ogni file prima della pubblicazione; letto per intero (oltre 64 KiB si rifiuta); tra i volumi vince la zona meno fidata | suite, NTFS |
| Contenuto più lungo o più corto del dichiarato | confronto per voce nel padre | prove in processo e worker ostile |
| Archivio sostituito durante l'estrazione | un solo handle, senza condivisione in scrittura o cancellazione, per riconoscimento, dimensione, marchio e decoder | revisione del codice |
| Oggetti estranei inseriti o file cambiati nella cartella di appoggio | su NTFS e ReFS ogni oggetto deve essere stato creato da questa estrazione, con dimensione e data invariate; controllo prima e **dopo** la rinomina, con ritorno indietro | prove in processo, 60 giri di inserimenti concorrenti; resta il rischio indicato sotto |

## Worker compromesso (difetto nel decoder)

| Minaccia | Contromisura | Stato della verifica |
|---|---|---|
| Leggere file dell'utente | AppContainer senza capability | sonda: profilo utente, cartella dell'archivio e file vicini negati |
| Scrivere o modificare file e registro | AppContainer; profilo proprio sigillato | sonda: cartelle utente, di sistema, di build e del profilo negate |
| Rete | nessuna capability | sonda: loopback e indirizzo esterno di esempio senza connessione; **traffico non catturato** |
| Avviare processi | criterio sui processi figli e Job a un processo | sonda |
| Agire sul processo principale | integrità e AppContainer | sonda: memoria, handle e terminazione negati |
| Ricevere handle del padre | elenco esplicito di ereditarietà | sonda: nessun handle su file segreto |
| Ottenere altri file | il padre concede solo volumi della serie, in sola lettura | sonda; fuzzing del protocollo |
| Messaggi IPC malformati | macchina a stati e limiti | 23 comportamenti ostili; fuzzing del lettore |
| Bloccare il padre | il tempo di attesa si misura per messaggio intero, non per lettura; limite CPU, annullamento | suite; worker ostile `trickle` |
| Falsificare l'esito | esiti del padre non accettati, annullamento compreso | ogni valore dell'enumerazione |

## Frontend e integrazione con la shell (ciclo 2)

| Minaccia | Contromisura | Stato della verifica |
|---|---|---|
| Decoder nel processo con interfaccia | `DeZippa.exe` usa lo stesso `dzcore`: `7z.dll` solo nel worker | prova sui moduli caricati |
| Nome di file usato come comando o formato | si passa tra virgolette; nei testi è solo sostituito a `%1` | percorsi Unicode e con spazi; vedi riga seguente |
| Nome ingannevole nelle finestre | controlli e caratteri di direzione mostrati come `[U+202E]`; nomi lunghi accorciati al centro | prove in processo, GUI, fuzzing; i caratteri simili tra alfabeti diversi restano |
| Password nell'interfaccia | campo mascherato, buffer e campo azzerati, mai su disco o riga di comando | revisione del codice; la memoria interna del controllo Windows non è sotto il nostro controllo |
| Un altro processo dello stesso utente che pilota le finestre | nessuna: può già leggere gli stessi file | accettato |
| Sostituzione delle scelte dell'utente | si scrive solo in `OpenWithProgids` e chiavi proprie | confronto del registro prima e dopo |
| Chiave di avvio che punta a un binario sostituito | installare in una cartella non scrivibile da altri | installer per utente in una cartella dell'utente; in portable vale la protezione della cartella |
| Volume successivo al primo che pubblica la sola coda | rifiuto se l'indice del volume RAR non è zero | suite RAR5; RAR4 non provato |
| Risultati parziali dopo chiusura forzata | pubblicazione finale con rinomina; recupero al successivo avvio | prova con terminazione del processo |

## Altri

| Minaccia | Contromisura | Stato della verifica |
|---|---|---|
| Esposizione della password | solo stdin e pipe anonima, buffer azzerati | revisione; la memoria di 7-Zip non è controllabile |
| DLL planting | dipendenze solo da System32; `7z.dll` da percorso assoluto | revisione; nessuna prova con DLL esca |

## Rischio residuo

- **Lettura di ciò che è concesso a tutti i pacchetti** (`C:\Windows`, `C:\Program Files`) resta possibile; senza rete non può uscire se non nel contenuto estratto.
- Un worker compromesso può **alterare il contenuto** estratto dall'archivio in corso, password compresa se gliel'ha chiesta. Il Mark of the Web resta applicato dal padre.
- Un difetto del kernel o dei servizi raggiungibili da un AppContainer permetterebbe di uscire dall'isolamento.
- `7z.dll` si carica dalla cartella dell'applicazione senza verifica di firma (sostituibilità LGPL): chi può scrivere in quella cartella controlla il decoder, che resta però isolato.
- Un worker compromesso che invia messaggi validi molto piccoli, uno ogni poco meno di 120 s, non fa scattare il timeout: serve l'annullamento. non fa scattare il timeout: serve l'annullamento.
- Il profilo AppContainer e i due permessi di lettura restano dopo l'uso; la rimozione spetterà al disinstallatore.
- Un programma dello stesso utente può ancora cambiare la cartella di appoggio **dopo** il controllo successivo alla rinomina, o modificare un file conservandone dimensione e data. o cambiare file nella cartella di appoggio tra il controllo e la pubblicazione, o modificare il contenuto di un file già scritto.
- Un volume successivo con più di un nome (collegamento fisico) è rifiutato anche se legittimo; il volume principale può essere un collegamento fisico, perché lo ha scelto l'utente. a un altro file dell'utente, preparato nella stessa cartella, viene letto dal decoder.
- Un arresto tra la creazione di un file e la sua registrazione lo lascia sul disco: viene conservato, mai cancellato per errore.
- Se la cartella di appoggio è sostituita prima che il suo identificativo sia registrato, il recupero la rimuove solo se vuota.
- FAT32 ed exFAT: niente Mark of the Web, niente recupero automatico e niente controllo della cartella di appoggio. e niente recupero automatico.
- Il registro contiene il percorso della cartella dell'archivio (non nomi dei file né password) e viene cancellato a fine estrazione.
- Un programma con i diritti dell'utente può manomettere file, registro e permessi: non è un attaccante da cui ci si possa difendere.
