# 05 — Threat model

**Non fidato:** contenuto e nome dell'archivio, nomi e metadati delle voci, volumi successivi. **Fidati:** sistema operativo, utente, binari installati.

**Obiettivo dell'attaccante:** scrivere fuori dalla destinazione, sovrascrivere dati, eseguire codice (anche sfruttando il motore), esaurire risorse.

Le protezioni stanno nella *destinazione sicura*, quindi valgono con qualsiasi motore. Tutte sono da implementare e provare.

| Minaccia | Contromisura | Verifica |
|---|---|---|
| Zip Slip, `..`, percorsi assoluti, UNC, `\\?\`, lettere di unità | il percorso è ricostruito componente per componente; si rifiuta ciò che non è un nome semplice | unit + fuzz |
| Nomi riservati (`CON`, `NUL`, `COM1`…), punto o spazio finale, caratteri di controllo | rinomina deterministica | unit |
| Alternate Data Streams (`file:stream`) | `:` mai ammesso in un componente | unit |
| Symlink, hard link, junction | non vengono creati; ogni livello è aperto senza seguire reparse point e controllato | integrazione |
| Sostituzione della cartella durante l'estrazione (race) | creazione relativa a handle già verificati; `CREATE_NEW` | stress test |
| Collisioni per maiuscole/minuscole o normalizzazione Unicode | decide il filesystem: `CREATE_NEW` fallisce e si rinomina | integrazione |
| Sovrascrittura di file esistenti | cartella di appoggio nuova e spostamento senza sostituzione | integrazione |
| Decompression bomb | tetti su byte totali, rapporto di espansione, numero di voci, profondità; oltre soglia si chiede conferma o si interrompe | test con bombe generate |
| Disco pieno | controllo preventivo quando la dimensione è nota, gestione dell'errore e rollback | disco virtuale piccolo |
| Vulnerabilità nel parser di `7z.dll` | versione aggiornata, mitigazioni del compilatore, nessun privilegio elevato | fuzz, monitoraggio CVE |
| DLL planting (l'exe parte in cartelle non fidate, es. Download) | `7z.dll` caricata solo da percorso assoluto accanto all'exe; `SetDefaultDllDirectories` | e2e con DLL esca |
| Mark of the Web perso | `Zone.Identifier` dell'archivio copiato su ogni file estratto, dal nostro codice | e2e |
| Esecuzione automatica | nessuna apertura di ciò che si estrae | revisione |
| Password esposta | mai su disco, log o riga di comando (la CLI la chiede o legge da stdin) | revisione + test |

## Rischio residuo

- Un difetto di corruzione della memoria in `7z.dll` eseguirebbe codice con i diritti dell'utente. Un processo di estrazione isolato (AppContainer) lo ridurrebbe: **da valutare dopo l'MVP**.
- Su FAT32 ed exFAT non esistono stream alternativi: il Mark of the Web non può essere conservato.
