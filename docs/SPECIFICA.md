# DEZIPPA — by anSofts

*Double-click. Done.*

> Specifica di progetto definita dal responsabile del progetto il 31/12/2026, con una successiva revisione editoriale delle indicazioni operative. È il riferimento dei requisiti: le scelte tecniche stanno negli altri documenti di `docs/`.

## 0. Identità e obiettivi del progetto

Dezippa è un software nativo per Windows, distribuito come progetto open source da anSofts, progettato per leggere ed estrarre i principali formati di archivi compressi esistenti, replicando il comportamento di Utility Compressione di macOS.

Il principio fondamentale è semplice: facendo doppio clic su un archivio compresso, il software deve estrarne automaticamente il contenuto nella directory in cui si trova l'archivio, senza aprire ulteriori finestre o richiedere interazioni non necessarie.

Identità del progetto:

- Nome: Dezippa
- Autore: anSofts
- Slogan: Double-click. Done.
- Eseguibile principale: `dezippa.exe`
- Repository previsto: `anSofts/dezippa`
- Sito web previsto: `https://ansofts.it/dezippa`
- Piattaforma primaria: Microsoft Windows
- Modello di distribuzione: open source

Lo sviluppo avverrà direttamente in ambiente Windows, attraverso Claude Code, utilizzando gli strumenti di compilazione e testing disponibili localmente.

## 1. Filosofia del progetto

Dezippa non deve essere l'ennesimo gestore di archivi come WinRAR, WinZip o 7-Zip, ma un'utility di sistema trasparente, minimale, veloce e affidabile.

L'utente non deve percepire l'apertura di un'applicazione, ma semplicemente l'esecuzione di un'operazione nativa del sistema operativo.

Privilegiare tecnologie native, integrazione con le API di Windows, tempi di avvio ridotti e un'impronta minima sul sistema.

Evitare framework pesanti, runtime sproporzionati rispetto alle funzionalità offerte e dipendenze non strettamente necessarie.

Dezippa nasce come utility di estrazione, non come gestore generalista di archivi. La creazione e la modifica degli archivi non rientrano nello scope iniziale del progetto.

## 2. Formati supportati

Prevedere il supporto ai principali formati di archiviazione e compressione, tra cui:

- ZIP, ZIP64
- RAR, RAR5
- 7Z
- TAR
- GZIP
- BZIP2
- XZ
- Zstandard
- LZMA
- CAB
- ISO
- LZH
- CPIO
- TAR.GZ, TAR.BZ2, TAR.XZ, TAR.ZST
- Archivi multivolume

Il riconoscimento del formato deve avvenire, ove possibile, mediante analisi della firma binaria del file (magic bytes), senza affidarsi esclusivamente all'estensione.

Distinguere correttamente i formati di archiviazione dai singoli flussi compressi e gestire le eventuali combinazioni di più livelli di compressione.

L'elenco rappresenta l'obiettivo di compatibilità complessivo del progetto, non necessariamente quello della prima release.

## 3. Crittografia

Supportare i principali meccanismi di cifratura utilizzati dai formati compatibili, inclusi:

- ZipCrypto.
- ZIP AES-128, AES-192 e AES-256.
- Crittografia RAR e RAR5.
- Crittografia AES-256 degli archivi 7Z.
- Archivi con intestazioni cifrate.

Qualora un archivio richieda una password, mostrare esclusivamente una finestra minimale per il suo inserimento.

Gestire correttamente password errate, annullamento e archivi contenenti elementi con requisiti di cifratura differenti.

Le password non devono essere salvate su disco, registrate nei log o trasmesse a servizi esterni.

## 4. Comportamento durante l'estrazione

- Doppio clic: estrazione immediata nella directory in cui risiede l'archivio.
- Nessuna finestra principale dell'applicazione.
- Nessuna esplorazione preventiva dell'archivio da parte dell'utente.
- Se l'archivio contiene una singola directory radice, estrarla direttamente.
- Se contiene più elementi alla radice, creare automaticamente una directory con il nome dell'archivio.
- Se contiene un singolo file, estrarlo direttamente.
- Gestire automaticamente le collisioni dei nomi senza sovrascrivere dati esistenti.
- Conservare l'archivio originale per impostazione predefinita.
- Preservare la struttura delle directory e, ove compatibile, i metadati dei file.
- Mostrare un indicatore di avanzamento discreto soltanto quando la durata dell'operazione lo rende necessario.
- Consentire l'annullamento delle operazioni prolungate.
- Rimuovere in sicurezza i file parzialmente estratti in caso di annullamento o errore, senza coinvolgere file preesistenti.
- Terminare automaticamente il processo al completamento dell'operazione.
- Non mostrare finestre di conferma superflue in caso di estrazione riuscita.
- Mostrare messaggi di errore sintetici, comprensibili e utili alla risoluzione del problema.

La directory di destinazione deve essere determinata a partire dal percorso effettivo dell'archivio, non dalla working directory del processo.

