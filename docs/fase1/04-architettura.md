# 04 — Architettura, repository e toolchain

## Componenti

```
dezippa.exe (GUI)      dezippa-cli.exe (console)
  progresso, password      argomenti, codici di uscita
        \                    /
              libreria core
   rilevamento · motore · destinazione sicura · limiti · log
        |                        |
     7z.dll                 filesystem Win32
```

Due eseguibili perché un programma Windows è o grafico (nessuna console al doppio clic) o di console; condividono tutta la logica.

- **core** non conosce finestre: espone avanzamento, richiesta password e annullamento come callback.
- **motore**: un'interfaccia piccola (`open`, `list`, `extract` verso un *sink*) con una sola implementazione, 7-Zip.
- **destinazione sicura**: l'unico componente che crea file. Il motore non riceve mai percorsi di destinazione.
- **shell**: registrazione per utente (`HKCU`) di associazioni e verbi; nessuna DLL caricata in Esplora nell'MVP.

## Flusso di estrazione

1. Percorso completo dell'archivio (mai la working directory).
2. Riconoscimento dalla firma.
3. Creazione, accanto all'archivio, di una cartella di appoggio nuova `.dezippa-<GUID>`.
4. Estrazione in streaming nella cartella di appoggio, con convalida di ogni voce.
5. A fine lavoro si decide in base a ciò che è stato estratto:
   - un solo elemento alla radice (file o cartella): lo si sposta accanto all'archivio;
   - più elementi: la cartella prende il nome dell'archivio.
6. Collisioni: `nome 2`, `nome 3`, … con spostamento che fallisce se la destinazione esiste, quindi senza sovrascrivere.
7. Errore o annullamento: si elimina solo la cartella di appoggio, senza seguire reparse point.

Vantaggi: non serve elencare prima l'archivio (utile per i TAR compressi), il rollback è circoscritto, non si vedono risultati a metà. Se il processo viene terminato a forza può restare una cartella `.dezippa-*`.

I TAR compressi vanno estratti concatenando due flussi senza file temporaneo: è il primo punto da dimostrare con un prototipo.

## Concorrenza e interfaccia

- Un processo per archivio; più archivi selezionati non condividono stato. Un limite al parallelismo si valuterà con le misure.
- Barra di avanzamento solo dopo circa 1 secondo, con Annulla.
- Password: finestra di dialogo Win32; il buffer viene azzerato dopo l'uso. Si verifica prima di creare l'output, ove il formato lo permette.
- Errori: un messaggio breve con la causa; dettagli nel log, se attivato.
- DPI: manifest *Per-Monitor V2*.

## Configurazione (ciclo 5)

File di testo in `%APPDATA%\Dezippa`, oppure accanto all'eseguibile nella versione portable. Impostazioni assenti o non valide tornano ai valori predefiniti. Nessuna opzione disattiva il confinamento nella destinazione.

## Struttura del repository

```
src/core/      rilevamento, motore, destinazione, limiti
src/app/       eseguibile grafico
src/cli/       eseguibile console
src/shell/     registrazione per utente
third_party/   versione e hash SHA-256 di 7-Zip (sorgenti scaricati dallo script)
tests/         unit, integration, e2e, fuzz, corpus
installer/     script Inno Setup
scripts/       download verificato, build, pacchetti
docs/
```

## Toolchain

- MSVC 14.52, CMake e Ninja inclusi in Visual Studio, con `CMakePresets.json`.
- Test unitari con GoogleTest tramite vcpkg (dipendenza solo di sviluppo, BSD-3); end-to-end in PowerShell con confronto SHA-256.
- Fuzzing con libFuzzer e AddressSanitizer.
- Gli archivi malevoli di prova si generano da script, non si scaricano.
- Archivi RAR di prova: creati con WinRAR, piccoli, versionati nel repository.
- Build riproducibile: versioni e hash fissati, `/Brepro`.
- CI su GitHub Actions: proposta per il ciclo 2, da approvare.
