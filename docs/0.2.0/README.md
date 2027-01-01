# 0.2.0-pre1 — integrazione con la piattaforma e distribuzione

Data: 01/01/2027. Ramo `develop`, da `main` `6c8323d` (discendente del tag `v0.1.0-pre1`, `de0a62a`). `develop` è pubblicato su GitHub; nessun merge, tag o release.

**Sperimentale: non pronta per la produzione.** La milestone è completa per quanto verificabile su un solo computer Windows 11 senza privilegi di amministratore; le voci non provate sono elencate sotto.

## Modifiche

- Installer: correzioni descritte sotto; il disinstallatore termina nel proprio processo.
- Versione in un solo punto (`CMakeLists.txt`), riportata in installer, risorse dei file e nomi dei pacchetti.
- `scripts/release.ps1`, `scripts/verify-release.py`, `.github/workflows/build.yml`.
- Prove nuove: installer (aggiornamento, riparazione, sola lettura, errore di copia, percorso Unicode con spazi), UNC, ordine di tabulazione.
- `basic_instructions.md`, `CHANGELOG.md`.

Estrazione, protocollo, sandbox, worker e motore 7-Zip non sono cambiati rispetto a `6c8323d`. In `Destination` c'è solo un aggancio per le prove (`freeSpace`), non impostato dal programma.

## Difetti trovati e corretti

Tutti riprodotti con una prova che falliva prima della correzione, salvo dove indicato.

| Difetto in 0.1.0-pre1 | Effetto |
|---|---|
| Aggiornamento con file estranei nella cartella di installazione | restava la versione precedente e un avvio successivo poteva **ripristinarla** |
| Residuo `.trash` non svuotabile | stesso effetto |
| `DeZippa.exe` mancante | reinstallazione rifiutata («altri file nella cartella») |
| File installati di sola lettura | lasciati sul disco; la disinstallazione diceva di essere riuscita |
| `uninstall.exe --uninstall --quiet` | usciva con 0 anche se non aveva rimosso nulla (dal codice; ora la prova reale dà 2 con DeZippa aperto) |
| Due installer insieme | nessuna esclusione (dal codice; il blocco nuovo non ha una prova automatica) |

## Revisione di sicurezza delle modifiche

- `setup.cpp`: i file si aprono, scrivono, spostano e cancellano relativamente a un handle della cartella che contiene quella di installazione, senza attraversare reparse point; nello spostare i file dell'utente non si sovrascrive né si cancella nulla.
- `main.cpp` del setup: il disinstallatore si sposta in `%LOCALAPPDATA%\Programs`, cartella dell'utente, e si cancella con lo stesso `cmd.exe` di prima. Se il processo è terminato a metà la voce in «App installate» può restare senza disinstallatore: si recupera rieseguendo l'installer.
- Non cambiati: nessuna scrittura di `UserChoice`, isolamento del worker, confinamento della scrittura.
- Restano i rischi del [threat model](../threat-model.md).

## Rilievi dell'audit (DZ-020-005…008)

Rilievi forniti dal responsabile del progetto a seguito di un audit esterno a questa implementazione. I primi tre sono stati **confermati** con prove che fallivano (11 sul codice `15bcbb2`, con il solo aggancio per far fallire il registro) e poi corretti.

| Rilievo | Confermato | Correzione |
|---|---|---|
| 005 — finalizzazione | `.old` non spostabile: esito «riuscito» e versione precedente ripristinata al recupero successivo | la transazione del registro che conferma l'installazione segna `.old` come superata (`PreviousSuperseded`): non si ripristina più, si toglie appena possibile; finché è trattenuta un aggiornamento o una disinstallazione si fermano senza cambiare versione |
| 006 — registro | dopo errore o interruzione i file tornavano indietro, i dati di «App installate» no | tutti i valori in un'unica transazione (KTM, come le associazioni), confermata per ultima |
| 007 — reparse point | tramite giunzioni in `.new`, `.old`, `.trash`, nella cartella installata e in `licenses` si toccavano file esterni | operazioni relative a handle con `OBJ_DONT_REPARSE`; una cartella di installazione, `.new` o `.old` che è un collegamento viene rifiutata |
| 008 — CI | azioni indicate per tag | fissate al commit: `checkout` `fbc6f39` (v5.1.0), `setup-python` `ece7cb0` (v6.3.0); le versioni a cui puntavano `v5` e `v6` |

