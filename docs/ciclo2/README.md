# Ciclo 2 — integrazione con la shell e interfaccia di estrazione

31 dicembre 2026. Base: ciclo 1C (`1d16718`). Windows 11 Pro (10.0.26300), x64, MSVC 14.52, un monitor a 96 DPI.

## Che cosa c'è

- `DeZippa.exe`: nessuna finestra principale; estrae gli archivi passati come argomento, uno alla volta, con le stesse regole di `dzcore`.
- Finestra di avanzamento nativa dopo 500 ms, senza prendere il fuoco: icona, nome, operazione, barra, **Cancel**. Si chiude da sola.
- Richiesta password solo quando serve; dopo una password errata si richiede di nuovo.
- Messaggi d'errore distinti; nessun messaggio dopo un annullamento.
- [Associazioni per utente](../associazioni-windows.md), reversibili (`--register`, `--unregister`).
- Testi in risorse (`resources/ui.rc`), inglese predefinito.

Modifiche al motore: contatori di avanzamento; nuovo esito `access-denied`; un volume RAR successivo al primo è rifiutato; un 7z diviso con parti mancanti è riconosciuto come `missing-volume`. Il protocollo IPC, il lanciatore e l'isolamento non cambiano. Nessuna nuova dipendenza (solo `comctl32` e `shell32` di Windows).

## Risultati

| Verifica | Esito |
|---|---|
| Suite completa con `--large` | 262/262 |
| Suite con AddressSanitizer, senza `--large` | 253/253, nessuna segnalazione |
| Fuzzing, 180 s ciascuno | nomi 364.133, destinazione 45.914, registro 12.535, protocollo 608.538 esecuzioni; nessun errore |
| Sostituzione di `7z.dll` | superata |
| Due build pulite nella stessa cartella | `DeZippa.exe`, `DeZippaWorker.exe`, `dzproto.exe` identici |
| Processi e registrazioni residue dopo le prove | nessuno |

L'interfaccia non ha un bersaglio di fuzzing proprio: non interpreta dati dell'archivio.

### Prove richieste (`tests/gui_tests.py`)

| Richiesta | Che cosa è stato provato | Limite |
|---|---|---|
| Doppio clic da Explorer | apertura tramite la shell con il ProgID di DeZippa | **doppio clic reale non provato** |
| Associazioni e rimozione | chiavi presenti; registro identico a prima dopo la rimozione; `UserChoice` e predefiniti intatti | vista del registro del processo di prova |
| Estrazione rapida | nessuna finestra | |
| Estrazione lunga | finestra dopo la soglia, primo piano invariato, barra determinata, chiusura | |
| Annullamento | Cancel ed Esc; nessun file, nessun messaggio | |
| Password | richiesta, errata poi giusta, rinuncia, Invio | |
| Errori | danneggiato, formato, percorso non sicuro, volume mancante, accesso negato, worker terminato | disco pieno e limiti non provocati dall'interfaccia (coperti dalla suite CLI) |
| Concorrenza | 8 archivi insieme; 4 volte lo stesso | |
| Percorsi | Unicode, spazi, 457 caratteri | UNC e condivisioni non provati |
| DPI | controlli dentro la finestra | **solo 96 DPI**; cambio di monitor non provato |
| Icone | resa a 16–64 px su chiaro e scuro | **non viste in Explorer** |
| Nessun parziale | terminazione forzata a metà, poi recupero | |
| Isolamento | suite del ciclo 1C invariata; `7z.dll` non caricata da `DeZippa.exe` | |

## Prestazioni

`python tests/measure_gui.py <dzproto-1C> --large`: dall'avvio alla fine del processo, versioni alternate, mediana di 20 (piccoli) e 3 (grandi).

| Caso | `dzproto` 1C | `dzproto` ciclo 2 | `DeZippa.exe` | `DeZippa.exe` − 1C |
|---|---|---|---|---|
| ZIP piccolo | 0,180 s | 0,168 s | 0,187 s | +8 ms |
| 7z piccolo | 0,189 s | 0,190 s | 0,204 s | +15 ms |
| RAR piccolo | 0,178 s | 0,172 s | 0,197 s | +19 ms |
| TAR.GZ piccolo | 0,164 s | 0,173 s | 0,196 s | +32 ms |
| 7z, dizionario 256 MiB | 1,20 s | 1,23 s | 1,30 s | +8% |
| TAR.GZ 4,5 GiB | 32,3 s | 32,6 s | 33,8 s | +5% |
| ZIP64 4,5 GiB | 32,5 s | 28,2 s | 29,9 s | −8% |
| 20.000 file | 72,8 s | 76,9 s | 69,0 s | −5% |

Il costo del frontend sugli archivi piccoli è di 8–32 ms. Sui casi grandi le differenze, di segno opposto, stanno nella variabilità tra esecuzioni. La riga `dzproto` ciclo 2 resta vicina al 1C: la soglia approvata per l'isolamento (+150 ms, +15% rispetto al 1B) non è stata consumata, ma il 1B non è stato rimisurato.

## Criticità residue

- Il nome dell'archivio è mostrato com'è: caratteri di controllo bidirezionali possono ingannare.
- Collegamenti ignorati e Mark of the Web non applicabile (volumi senza stream) non producono avvisi.
- Dopo una password errata si ripete l'intera estrazione: costoso per archivi grandi.
- Barra indeterminata quando l'archivio non dichiara il totale (TAR compressi).
- La cartella di appoggio `.dezippa-*` è visibile durante le estrazioni lunghe; dopo un arresto forzato resta fino al successivo avvio.
- Nessuna gestione di disconnessione o spegnimento: provvede il recupero al successivo avvio.
- Cambiando tema l'icona associata non cambia finché non si registra di nuovo.
- Un volume successivo al primo non viene reindirizzato al primo: si mostra un messaggio.
- La finestra usa controlli e colori di sistema; l'identità è data dall'icona, i colori del Brand Pack non sono applicati ai controlli.

## Da fare prima della prima release stabile

1. Doppio clic reale in Explorer con DeZippa predefinita, selezione multipla, "Apri con", pagina delle app predefinite, icone nei due temi.
2. DPI 125–200% e più monitor; lettore di schermo; contrasto elevato.
3. Windows 10; installazione in `Program Files`; utente standard e più utenti; antivirus di terze parti; Accesso controllato alle cartelle.
4. Percorsi UNC, supporti rimovibili, FAT32/exFAT, disco realmente pieno.
5. Volume successivo al primo per RAR4.
6. Installer e disinstallatore (compresi profilo AppContainer e permessi), firma degli eseguibili.
7. Restano aperti dal ciclo 1C: traffico di rete non catturato, `7z.dll` non strumentata, worker senza fuzzing, ARM64.
8. Review indipendente del codice.
