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

- `setup.cpp`: nello spostare i file dell'utente non si sovrascrive né si cancella nulla e non si attraversano junction o collegamenti. La rimozione dell'attributo di sola lettura riguarda i soli nomi installati.
- `main.cpp` del setup: il disinstallatore si sposta in `%LOCALAPPDATA%\Programs`, cartella dell'utente, e si cancella con lo stesso `cmd.exe` di prima. Se il processo è terminato a metà la voce in «App installate» può restare senza disinstallatore: si recupera rieseguendo l'installer.
- Non cambiati: nessuna scrittura di `UserChoice`, isolamento del worker, confinamento della scrittura.
- Nessuna revisione indipendente. Restano i rischi del [threat model](../threat-model.md).

## Comandi ed esiti

Qualificazione finale sul codice `14d4fef`, con albero pulito.

| Comando | Esito |
|---|---|
| `scripts\release.ps1` (build pulita, suite, pacchetti, verifica) | **355/355**, pacchetti verificati, codice 0 |
| `tests\release_tests.py` sull'installer 0.2.0-pre1 | 23/23, codice 0 |
| `sanitize.ps1 -SkipFuzz -InstrumentDll` (AddressSanitizer, `7z.dll` strumentata) | **354/354**, codice 0, nessuna segnalazione |
| Suite `--headless` senza WinRAR, come in CI (in locale) | 297/297, codice 0 |

- **Da 353 a 355:** tre controlli nuovi sullo spazio che si esaurisce, uno in meno (`disco-pieno-durante`, ora prova di integrazione).
- Sotto AddressSanitizer manca `limite-memoria-decoder`, non applicabile ai binari strumentati.
- Per la suite completa DeZippa è stato disinstallato dall'account e poi reinstallato dalla build finale (`gui-associazioni` richiede che non sia registrato).
- Prima della qualificazione, sull'installer vero (`f637e94`, stesso codice del setup): aggiornamento da 0.1.0-pre1, ripetizione, programma aperto, disinstallazione silenziosa: uscite 0, 0, 2, 2, 0; file dell'utente conservato; nessun residuo.
- Baseline su `6c8323d` con DeZippa installato: 329/330 (`gui-associazioni` saltata).
- Non eseguiti: fuzzing (i quattro componenti interessati non sono cambiati), `--large`, la prova di integrazione sul disco reale.

### Spazio che si esaurisce

La vecchia prova dipendeva dallo spazio libero del disco reale ed è fallita una volta quando era cresciuto di alcuni GB. Ora `unit_test.cpp` simula lo spazio che cala durante la scrittura e verifica esito, arresto al 65º MiB, assenza di file, cartella di appoggio e registro; con il controllo periodico disattivato la prova fallisce. La prova sul disco reale resta: `DZ_INTEGRATION=1`, nome `integrazione-disco-pieno-durante`.

### CI (GitHub Actions)

- La prima corsa, su `f5a9efe`, è **fallita**: senza WinRAR i controlli sul corpus RAR avviavano comunque `Rar.exe`. Corretto in `14d4fef`; senza riferimento si verifica solo che l'estrazione non vada in crash (controlli `…-senza-riferimento`).
- L'esito della corsa successiva non è registrato in questo documento: vedi la scheda Actions.
- Permessi `contents: read`, credenziali non conservate nel checkout, nessun segreto usato, nessun binario caricato, nessuna release o tag. Le azioni sono indicate per tag, non per commit.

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
