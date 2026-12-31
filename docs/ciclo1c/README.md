# Ciclo 1C — Isolamento del decoder

31/12/2026. Autorizzato sulla base della [proposta](PROPOSTA.md). `7z.dll` è ora caricata solo da `DeZippaWorker.exe`, in AppContainer senza capability; il processo principale resta l'unico a creare file.

Dettagli: [architettura](../architettura.md), [protocollo IPC](../protocollo-ipc.md), [threat model](../threat-model.md).

## Gate di fattibilità

Superato: AppContainer senza capability, due sole pipe ereditate, Job Object, ZIP di prova estratto con contenuto identico. Impedimenti incontrati, risolti senza indebolire il modello:

| Impedimento | Soluzione |
|---|---|
| Windows non avvia un AppContainer senza profilo | profilo per utente, senza amministratore |
| `CreateProcess` esige `LOCALAPPDATA` nell'ambiente | si passa la cartella del profilo, non quella dell'utente |
| Il profilo nasce con cartella e chiave di registro scrivibili dal worker | permessi del pacchetto rimossi prima di ogni avvio |

## Criteri di accettazione

| Criterio | Esito |
|---|---|
| `7z.dll` non caricata nel processo principale | verificato sui moduli durante un'estrazione |
| Il worker non legge file non concessi, non scrive, non usa la rete, non avvia processi | sonda: 42 tentativi, 42 negati |
| Messaggi malformati, fuori ordine, eccessivi: annullamento senza residui | 18 comportamenti ostili, più percorso pericoloso e CPU; fuzzing del lettore |
| Uccisione di worker e padre: nulla di parziale pubblicato | verificato; il worker termina con il padre |
| Suite e corpus, compresi cifrati, multivolume, TAR in streaming, concorrenza | 229/229 |
| Tempi entro +15% sui casi grandi e +150 ms sui piccoli | rispettato |
| Nessun amministratore, nessun processo residuo | verificato |

La sonda (`tests/probe_worker.cpp`) è un worker finto, avviato dallo stesso lanciatore di quello vero.

## Verifiche

| Verifica | Risultato |
|---|---|
| Suite completa con `--large`, binari di rilascio ricompilati | 229/229 |
| Suite senza `--large` con AddressSanitizer | 220/220, nessun rapporto |
| libFuzzer, 180 s per bersaglio | nomi 295.481, destinazione 39.376, registro 10.756, protocollo 515.363 esecuzioni; nessun errore |
| Sostituzione di `7z.dll` ricompilata e modificata | ok |
| Due build pulite nella stessa cartella | eseguibili identici byte per byte |
| Risorse compilate | icone a 16, 24, 32, 48, 64, 128, 256 identiche agli ICO; VERSIONINFO |

## Prestazioni

Riferimento: `dzproto` del ciclo 1B (commit `0c36dda`), stessa macchina, esecuzioni alternate. Mediana di 20 esecuzioni (piccoli, circa 1 MB) e di 3 (grandi). `python tests/measure.py <dzproto-1B> --large`.

| Caso | 1B | 1C | Differenza | Avvio worker |
|---|---|---|---|---|
| ZIP piccolo | 0,120 s | 0,203 s | +83 ms | 67 ms |
| 7z piccolo | 0,123 s | 0,206 s | +83 ms | 71 ms |
| RAR piccolo | 0,116 s | 0,193 s | +77 ms | 66 ms |
| TAR.GZ piccolo | 0,118 s | 0,195 s | +77 ms | 66 ms |
| ZIP64 4,5 GiB | 35,4 s | 36,3 s | +2% | 92 ms |
| TAR.GZ 4,5 GiB | 36,8 s | 35,7 s | −3% | 80 ms |
| 20.000 file | 80,3 s | 82,1 s | +2% | 81 ms |
| 7z, dizionario 256 MiB | 1,37 s | 1,50 s | +9% | 68 ms |

La memoria condivisa non serve: le pipe stanno nelle soglie.

Memoria di picco in MB (padre + worker = totale):

| Caso | Commit 1B | Commit 1C | Working set 1B | Working set 1C |
|---|---|---|---|---|
| ZIP piccolo | 3,0 | 2,4 + 3,3 = 5,7 | 8,1 | 9,7 + 8,3 = 18,0 |
| ZIP64 4,5 GiB | 2,8 | 2,3 + 3,2 = 5,5 | 9,0 | 9,6 + 9,2 = 18,8 |
| TAR.GZ 4,5 GiB | 3,9 | 2,4 + 4,3 = 6,7 | 10,1 | 9,7 + 10,3 = 20,0 |
| 20.000 file | 7,6 | 3,7 + 6,8 = 10,5 | 13,5 | 11,0 + 12,6 = 23,5 |
| 7z 256 MiB | 317,8 | 3,4 + 318,1 = 321,4 | 322,6 | 10,6 + 322,6 = 333,2 |

Il working set sommato conta due volte le pagine di sistema condivise.

## Limiti di risorse

Invariati: 256 GiB, 1.000.000 voci, rapporto 1000:1 oltre 1 GiB, memoria del decoder min(4 GiB, metà RAM), riserva 256 MiB. Rivalidati:

- il margine di 512 MiB del Job vale ora per il solo worker, che usa pochi MB oltre il dizionario: è largo, si conserva;
- il processo principale non ha un Job: la sua memoria dipende da tetti propri (voci, 1.000 avvisi, messaggi limitati);
- nuovo: tempo di CPU del worker 7.200 s; inattività 120 s;
- il rapporto dei TAR compressi divisi conta tutti i volumi aperti dal padre (prova: 6 volumi).

## Modifiche sulla macchina

Alla prima estrazione, per il solo utente corrente e senza amministratore:

- profilo AppContainer `anSofts.DeZippa.Worker` (`%LOCALAPPDATA%\Packages\` e registro);
- permesso di lettura per quel profilo su `DeZippaWorker.exe` e `7z.dll`.

Restano dopo l'uso: la rimozione va prevista nel disinstallatore.

## Problemi residui, limiti, controlli non eseguiti

- Il worker legge ancora ciò che Windows concede a tutti i pacchetti (`C:\Windows`, `C:\Program Files`) e può creare un socket in ascolto, che senza capability non riceve connessioni.
- Rete: verificato il fallimento delle connessioni, **non catturato il traffico**; DNS e IPv6 non provati.
- Permessi dell'AppContainer provati su un campione di percorsi, non sull'intero sistema; solo Windows 11 build 26300.
- Non provati: archivi su rete o supporti rimovibili, cartella dell'applicazione in `Program Files`, più utenti, profilo mobile, antivirus di terze parti, ARM64.
- AddressSanitizer e libFuzzer non strumentano `7z.dll`; nel worker strumentato sono disattivati il limite di memoria del Job e il divieto di codice dinamico.
- Il worker non è sottoposto a fuzzing (solo il lettore nel padre).
- Riproducibilità verificata solo nella stessa cartella e con la stessa toolchain; `7z.dll` non verificata.
- La CLI ha Ctrl+C e `--cancel-after`; nessun avanzamento mostrato (arriva con la GUI).
- Le icone degli archivi sono incorporate ma **nessuna estensione è registrata**. Il Brand Pack dichiara l'identità preliminare e il marchio non verificato.
- Restano i limiti del ciclo 1B (FAT32/exFAT, disco realmente pieno, interruzione di corrente).

## Confini rispettati

Nessun Ciclo 2, nessuna release, repository privato, commit del ciclo non inviato.
