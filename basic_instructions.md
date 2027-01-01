# DeZippa — basic engineering instructions

Permanent rules for anyone, human or AI agent, who works on this repository. **Read this file before every task and every new user turn.** Requirements are in [docs/SPECIFICA.md](docs/SPECIFICA.md); design in [docs/architettura.md](docs/architettura.md) and [docs/threat-model.md](docs/threat-model.md).

## Architecture to preserve

- C++20 and Win32, no heavy frameworks or runtimes. Static MSVC runtime.
- Decoder Abstraction Layer (`src/core/types.h`). Only `src/worker/sevenzip.cpp` includes 7-Zip headers.
- Process boundary: only `DeZippaWorker.exe` loads `7z.dll`. The worker runs in an AppContainer without capabilities, inside a Job Object, and never creates files. Only the parent process writes, through `Destination`. If isolation cannot be established, nothing is extracted.
- `DeZippa.exe` and `dzproto.exe` share `dzcore`: same destination rules, limits and isolation.
- `7z.dll` stays a separate, replaceable file (LGPL). No run-time signature or hash check on it.

## Behaviour and guarantees to preserve

- One-click extraction next to the archive, no main window, no resident process.
- Automatic selection of the extracted item in File Explorer, without stealing focus.
- Numbered collision names as on macOS (`name 2.ext`). Nothing is ever overwritten.
- Single-root and multi-root publication behaviour.
- Transactional publication, path containment, ownership checks and rollback. Fail closed: never weaken a guarantee to support one more file system or scenario.
- Password handling: never written to disk, logs or command lines, never sent anywhere.
- Mark of the Web propagation where the volume supports it.
- Every currently supported archive format.
- No telemetry, advertising, mandatory network access, cloud services or automatic updates.
- Windows integration only through documented mechanisms. `UserChoice` is never written or circumvented.

## Untrusted input

Archives, their file names and metadata, multivolume parts, IPC messages and the worker process itself are untrusted. The recovery journal is validated before use.

## Quality

- Never weaken compiler warnings, security options, checks or tests to make something pass.
- Avoid unrelated refactoring, premature abstraction and unnecessary dependencies.
- Use targeted file reads, concise reports and non-redundant validation: do not repeat a check that already passed on the same code.
- Add or update tests for changed behaviour. A feature is not done because it compiles.
- Report actual commands and results. State what was not run or not verified; keep static analysis and run-time validation apart. Do not claim compatibility with untested environments.
- Never attribute to anSofts activities or verifications that did not happen.

## Licences

- DeZippa code: Apache-2.0. Icons and logos in `assets/` are not covered by it.
- 7-Zip: LGPL, BSD parts and the unRAR restriction. Keep notices, licence texts, corresponding source package and replaceability of `7z.dll`. Record any third-party addition in `THIRD-PARTY.md`.
- Do not use, reproduce or embed Apple proprietary code.

## Git and releases

- Two permanent branches: `main` and `develop`. Work happens on `develop`; do not create milestone branches. Older branches are kept as history.
- Synchronise with fast-forward only. Stop on unexpected divergence or uncommitted changes. Never discard existing work.
- Focused commits.
- **Never push, publish a release, create or move a tag, or merge into `main` without explicit authorisation from the project owner.** Never replace published release assets.
- Keep the original repository `anSofts/DeZippa`: do not rename it or create new ones.
- Never commit secrets, personal information (private e-mail addresses included; the public contact is `developer@ansofts.it`) or generated build artifacts.
- Until the owner decides otherwise, releases keep the label "Experimental pre-release — not production-ready".

## The machine

Without authorisation: no system-wide installation, no global security or trust-store changes, no administrator elevation, no certificates or external credentials. Disk-space and file-system tests use disposable locations and never fill the system disk or touch unrelated volumes. Read `tests/release_tests.py`, `tests/admin-tests.ps1` and `tests/explorer-manual.ps1` before running them: they change machine state or need a person.
