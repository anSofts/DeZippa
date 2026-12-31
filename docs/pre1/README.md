# Pre-release 0.1.0-pre1

**Experimental pre-release — not production-ready.** Ramo `release/0.1.0-pre1`. Nessun tag, push o pubblicazione.

Il ramo è stato creato con le correzioni alla review in stato [CONDITIONAL PASS](../fixes-2b/README.md): le verifiche mancanti indicate lì restano aperte e vanno chiuse prima del tag.

## Contenuto di `dist\0.1.0-pre1`

`powershell -File scripts\package.ps1`, dopo `build-7zip.ps1` e `build.ps1`:

| File | Cosa contiene |
|---|---|
| `DeZippa-0.1.0-pre1-x64-setup.exe` | installer per utente |
| `DeZippa-0.1.0-pre1-x64-portable.zip` | `DeZippa.exe`, `DeZippaWorker.exe`, `7z.dll`, licenze, NOTICE, README |
| `7-Zip-26.07-source.zip` | sorgente corrispondente di `7z.dll` e script di compilazione (LGPL) |
| `SHA256SUMS.txt` | impronte dei tre file sopra |

**Firma solo di prova.** Dal 31/12/2026, per le prove, la build è firmata con un certificato autofirmato, `CN=anSofts self-signed (test only)`, in `Cert:\CurrentUser\My` del computer di build, chiave non esportabile, scadenza 31/12/2027: `scripts\package.ps1 -Thumbprint <impronta>` firma `DeZippa.exe`, `DeZippaWorker.exe`, `7z.dll` e l'installer. **Non è un certificato valido per la distribuzione:** il certificato non è tra le radici attendibili (non è stato aggiunto), Windows non riconosce l'editore e SmartScreen può avvisare. Senza marca temporale la firma non vale oltre la scadenza del certificato. Senza `-Thumbprint` i pacchetti restano non firmati; la riproducibilità byte per byte riguarda i binari non firmati.

## Installer

`DeZippaSetup.exe` è un programma nativo, senza strumenti esterni e senza amministratore.

- Installa in `%LOCALAPPDATA%\Programs\DeZippa`, registra le associazioni (solo «Apri con»; le app predefinite non cambiano), crea il profilo AppContainer e la voce in «App installate».
- Aggiornamento: la versione nuova si prepara in `DeZippa.new`, la precedente resta in `DeZippa.old` finché tutto non è riuscito. Un errore la ripristina; un processo terminato a metà viene annullato all'esecuzione successiva. Non è una transazione unica.
- Se DeZippa è in esecuzione o la cartella contiene altro, non cambia nulla.
- Disinstallazione: toglie associazioni, profilo, voce e i soli file installati. Un registro di estrazioni da recuperare in `%LOCALAPPDATA%\Dezippa` resta. Il disinstallatore continua da una copia temporanea, cancellata da `cmd.exe` un paio di secondi dopo: un antivirus potrebbe segnalarlo.
- La disinstallazione toglie le associazioni anche se nel frattempo è stata registrata una copia portable.
- `--quiet` non mostra finestre. Codici: 0 riuscito, 1 non riuscito, 2 in esecuzione, 3 annullato, 4 cartella con altro.

## Prove fatte

| Prova | Esito |
|---|---|
| `installer-*` in `dz_unit_test` (cartella e chiave di appoggio): errore a ogni passo, processo terminato a ogni passo, installazione, aggiornamento, file in uso, disinstallazione, cartella altrui | superate |
| Installer vero su questo computer, silenzioso: installazione, estrazione di uno ZIP, aggiornamento sopra, disinstallazione | superata; nessuna cartella, voce, associazione, profilo, copia temporanea o processo residuo |
| `7z.dll` compilata dal solo pacchetto dei sorgenti | stessi byte di quella distribuita |
| Suite completa (senza `--large`) sul ramo di rilascio | 330/330 |

La prova dell'installer vero è stata ripetuta sui pacchetti firmati, con lo stesso esito.

## Verifiche prima del tag (31/12/2026)

`tests/release_tests.py` sulla build firmata. **Il tag `v0.1.0-pre1` non va ancora creato:** resta aperto il doppio clic reale.

| Voce richiesta | Stato | Come |
|---|---|---|
| Estrazione di archivi cifrati | **Verificato** | ZIP AES, 7z con intestazioni cifrate, RAR5: password errata, poi giusta; rinuncia alla password |
| Annullamento | **Verificato** | pulsante Cancel durante l'estrazione |
| Crash del worker | **Verificato** | `DeZippaWorker.exe` terminato: messaggio, uscita 12 |
| Nessun file parziale pubblicato | **Verificato** | annullamento, crash, programma ucciso; il residuo si recupera all'estrazione successiva |
| Nessun processo residuo | **Verificato** | dopo ogni caso |
| Installazione pulita, aggiornamento, disinstallazione, profilo AppContainer | **Verificato** | prova completa sull'installer firmato, 21/21 (sha256 `4cc48598…3561`); aggiornamento con DeZippa aperto rifiutato (codice 2) e poi riuscito |
| Associazioni reversibili | **Verificato** | registro confrontato prima dell'installazione e dopo la disinstallazione, nessuna differenza; le scelte di app predefinita non cambiano |
| Doppio clic reale da Explorer | **Non verificato** | serve una persona: la prova non è automatizzata. La prova completa apre l'archivio tramite la shell, non con il mouse |

Per chiudere: reinstallare, poi provare il doppio clic. La prova completa (`python -X utf8 tests\release_tests.py` in un terminale) parte solo con DeZippa non installato.

Disinstallando con DeZippa scelta come predefinita (in modo silenzioso) la scelta dell'utente in Windows resta, e torna valida reinstallando. Non provati: finestre dell'installer, disinstallazione da Impostazioni, portable scompattato altrove. Restano aperte anche le voci delle [correzioni alla review](../fixes-2b/README.md).