Limiti che restano:

- La catena di cartelle **sopra** quella di installazione è considerata fidata e si risolve normalmente. Un programma dello stesso utente può comunque modificare l'installazione: non è un confine di sicurezza.
- Il controllo «programma in uso» apre ancora i file per percorso, in sola verifica: non li modifica.
- Chi aveva spostato la cartella di installazione con una giunzione ora riceve un rifiuto (codice 4).
- Un collegamento messo dall'utente dove serve una cartella dell'installer (per esempio `.new\licenses`) fa fallire l'installazione finché non viene tolto.
- L'installer 0.1.0-pre1 non conosce il segno di «superata»: eseguito sopra una versione con `.old` trattenuta, la ripristinerebbe.
- Un processo terminato durante la finalizzazione lascia `.old` fino alla successiva installazione o disinstallazione.

## Comandi ed esiti

Validazione dopo i rilievi, sul codice `63679ad` (nessuna modifica ai file tracciati; nella cartella c'erano quattro archivi `.zip` non tracciati, non toccati).

| Comando | Esito |
|---|---|
| `scripts\release.ps1` (build pulita, suite, pacchetti, verifica di coerenza e versione) | **371/371**, pacchetti verificati, codice 0 |
| `tests\release_tests.py` sull'installer 0.2.0-pre1 | 23/23, codice 0 |
| `sanitize.ps1 -SkipFuzz -InstrumentDll` (AddressSanitizer, `7z.dll` strumentata) | **370/370**, codice 0, nessuna segnalazione |
| Installer vero: 0.1.0-pre1 → 0.2.0-pre1, ripetizione, programma aperto, disinstallazione silenziosa | uscite 0, 0, 2, 2, 0; file dell'utente conservato; nessun residuo; scelte di Windows invariate |

- **Da 355 a 371:** 16 controlli nuovi dell'installer (3 versione bloccata, 3 registro, 1 interruzione dopo la conferma, 1 collegamento dell'utente conservato, 3 giunzioni alla radice, 1 cartella collegata, 4 giunzioni annidate). Nessuna prova esistente modificata o tolta.
- Sotto AddressSanitizer manca `limite-memoria-decoder`, non applicabile ai binari strumentati.
- Durante le prove DeZippa è stato disinstallato dall'account e alla fine reinstallato dalla build finale.
- La prima esecuzione della prova di aggiornamento usava la copia scaricata dell'installer 0.1.0-pre1 ed è stata fermata da me perché in attesa (avviso di Windows sui file scaricati, non confermato né aggirato); ripetuta con la copia locale identica (SHA-256 `90df14f9…`, uguale all'asset pubblicato).
- Non eseguiti: fuzzing (i componenti interessati non sono cambiati), `--large`, la prova di integrazione sul disco reale, filesystem diversi da NTFS per l'installer.

### Spazio che si esaurisce

La vecchia prova dipendeva dallo spazio libero del disco reale ed è fallita una volta quando era cresciuto di alcuni GB. Ora `unit_test.cpp` simula lo spazio che cala durante la scrittura e verifica esito, arresto al 65º MiB, assenza di file, cartella di appoggio e registro; con il controllo periodico disattivato la prova fallisce. La prova sul disco reale resta: `DZ_INTEGRATION=1`, nome `integrazione-disco-pieno-durante`.

### CI (GitHub Actions)

- La prima corsa, su `f5a9efe`, è **fallita**: senza WinRAR i controlli sul corpus RAR avviavano comunque `Rar.exe`. Corretto in `14d4fef`; senza riferimento si verifica solo che l'estrazione non vada in crash (controlli `…-senza-riferimento`).
- La corsa su `15bcbb2` è riuscita. L'esito di quella con le correzioni dell'audit non è registrato in questo documento: vedi la scheda Actions.
- Permessi `contents: read`, credenziali non conservate nel checkout, nessun segreto usato, nessun binario caricato, nessuna release o tag. Le azioni sono fissate al commit.

### Cronologia pubblicata

