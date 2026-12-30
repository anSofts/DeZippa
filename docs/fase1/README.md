# Fase 1 — analisi e proposta (31/12/2026)

**Stato: D1, D4 e D5 approvate; D2, D3 e D6 sospese, vedi [fase 1.1](../fase1.1/README.md). Nessun codice è stato scritto.**

| Documento | Punti della specifica (§12) |
|---|---|
| [01 — Ambiente locale](01-ambiente.md) | ricognizione |
| [02 — Fattibilità e stack](02-fattibilita-stack.md) | 1, 2 |
| [03 — Formati, crittografie, licenze](03-formati-licenze.md) | 3, 4 |
| [04 — Architettura, repository, toolchain](04-architettura.md) | 5, 10 |
| [05 — Threat model](05-threat-model.md) | 6 |
| [06 — MVP, roadmap, rischi](06-roadmap-mvp-rischi.md) | 7, 8, 9 |

## In sintesi

- **Fattibile**, con due limiti imposti da Windows: l'app non può impostarsi da sola come predefinita, e il menu contestuale principale di Windows 11 richiede un pacchetto firmato.
- **Proposta:** C++20 + Win32, un solo motore di decompressione (`7z.dll` di 7-Zip) e un livello filesystem nostro, unico a scrivere su disco.
- **libarchive scartato come motore** perché non decifra 7z, RAR e RAR5.

## Decisioni da approvare

| # | Decisione | Proposta |
|---|---|---|
| D1 | Linguaggio e UI | C++20, Win32, CRT statico |
| D2 | Motore | `7z.dll` compilata dai sorgenti ufficiali 7-Zip 26.07 non modificati |
| D3 | Licenze | DeZippa resta Apache-2.0; `7z.dll` separata e sostituibile, con la sua licenza (LGPL + restrizione unRAR) |
| D4 | Link simbolici e hard link negli archivi | non crearli nell'MVP |
| D5 | MVP | ZIP, 7z, RAR, TAR e TAR compressi, x64 (vedi doc 06) |
| D6 | Scaricare i sorgenti 7-Zip nella cartella del progetto | necessario per il ciclo 1 |

Autorizzazioni che serviranno più avanti, non ora: componente Visual Studio «MSVC ARM64» (ciclo 6), Inno Setup (ciclo 5), eventuale certificato di firma.
