# Fase 1.1 — motore di estrazione e licenze

> **Documento storico.** La raccomandazione C′ è stata prototipata e poi superata dalla [decisione A + DAL](../decisioni/0001-motore-di-estrazione.md).

31/12/2026. Supplemento alla [fase 1](../fase1/README.md). **Nessun codice scritto, nessuna dipendenza scaricata.**

Legenda: **[S]** letto in un sorgente o testo di licenza; **[D]** dichiarato nella documentazione; **[I]** inferenza o stima mia. **Nulla è stato provato eseguendolo.**

## 0. Raccomandazione

1. **Core nostro con un Decoder Abstraction Layer (DAL).** Accolta: costa poco e tiene le interfacce di 7-Zip fuori dal core.
2. **Il motore principale resta 7-Zip**, ma compilato **senza RAR**: tutto ciò che contiene è sotto licenze approvate OSI.
3. **RAR in una DLL separata** (`dz-rar.dll`, dallo stesso sorgente), con due pacchetti: *completo* e *solo OSI*.
4. **Parser TAR nostro** già nell'MVP; parser ZIP nostro come esperimento dopo la 0.1.0.
5. **libarchive e minizip-ng non inclusi**: oggi aggiungono una superficie di attacco senza coprire nulla in più.

Rispetto alla fase 1 il motore non cambia; cambiano la composizione del pacchetto e il confine del core. La novità decisiva è che 7-Zip [documenta](https://github.com/ip7z/7zip/blob/main/DOC/readme.txt) come escludere il codice unRAR.

## 1. Indipendenza tecnologica e DAL

Con questa proposta sono **nostri**: riconoscimento, scelta del decoder, password, volumi, catena di streaming, filesystem, concorrenza, limiti, errori, pubblicazione e rollback. **Non** sono nostri i decoder (salvo TAR): «motore proprio» è vero per l'orchestrazione, non per la decompressione.

```
core (nessun tipo di terze parti)
 ├─ ByteSource        lettura dell'archivio
 ├─ VolumeProvider    apre il volume successivo
 ├─ PasswordProvider  chiede la password
 ├─ Limits            memoria, byte, voci, rapporto
 ├─ EntrySink         begin(metadati) · write(blocco) · end(esito)
 └─ Decoder           probe() · extract(sorgente, sink, …)
      ├─ adapter 7-Zip  (7z.dll)
      ├─ adapter 7-Zip  (dz-rar.dll, facoltativa)
      └─ TAR nostro
```

- Modello **push** (il decoder alimenta il sink): è quello di 7-Zip, e un'API *pull* come libarchive si adatta con un ciclo. **[I]**
- Il decoder non riceve percorsi di destinazione e non crea file.
- Una tabella statica di decoder: niente plugin, factory o caricamento dinamico generico.

## 2. Confronto delle architetture

- **A** — `7z.dll` completa, unico motore (proposta originaria).
- **B** — solo componenti permissivi: libarchive, minizip-ng, LZMA SDK, zlib, liblzma, zstd.
- **C** — ibrida: librerie permissive per i formati comuni, 7-Zip per il resto.
- **C′** — la raccomandata: 7-Zip senza RAR, modulo RAR separato, TAR nostro.
- **D** — parser e decoder nostri (§4).

### Funzionalità (ciò che manca oggi a B)

| Funzione | A e C′ completo | C′ solo OSI | B |
|---|---|---|---|
| ZIP ZipCrypto/AES | sì **[D]** | sì | sì **[S]** |
| ZIP Deflate64 | sì **[S]** | sì | libarchive no **[S]**; aggiungibile con [infback9](https://github.com/madler/zlib/tree/master/contrib/infback9) (non supportato ufficialmente) e parser nostro |
| ZIP multivolume | da provare | da provare | libarchive no **[S]**; minizip-ng divide, lettura non dichiarata |
| 7z cifrato | sì **[D]** | sì | **no** in libarchive **[S]**; il decoder C del LZMA SDK non decifra e gestisce solo LZMA/Copy/BCJ **[D]** |
| RAR/RAR5 compressi | sì **[D]** | **no** (RAR escluso) **[D]** | sì, con limiti |
| RAR cifrato | sì **[D]** | no | **no** **[S]** |
| RAR4 solid | sì **[D]** | no | **no** **[S]** |
| RAR5 con dizionario > 64 MiB | sì **[I]** | no | **no** **[S]** |
| ISO UDF | sì **[D]** | sì | non trovato nel lettore ISO9660 **[S]** |
| CAB Quantum / multivolume | da provare | da provare | no / no **[S]** |

I limiti di libarchive vengono da [rar](https://github.com/libarchive/libarchive/blob/master/libarchive/archive_read_support_format_rar.c), [rar5](https://github.com/libarchive/libarchive/blob/master/libarchive/archive_read_support_format_rar5.c), [zip](https://github.com/libarchive/libarchive/blob/master/libarchive/archive_read_support_format_zip.c), [cab](https://github.com/libarchive/libarchive/blob/master/libarchive/archive_read_support_format_cab.c). **B non soddisfa la specifica.** **C** con 7-Zip completo ha la copertura di A con due parser in più; con 7-Zip senza RAR eredita i limiti RAR di libarchive.

### Criteri

| Criterio | A | B | C | C′ |
|---|---|---|---|---|
| Licenze | LGPL + unRAR | permissive | miste | LGPL/BSD; unRAR solo nel modulo |
| Complessità **[I]** | bassa | alta | medio-alta | medio-bassa |
| Superficie di attacco **[I]** | un motore molto ampio | più librerie | la più ampia | un motore, RAR assente se non installato |
| Maturità | alta, con CVE recenti | alta, con [CVE RAR5 nel 2026](https://lwn.net/Articles/1091475/) | — | come A; separazione RAR **da dimostrare** |
| Prestazioni, memoria **[I]** | buone | buone | buone | come A |
| Binari **[I]** | pochi MB | pochi MB, più DLL | maggiori | come A |
| Manutenzione **[I]** | un aggiornamento | molti | molti | un sorgente, due DLL, elenco file nostro |
| x64 / ARM64 | [ufficiali](https://www.7-zip.org/) | da compilare e provare | entrambi | ARM64 da compilare |
| Dipendenza upstream | un autore principale | distribuita | ridotta | come A, mitigata dal DAL |
| Isolamento | possibile | possibile | possibile | possibile |

Prestazioni, memoria e dimensioni **non sono misurate**.

### Stima relativa del lavoro fino alla 0.1.0 **[I]**

| Soluzione | Lavoro (A = 1,0) | Risultato |
|---|---|---|
| A | 1,0 | requisiti coperti |
| A + DAL | 1,1 | idem |
| C′ (con TAR nostro) | 1,3–1,5 | idem, con pacchetto OSI possibile |
| C | 1,5–1,8 | idem, duplicazioni |
| B | 3–5 | RAR e 7z incompleti |
| B a parità di funzioni | oltre 6, non stimabile | dipende da RAR |

Sono giudizi per confrontare le opzioni, non preventivi.

## 3. Licenze

### Codice e pacchetto sono due cose distinte

Il **codice di DeZippa** è Apache-2.0. Il **pacchetto binario** contiene componenti con licenze proprie.

| Componente | Licenza | OSI | Nel pacchetto |
|---|---|---|---|
| DeZippa (core, app, CLI, TAR) | Apache-2.0 | sì | entrambi |
| `7z.dll` senza RAR | LGPL-2.1+, parti BSD-2/3 e pubblico dominio **[S]** | sì (pubblico dominio: nessuna dichiarazione OSI trovata) | entrambi |
| `dz-rar.dll` | LGPL + **restrizione unRAR** **[S]** | **no** | solo *completo* |
| Per riferimento: libarchive | BSD 2 clausole **[S]** | sì | non usata |
| minizip-ng, zlib | zlib **[S]** | sì | non usate |
| liblzma / zstd | [0BSD](https://github.com/tukaani-project/xz/blob/master/COPYING) / BSD o GPLv2 **[S]** | sì | non usate |
| bzip2 | stile BSD **[I]** | non verificata (pagina protetta da anti-bot) | non usata |

### RAR con licenze permissive

| Candidato | Licenza | Cifratura | Note |
|---|---|---|---|
| libarchive | BSD | no | limiti in §2; c'è lavoro aperto sul RAR solid, non integrato |
| [rardecode](https://github.com/nwaples/rardecode) | BSD-2 | presente (file di decifratura) | Go; multivolume presente nei file, funzioni non documentate |
| [SharpCompress](https://github.com/adamhathcock/sharpcompress) | MIT | RAR5 **[D]** | C#; alcuni filtri RAR4 non supportati |
| [XADMaster](https://github.com/MacPaw/XADMaster) | LGPL-2.1 (non permissiva) | non dichiarata | orientato a macOS |

Per rardecode e SharpCompress **non ho trovato dichiarazioni sulla provenienza**. Se un decoder derivasse dal codice unRAR, l'etichetta permissiva non toglierebbe il dubbio: andrebbe chiarito prima di portarlo in C++. Il [technote RARLAB](https://www.rarlab.com/technote.htm) descrive il contenitore RAR5 e i parametri di cifratura (AES-256, PBKDF2), **non** gli algoritmi di compressione né RAR4.

Oggi non risulta un decoder RAR permissivo, completo e usabile da C++.

### Compilare 7-Zip senza il codice unRAR

- `DISABLE_RAR_COMPRESS=1` esclude i codec (`Compress/Rar*`), gli unici file che [License.txt](https://github.com/ip7z/7zip/blob/main/DOC/License.txt) assegna alla restrizione. **[S]** Restano apertura, elenco e decifratura RAR (LGPL per la regola residuale **[I]**).
- `DISABLE_RAR=1` elimina tutto il RAR.
- Le due opzioni sono applicate **solo dai makefile GCC** ([Arc_gcc.mak](https://github.com/ip7z/7zip/blob/main/CPP/7zip/Bundles/Format7zF/Arc_gcc.mak)), non da quelli MSVC. **[S]** Con MSVC serve un nostro elenco di sorgenti, o una modifica da pubblicare sotto LGPL.
- Che si possa ottenere una DLL solo RAR è **da dimostrare** nel prototipo. **[I]**

Con C′ basta `DISABLE_RAR=1` per `7z.dll` (tutto il RAR passa nel modulo); un archivio RAR senza modulo produce un messaggio che indica cosa installare.

### Header e interfacce

`CPP/7zip/Archive/IArchive.h` non ha un'intestazione di licenza **[S]**, quindi nel repository 7-Zip ricade nella LGPL. La copia distribuita con il [LZMA SDK](https://www.7-zip.org/sdk.html) è indicata come pubblico dominio, ma **non ho verificato che l'SDK contenga le interfacce che servono** (in fase 1 era dato come punto da verificare, e lo resta). Ripiego: header LGPL confinati nell'adapter, con i relativi avvisi.

### Obblighi LGPL 2.1, sezione 6 ([testo](https://spdx.org/licenses/LGPL-2.1-only.html))

- Avviso ben visibile e copia della licenza.
- Condizioni che permettano al destinatario di modificare per uso proprio e fare reverse engineering per il debug (Apache-2.0 non lo impedisce).
- DLL sostituibile con una versione compatibile: niente verifica che rifiuti una DLL ricompilata dall'utente.
- Sorgente esatto della libreria, comprese le nostre modifiche, offerto **dallo stesso luogo** dei binari.

La [policy Apache](https://www.apache.org/legal/resolved.html) esclude LGPL dai *progetti ASF*: è una regola interna, non un'incompatibilità legale. Questa non è una consulenza legale.

### Firma del codice

[SignPath](https://signpath.org/terms) richiede licenze OSI «for all components» e nessun doppio licensing commerciale; ammette librerie di sistema e DLL upstream non firmate. **Non so se accetterebbe un progetto che pubblica anche un pacchetto con unRAR**: va chiesto a loro. Chiede inoltre una reputazione verificabile, che un progetto nuovo non ha. Alternative a pagamento (Artifact Signing, certificati per l'open source): requisiti per la tua situazione **non verificati**.

## 4. Un motore indipendente

| Livello | Fattibilità **[I]** | Proposta |
|---|---|---|
| Parser TAR (ustar, pax, GNU) | bassa difficoltà | **nostro, MVP** |
| Parser ZIP/ZIP64 (specifica APPNOTE) | media; insidiose le incoerenze tra intestazioni | esperimento dopo la 0.1.0, confrontato con 7-Zip |
| Parser 7z | medio-alta | più avanti, se motivato |
| Parser CPIO | bassa | facoltativo |
| Parser RAR | alta, documentazione parziale | no |
| Deflate, LZMA, BZip2, Zstd, PPMd | da non riscrivere | librerie consolidate |
| Decompressione RAR | molto alta, rischio legale | no |
| AES, SHA, PBKDF2 | da non riscrivere | Windows CNG ([PBKDF2](https://learn.microsoft.com/en-us/windows/win32/api/bcrypt/nf-bcrypt-bcryptderivekeypbkdf2)) |
| Derivazioni proprie dei formati (7z, ZipCrypto) | bassa-media | solo con i parser corrispondenti |
| Metadati (nomi, codifiche, tempi, attributi) | media | **nostri**: normalizzati nel core |
| Multivolume | media | individuazione dei volumi **nostra**, lettura nel decoder |

Un parser nostro entra in produzione solo se supera corpus, fuzzing e confronto differenziale con l'adapter che sostituisce.

## 5. Sicurezza, valida per ogni motore

Tutto **da prototipare**.

- **Confinamento.** Aperture relative a un handle di cartella ([NtCreateFile](https://learn.microsoft.com/en-us/windows/win32/api/winternl/nf-winternl-ntcreatefile), `RootDirectory`) con [`OBJ_DONT_REPARSE`](https://learn.microsoft.com/en-us/windows/win32/api/ntdef/ns-ntdef-_object_attributes) e creazione esclusiva; handle delle cartelle senza condivisione in cancellazione; pubblicazione con [rename relativo senza sostituzione](https://learn.microsoft.com/en-us/windows-hardware/drivers/ddi/ntifs/ns-ntifs-_file_rename_information). Versione minima di Windows e comportamento su SMB: da verificare.
- **Allocazioni.** 7-Zip espone `IArchiveRequestMemoryUseCallback` **[S]**, ma non è verificato quali formati lo usino. Il core controlla dimensioni e conteggi dichiarati. La garanzia piena richiede un processo separato con limite di memoria (Job Object).
- **TAR compressi.** Il decompressore scrive in un buffer circolare limitato, il nostro TAR legge dall'altro capo: nessun file temporaneo, memoria costante oltre al dizionario.
- **Residui dopo un crash.** Registro in `%LOCALAPPDATA%\Dezippa` con percorso, volume e identificativo della cartella di appoggio, più un file di blocco. All'avvio successivo si elimina solo ciò che è registrato, non in uso e con identificativo coincidente. Mai pulizie basate sul solo nome.
- **Mark of the Web.** Scritto su ogni file nella cartella di appoggio, **prima** della pubblicazione; se fallisce su NTFS l'estrazione fallisce. FAT32 ed exFAT non lo supportano.
- **Isolamento futuro.** `ByteSource` e `EntrySink` sono serializzabili: un processo senza privilegi ([AppContainer](https://learn.microsoft.com/en-us/windows/win32/secauthz/appcontainer-isolation)) riceve l'archivio in sola lettura e invia dati; solo il processo principale scrive. Non nell'MVP, ma il protocollo del sink va disegnato ora.

## 6. Decisioni da approvare

| # | Proposta aggiornata |
|---|---|
| D2 | Core con DAL; 7-Zip 26.07 compilato da noi come `7z.dll` senza RAR; `dz-rar.dll` separata; TAR nostro |
| D3 | Codice Apache-2.0; due pacchetti, *completo* (consigliato agli utenti) e *solo OSI*; obblighi LGPL come sopra |
| D6 | Scaricare i soli sorgenti di 7-Zip 26.07 dal [repository ufficiale](https://github.com/ip7z/7zip), fissandone l'hash SHA-256; per i test, GoogleTest tramite vcpkg |

**La scelta che cambia il prodotto è in D3.** Se il pacchetto principale fosse solo quello OSI, un doppio clic su un normale `.rar` non lo estrarrebbe, contro il principio «Double-click. Done.». Per questo consiglio il *completo* come download principale. Se invece la distribuzione interamente OSI è irrinunciabile, l'architettura lo consente: si pubblica il modulo RAR a parte, accettando un passaggio in più per l'utente.

Il ciclo 1 inizia con due prototipi che possono smentire questa proposta: la separazione di `dz-rar.dll` e la catena TAR in streaming. Se la prima fallisse, si torna ad A con il DAL.
