# Threat model

Aggiornato dopo il ciclo 1B (31/12/2026). Sostituisce il [documento 05](fase1/05-threat-model.md).

**Non fidato:** contenuto e nome dell'archivio, voci, metadati, volumi; il registro dei residui viene comunque convalidato. **Fidati:** sistema operativo, utente, binari installati.

**Obiettivo dell'attaccante:** scrivere o cancellare fuori dalla destinazione, sovrascrivere, eseguire codice, esaurire risorse.

| Minaccia | Contromisura | Stato della verifica |
|---|---|---|
| Traversal, assoluti, UNC, unità | percorso ricostruito a componenti; si annulla tutto | suite; fuzzing dei nomi |
| Nomi riservati, punti e spazi finali, controlli, ADS | rinomina deterministica | suite; fuzzing dei nomi |
| Symlink, hard link, junction nell'archivio | non creati, con avviso | suite, corpus Unix |
| Reparse point inseriti durante l'estrazione | apertura relativa a handle, `OBJ_DONT_REPARSE` | prova con junction; non una prova di carico concorrente |
| Sovrascrittura | cartella di appoggio nuova, `FILE_CREATE`, rinomina senza sostituzione | suite |
| Pulizia che cancella dati altrui | solo oggetti il cui identificativo è stato registrato alla creazione; mai per percorso; mai attraverso reparse point | suite di recupero; fuzzing di destinazione e registro |
| Residui dopo arresto forzato | registro per estrazione, recupero al successivo avvio | suite (8 casi); non provata l'interruzione di corrente |
| Bombe di decompressione | limiti assoluti di byte e voci, rapporto di espansione indipendente, memoria | suite con soglie abbassate |
| Disco pieno | controllo preventivo, riserva libera, controllo periodico, rollback | simulato con la riserva; **disco realmente pieno non provato** |
| Dizionari enormi | richiesta di 7-Zip (RAR), dizionario dichiarato (XZ), Job Object (tetto effettivo, necessario per 7z) | suite e prove grandi |
| Perdita del Mark of the Web | copia su ogni file prima della pubblicazione | suite, NTFS |
| Esposizione della password | solo stdin nella CLI, buffer azzerati nell'adapter | revisione; la memoria di 7-Zip non è controllabile |
| DLL planting | `7z.dll` da percorso assoluto, ricerca limitata | revisione; nessuna prova con DLL esca |
| Difetto di memoria in `7z.dll` | versione aggiornata; **isolamento: ciclo 1C, non implementato** | nessun fuzzing dei parser di 7-Zip |

## Rischio residuo

- **Il decoder gira con i diritti dell'utente** fino al ciclo 1C.
- Un arresto tra la creazione di un file e la sua registrazione lo lascia sul disco: viene conservato, mai cancellato per errore.
- Se la cartella di appoggio è sostituita prima che il suo identificativo sia registrato, il recupero la rimuove solo se vuota.
- FAT32 ed exFAT: niente Mark of the Web e niente recupero automatico (identificativi non stabili).
- Il registro contiene il percorso della cartella dell'archivio (non nomi dei file né password), in `%LOCALAPPDATA%\Dezippa\journal`, e viene cancellato a fine estrazione.
- Un programma con i diritti dell'utente può manomettere file e registro: non è un attaccante da cui ci si possa difendere.
