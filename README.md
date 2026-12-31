# DeZippa

**Double-click. Done.** — by anSofts

Double-Click Decompresser for most of the existing compressed file type.

Utility nativa per Windows che estrae un archivio compresso con un doppio clic, nella cartella in cui si trova, come Utility Compressione di macOS.

## Stato

Pre-release sperimentale 0.1.0-pre1 in preparazione (ramo `release/0.1.0-pre1`), **non pronta per la produzione** e non pubblicata: installer per utente, pacchetto portable, eseguibili non firmati. `7z.dll` gira in un processo separato in AppContainer. Contenuto, prove e limiti: [pre-release](docs/pre1/README.md).

## Documenti

- [Specifica di progetto](docs/SPECIFICA.md)
- [Architettura](docs/architettura.md) e [decisione sul motore](docs/decisioni/0001-motore-di-estrazione.md)
- [Protocollo IPC](docs/protocollo-ipc.md) e [threat model](docs/threat-model.md)
- Risultati: [ciclo 1](docs/ciclo1/README.md), [ciclo 1B](docs/ciclo1b/README.md), [ciclo 1C](docs/ciclo1c/README.md), [ciclo 2](docs/ciclo2/README.md), [ciclo 2B](docs/ciclo2b/README.md), [correzioni alla review](docs/fixes-2b/README.md)
- Storico: [fase 1](docs/fase1/README.md), [fase 1.1](docs/fase1.1/README.md)

## Licenza

Codice DeZippa: [Apache License 2.0](LICENSE). Le dipendenze hanno le proprie licenze, inclusa la restrizione unRAR: vedi [THIRD-PARTY.md](THIRD-PARTY.md).
