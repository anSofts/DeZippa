# Associazioni in Windows

DeZippa **si propone** come applicazione per gli archivi; la scelta dell'applicazione predefinita resta all'utente. Codice: `src/gui/associations.cpp`.

## Registrare e rimuovere

```powershell
DeZippa.exe --register
DeZippa.exe --unregister
```

Utente corrente, senza amministratore. Nessuna finestra. Codice di uscita: 0 riuscito; 1 non riuscito (la registrazione ha ripristinato lo stato precedente); 2 non riuscito e ripristino incompleto. Un percorso di installazione che contiene `%` è rifiutato, perché la shell lo altererebbe. Se si sposta la cartella di DeZippa va ripetuta la registrazione. Senza `--register` la distribuzione portable non scrive nel registro (salvo il profilo AppContainer, vedi sotto).

Dopo la registrazione: **Impostazioni > App > App predefinite > DeZippa** per assegnare le estensioni, oppure **Apri con > Scegli un'altra app** su un archivio.

## Estensioni

`.zip` `.7z` `.rar` `.tar` `.gz` `.tgz` `.bz2` `.tbz2` `.xz` `.txz` `.zst` `.tzst` `.001`

`.001` è un'estensione generica: DeZippa compare solo come proposta. Un file `.001` che non è un archivio dà "formato non supportato".

## Chiavi scritte (tutte in `HKEY_CURRENT_USER`)

| Chiave | Contenuto |
|---|---|
| `Software\Classes\anSofts.DeZippa.<est>` | ProgID per estensione: descrizione, `DefaultIcon`, comando `open`, `MultiSelectModel=Player` |
| `Software\Classes\.<est>\OpenWithProgids` | un valore con il nome del ProgID |
| `Software\Classes\Applications\DeZippa.exe` | nome, comando, tipi supportati |
| `Software\anSofts\DeZippa\Capabilities` | capacità per le app predefinite |
| `Software\RegisteredApplications` | valore `DeZippa` |

Non si scrivono `UserChoice` né il valore predefinito delle estensioni. Se l'utente aveva scelto DeZippa, la sua scelta resta dov'è e Windows chiede di nuovo.

**Ripristino.** Prima di scrivere si annota in `Software\anSofts\DeZippa\CreatedKeys` quali chiavi non esistevano. Se una scrittura fallisce, si rimettono i valori precedenti, si tolgono i nuovi e le chiavi appena create, rimaste vuote; Explorer è avvisato alla fine. Non è una transazione: un arresto del processo (o della macchina) a metà lascia scritture parziali, che una nuova `--register` o `--unregister` sistema. Registrazioni e rimozioni contemporanee sono serializzate da un mutex per utente e sessione.

**Rimozione.** Si cancellano solo i valori scritti da DeZippa; una chiave si elimina solo se è rimasta vuota ed è stata creata da DeZippa (o sta nel suo spazio di nomi). Mai cancellazioni ricorsive: ciò che altri hanno aggiunto resta. Registrazioni fatte con il ciclo 2 non hanno l'elenco: possono restare chiavi di estensione vuote. Se la cartella di DeZippa è stata spostata o cancellata, `--unregister` eseguito da una copia qualsiasi funziona ugualmente.

Nessuna estensione COM e nessuna DLL in Explorer. Nessun menu contestuale proprio: DeZippa compare in **Apri con** e, se predefinita, nel comando **Apri**.

## Icone

Alla registrazione si sceglie tra `DeZippa-Archive.ico` (tema app chiaro) e `DeZippa-Archive-Dark.ico` (tema scuro). Se il tema cambia, l'icona resta quella finché non si registra di nuovo: non c'è un processo che lo segua. Entrambe le varianti sono risultate leggibili da 16 a 64 px su fondo bianco e quasi nero (resa con GDI+, non in Explorer); la normale stacca poco dal fondo scuro.

## Ciò che `--unregister` non toglie

Il profilo AppContainer `anSofts.DeZippa.Worker`, i permessi di lettura su `DeZippaWorker.exe` e `7z.dll` e il registro dei residui in `%LOCALAPPDATA%\Dezippa`. Li dovrà rimuovere il disinstallatore.

`MultiSelectModel=Player` è scritto ma il suo effetto si vede solo in Explorer: non verificato.

## Multivolume

Si apre il primo volume (`.001`, `.part1.rar`, il `.zip` di una serie `.z01`). Aprire un volume successivo non estrae nulla: per RAR il messaggio invita ad aprire il primo; un `.002` non è associato.

## Da verificare a mano

Le prove automatiche aprono i file tramite la shell indicando il ProgID di DeZippa. **Non sono stati provati** il doppio clic reale in Explorer con DeZippa scelta come predefinita, l'aspetto delle icone in Explorer, la pagina delle app predefinite e la selezione multipla.