## 5. Integrazione con Windows

L'applicazione deve integrarsi con Windows 10 e Windows 11, prevedendo:

- Associazioni dei formati supportati.
- Gestione delle associazioni nel rispetto delle policy di Windows e delle preferenze dell'utente.
- Integrazione con il menu contestuale di Esplora file.
- Estrazione simultanea di più archivi.
- Supporto ai percorsi UNC e alle condivisioni di rete.
- Supporto ai percorsi lunghi e ai nomi Unicode.
- Compatibilità con NTFS, ReFS, exFAT e FAT32, rispettandone le limitazioni.
- Funzionamento senza privilegi amministrativi durante il normale utilizzo.
- Interfaccia CLI per automazione, scripting e amministrazione di sistema.
- Interfacce grafiche coerenti con l'ambiente desktop Windows.
- Corretta gestione di DPI scaling e configurazioni multimonitor.
- Disinstallazione pulita delle integrazioni introdotte nel sistema.

Non utilizzare meccanismi non documentati per forzare le associazioni dei file o aggirare le protezioni di Windows.

Prevedere anche una distribuzione portable, utilizzabile senza installazione e senza modifiche automatiche al registro di sistema.

## 6. Architettura software

Prima di procedere con lo sviluppo, effettuare un'analisi comparativa dei linguaggi, delle librerie e dei motori di decompressione disponibili, valutando almeno libarchive e 7-Zip SDK, oltre ad eventuali alternative.

Valutare gli stack tecnologici sulla base di:

- Integrazione nativa con Windows.
- Prestazioni.
- Consumo di memoria.
- Tempi di avvio.
- Dimensioni dei binari.
- Sicurezza e maturità delle dipendenze.
- Copertura dei formati.
- Compatibilità x64 e ARM64.
- Manutenibilità del codice.
- Licenze e condizioni di redistribuzione.

Non reinventare algoritmi di compressione, decompressione o crittografia già consolidati.

Qualora un singolo backend non garantisca la copertura necessaria, valutare un'architettura modulare con più backend intercambiabili, mantenendo un'interfaccia comune.

Separare logicamente:

- Core di decompressione.
- Rilevamento dei formati.
- Gestione della crittografia.
- Gestione del filesystem.
- Integrazione con Windows Shell.
- Interfaccia grafica minimale.
- Interfaccia CLI.
- Configurazione e diagnostica.

L'applicazione deve essere progettata per avere un consumo minimo di CPU e RAM, un avvio rapido e nessun processo residente non necessario.

L'estrazione deve avvenire in streaming, evitando di caricare interamente gli archivi in memoria.

Il core deve essere indipendente dall'interfaccia grafica, affinché la CLI e l'integrazione con Windows Shell utilizzino la medesima logica di estrazione e sicurezza.

Evitare overengineering, astrazioni premature e duplicazioni della logica applicativa.

## 7. Sicurezza

Considerare ogni archivio come una sorgente di dati non attendibile.

Implementare protezioni contro:

- Zip Slip e Path Traversal.
- Decompression bomb.
- Percorsi assoluti e percorsi UNC malevoli.
- Scrittura al di fuori della directory di destinazione.
- Abuso di symbolic link, hard link, junction e reparse point.
- Sovrascrittura non autorizzata dei file.
- Nomi riservati di Windows.
- Abuso degli Alternate Data Streams NTFS.
- Archivi corrotti o intenzionalmente malformati.
- Esaurimento dello spazio su disco.
- Race condition durante estrazioni concorrenti.
- Collisioni dovute alla natura case-insensitive del filesystem Windows.
- Ambiguità nella normalizzazione dei percorsi e dei nomi dei file.

Le protezioni devono essere applicate indipendentemente dal backend di decompressione utilizzato.

Valutare la corretta propagazione del Mark of the Web (Zone.Identifier) ai file estratti da archivi provenienti da Internet.

Le operazioni di pulizia e rollback devono interessare esclusivamente gli elementi creati dalla specifica operazione di estrazione.

Nessun file estratto deve essere eseguito automaticamente.

Non introdurre telemetria, pubblicità, connessioni Internet obbligatorie o servizi cloud.

Adottare i principi di least privilege, secure by default e fail-safe.

## 8. Configurazione

Prevedere una piccola interfaccia di configurazione separata dal normale flusso di estrazione, attraverso cui modificare:

- Comportamento delle collisioni.
- Directory di destinazione.
- Gestione dell'archivio originale dopo l'estrazione.
- Visualizzazione dell'avanzamento.
- Notifiche di completamento.
- Associazioni dei file.
- Limiti di sicurezza.
- Livello di logging diagnostico.

Le impostazioni predefinite devono consentire l'utilizzo immediato senza configurazione preliminare.

La configurazione deve essere persistente, documentata e facilmente ripristinabile ai valori predefiniti.