Controllati i riferimenti su GitHub (sei rami e il tag): nessun `.pyc`, artefatto di build, chiave o certificato; nessun token o chiave privata fra quelli cercati; le sole password nei file sono quelle degli archivi di prova; nessun percorso del profilo utente o indirizzo privato. Gli autori usano `developer@ansofts.it`; il commit iniziale ha come committer l'indirizzo generico di GitHub. È una ricerca per modelli, non una garanzia. La cronologia non è stata riscritta.

## Matrice di piattaforma e filesystem

| Ambiente | Stato |
|---|---|
| Windows 11 x64 (10.0.26300) | **Provato** |
| Windows 10 | **Non provato.** Analisi statica: le importazioni richiedono almeno la 1607 (`GetDpiForWindow`); il manifest dichiara Windows 10/11; l'installer non controlla la versione |
| Processo non elevato | **Provato** (account membro degli amministratori) |
| Vero account standard | **Non provato** |
| NTFS | **Provato** |
| UNC / SMB | **Provato solo in locale** (`\\localhost\C$`, `tests/unc_tests.py`); server di rete, NAS e Samba non provati |
| FAT32, exFAT, supporti rimovibili | **Non provati** (servono un disco virtuale da amministratore o un supporto). Per progetto: niente Mark of the Web, recupero e controllo della cartella di appoggio |
| ReFS | **Non provato** |
| Cartella non scrivibile | **Provato** (ACL, anche via UNC); supporto fisicamente in sola lettura no |
| Spazio insufficiente | **Simulato** (riserva e spazio libero iniettato); disco davvero pieno no |
| Percorsi lunghi e Unicode | **Provato** |
| Estrazione interrotta e recupero | **Provato** (NTFS e UNC locale) |
| Installazione sotto percorsi con spazi e Unicode | **Provato** su cartella e chiave di prova |
| Portable | Registrazione e rimozione provate dalla suite; pacchetto scompattato altrove e uso manuale no |

## Finestre di avanzamento e password

| Aspetto | Stato |
|---|---|
| Disposizione, nomi accessibili (MSAA), Esc, Invio, annullamento, ordine di tabulazione della password | **Provato** al 100% |
| Scala oltre il 100% | **Non provata**; manifest `PerMonitorV2`, dialoghi in unità di dialogo |
| Contrasto elevato, lettore di schermo | **Non provati**; solo controlli standard con colori di sistema |
| Finestre dell'installer, disinstallazione da Impostazioni | **Non provate** |

Associazioni: dopo l'installazione pulita Windows apre con DeZippa `.zip .7z .rar .gz .tgz .001`; per gli altri sette tipi la scelta spetta all'utente (limite noto, invariato).

## Rilascio e firma

- Procedura: [BUILDING.md](../BUILDING.md). I pacchetti in `dist\0.2.0-pre1` **non sono firmati**; il certificato di prova non è stato usato e la firma in `package.ps1` non è stata riesercitata.
- La riproducibilità byte per byte tra cartelle o macchine diverse resta non raggiunta.

### SignPath Foundation

Condizioni lette il 01/01/2027 su <https://signpath.org/terms>.

- **Blocco:** richiedono una licenza approvata OSI per **tutti** i componenti e nessun componente proprietario. `7z.dll` contiene codice con la restrizione unRAR, che non è OSI. Prima di fare domanda serve chiarire con loro, oppure decidere sul supporto RAR. Nessun backend è stato modificato.
- Mancano: pagina «Code signing policy» con ruoli e informativa sulla privacy, ruoli di autori, revisori e approvatori, autenticazione a più fattori per tutti, build verificabile in CI con approvazione manuale di ogni firma.
- Chiedono inoltre una «reputazione verificabile», non definita, e l'approvazione è a loro discrezione.

## Blocchi per la 1.0 e prossimo passo

1. Decidere la firma del codice (SignPath con la questione unRAR, oppure un'alternativa a pagamento).
2. Eseguire ciò che richiede amministratore o altri dispositivi: `tests/admin-tests.ps1`, Windows 10 o dichiararlo non supportato, account standard, NAS, chiavetta, scala 150–200%.
3. Seconda revisione di sicurezza indipendente.

Milestone consigliata: **qualificazione su macchine reali** (punti 2 e 3) senza funzioni nuove, avviando in parallelo la decisione sulla firma.
