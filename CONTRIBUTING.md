# Contributing to DeZippa

DeZippa is an extraction utility, not an archive manager. Changes that add a main window, resident processes, telemetry, network access or archive creation are out of scope.

## Before you start

- Open an issue to discuss anything larger than a small fix.
- Report security problems privately: see [SECURITY.md](SECURITY.md).
- Do not attach private or third-party confidential archives to issues.

## Development

- Read [basic_instructions.md](basic_instructions.md): the permanent engineering rules. Work goes to the `develop` branch.

- Build: [docs/BUILDING.md](docs/BUILDING.md).
- Keep the process boundary: only `DeZippaWorker.exe` loads `7z.dll`, and the worker never creates files.
- Do not add dependencies without discussion. Any third-party code, asset or test file must come with its source and licence, and be recorded in [THIRD-PARTY.md](THIRD-PARTY.md). Do not commit third-party test archives: add them to the download manifest `tests/corpus.json`.
- Add or update tests for behaviour you change and say what you ran and what you did not.
- Existing comments and design documents are mostly in Italian; issues and pull requests in English or Italian are welcome.

## Licence of contributions

Unless you state otherwise, contributions intentionally submitted for inclusion are licensed under the Apache License 2.0, as described in section 5 of the [LICENSE](LICENSE). No separate contributor agreement is required. Only submit work you have the right to contribute. The icons and logos in `assets/` are not covered by the Apache License.