Non consentire che una configurazione ordinaria disabiliti le protezioni fondamentali contro la scrittura non autorizzata al di fuori della directory di destinazione.

## 9. Qualità e testing

Predisporre una suite di test automatizzati che verifichi:

- Tutti i formati dichiarati compatibili.
- Archivi cifrati e password errate.
- Archivi multivolume.
- File di grandi dimensioni.
- Archivi contenenti migliaia di file.
- Percorsi Unicode e percorsi lunghi.
- Estrazioni concorrenti.
- Archivi corrotti.
- Collisioni.
- Interruzioni durante l'estrazione.
- Vulnerabilità relative al filesystem.
- Consumo di memoria e prestazioni.
- Integrità dei file estratti mediante verifica degli hash.
- Corretta terminazione dei processi.
- Comportamento in assenza di privilegi amministrativi.

Prevedere test unitari, test di integrazione, test end-to-end, test di regressione e, ove applicabile, fuzz testing.

Predisporre una matrice di compatibilità che distingua chiaramente i formati supportati integralmente, parzialmente e non supportati.

Non dichiarare compatibilità con funzionalità che non siano state effettivamente implementate e verificate.

Distinguere esplicitamente i risultati verificati nell'ambiente Windows locale da quelli che richiedono ulteriori verifiche su altre versioni del sistema operativo, architetture hardware o filesystem.

## 10. Distribuzione e licenza

Il progetto dovrà essere pubblicato come software open source, con codice sorgente, documentazione tecnica, istruzioni di compilazione e pacchetti di distribuzione.

Verificare preventivamente le licenze di tutte le dipendenze, con particolare attenzione alle eventuali restrizioni relative al formato RAR.

Proporre una licenza per Dezippa soltanto dopo aver verificato la compatibilità con le dipendenze selezionate.

Prevedere:

- Build per Windows x64 e ARM64.
- Distribuzione mediante installer.
- Distribuzione portable.
- Versionamento semantico (SemVer).
- Changelog.
- Hash SHA-256 dei pacchetti distribuiti.
- Inventario delle dipendenze e delle relative licenze.
- Procedura di compilazione riproducibile, per quanto tecnicamente possibile.
- Predisposizione alla firma digitale degli eseguibili e dell'installer.

L'architettura dovrà inoltre consentire eventuali porting futuri verso altri sistemi operativi, senza imporre fin da subito lo sviluppo multipiattaforma.

## 11. Metodologia di sviluppo

Organizzare lo sviluppo in cicli incrementali, ciascuno caratterizzato da obiettivi definiti, criteri di accettazione e verifiche riproducibili.

Per ogni ciclo:

1. Definire le funzionalità da implementare.
2. Implementare esclusivamente quanto previsto dal ciclo.
3. Aggiornare la suite di test.
4. Eseguire compilazione e test di regressione.
5. Documentare le modifiche, le criticità e le eventuali limitazioni.
6. Presentare un riepilogo dei risultati ottenuti.
7. Predisporre commit Git atomici, coerenti e descrittivi.

Mantenere aggiornata la documentazione architetturale, evitando che le decisioni tecniche rimangano non documentate.

Push, pubblicazioni di release, modifiche globali al sistema operativo e installazioni di dipendenze a livello di sistema richiedono l'autorizzazione del responsabile del progetto.

Evitare refactoring estranei agli obiettivi del ciclo.

Non considerare conclusa una funzionalità soltanto perché il codice compila.

## 12. Prima fase operativa

Non iniziare immediatamente a scrivere codice.

Effettuare inizialmente una ricognizione non invasiva dell'ambiente Windows locale, identificando gli strumenti di sviluppo, i compilatori, gli SDK e le dipendenze eventualmente già disponibili.

Produrre successivamente:

1. Analisi di fattibilità tecnica.
2. Confronto tra i possibili stack tecnologici.
3. Matrice dei formati e delle crittografie supportabili.
4. Analisi delle licenze.
5. Proposta architetturale.
6. Threat model.
7. Roadmap di sviluppo suddivisa in cicli incrementali.
8. Definizione dell'MVP e dei relativi criteri di accettazione.
9. Identificazione dei rischi tecnici e delle eventuali limitazioni.
10. Proposta della struttura del repository e della toolchain di compilazione e testing.

Motivare le scelte tecnologiche attraverso documentazione ufficiale, evidenze tecniche e considerazioni verificabili.

Non assumere che una libreria supporti integralmente un formato soltanto perché questo compare nella relativa documentazione: distinguere le funzionalità effettivamente disponibili dalle limitazioni note.

Sottoporre queste decisioni all'approvazione del responsabile del progetto prima di procedere con l'implementazione.

Il risultato finale deve essere un'utility che renda la decompressione degli archivi su Windows semplice e naturale quanto lo è su macOS.

La semplicità dell'esperienza utente è un requisito architetturale, non una funzionalità accessoria.

**Dezippa by anSofts. Double-click. Done.**
