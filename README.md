# DeZippa

**Double-click. Done.** — by anSofts

Double-Click Decompresser for most of the existing compressed file type.

Utility nativa per Windows che estrae un archivio compresso con un doppio clic, nella cartella in cui si trova, come Utility Compressione di macOS.

## Stato

Correzioni alla review del ciclo 2B (ramo `fixes/ciclo-2b-review`): `DeZippa.exe` estrae gli archivi passati come argomento, senza finestra principale; la CLI di prova resta `dzproto.exe`. **Nessun installer, nessun rilascio.** `--register` registra le associazioni per il solo utente corrente. `7z.dll` gira in un processo separato in AppContainer. Risultati e limiti: [correzioni alla review](docs/fixes-2b/README.md).

## Documenti

- [Specifica di progetto](docs/SPECIFICA.md)
- [Architettura](docs/architettura.md) e [decisione sul motore](docs/decisioni/0001-motore-di-estrazione.md)
- [Protocollo IPC](docs/protocollo-ipc.md) e [threat model](docs/threat-model.md)
- Risultati: [ciclo 1](docs/ciclo1/README.md), [ciclo 1B](docs/ciclo1b/README.md), [ciclo 1C](docs/ciclo1c/README.md), [ciclo 2](docs/ciclo2/README.md), [ciclo 2B](docs/ciclo2b/README.md), [correzioni alla review](docs/fixes-2b/README.md)
- Storico: [fase 1](docs/fase1/README.md), [fase 1.1](docs/fase1.1/README.md)

## Licenza

Codice DeZippa: [Apache License 2.0](LICENSE). Le dipendenze hanno le proprie licenze, inclusa la restrizione unRAR: vedi [THIRD-PARTY.md](THIRD-PARTY.md).
