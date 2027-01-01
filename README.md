<p align="center">
  <picture>
    <source media="(prefers-color-scheme: dark)" srcset="assets/branding/logos/DeZippa-Logo-Horizontal-Dark.svg">
    <img src="assets/branding/logos/DeZippa-Logo-Horizontal-Light.svg" width="440" alt="DeZippa">
  </picture>
</p>

<h1 align="center">Double-click. Done.</h1>

<p align="center"><strong>DeZippa by anSofts</strong> · Made in Italy</p>

<p align="center">
  <a href="https://github.com/anSofts/DeZippa/releases/tag/v0.1.0-pre1"><img src="https://img.shields.io/badge/version-0.1.0--pre1-B6F43C?labelColor=17191B" alt="Version 0.1.0-pre1"></a>
  <img src="https://img.shields.io/badge/status-pre--release-F2B134?labelColor=17191B" alt="Status: pre-release">
  <img src="https://img.shields.io/badge/platform-Windows%20x64-B6F43C?labelColor=17191B" alt="Platform: Windows x64">
  <a href="LICENSE"><img src="https://img.shields.io/badge/source%20license-Apache%202.0-B6F43C?labelColor=17191B" alt="Source license: Apache 2.0"></a>
  <img src="https://img.shields.io/badge/C%2B%2B-20-B6F43C?labelColor=17191B" alt="Language: C++20">
</p>

<p align="center">
  <a href="https://github.com/anSofts/DeZippa/releases/download/v0.1.0-pre1/DeZippa-0.1.0-pre1-x64-setup.exe"><img src="https://img.shields.io/badge/Download-Installer-B6F43C?style=for-the-badge&labelColor=17191B" alt="Download the installer"></a>
  <a href="https://github.com/anSofts/DeZippa/releases/download/v0.1.0-pre1/DeZippa-0.1.0-pre1-x64-portable.zip"><img src="https://img.shields.io/badge/Download-Portable%20ZIP-B6F43C?style=for-the-badge&labelColor=17191B" alt="Download the portable package"></a>
  <a href="https://ansofts.it/dezippa"><img src="https://img.shields.io/badge/Website-ansofts.it%2Fdezippa-17191B?style=for-the-badge&labelColor=17191B" alt="Official website"></a>
</p>

<p align="center">
  <a href="https://github.com/anSofts/DeZippa/releases/tag/v0.1.0-pre1">Release notes and checksums</a> ·
  <a href="#supported-formats">Formats</a> ·
  <a href="#requirements-and-installation">Installation</a> ·
  <a href="#known-limitations-of-the-pre-release">Limitations</a> ·
  <a href="#licensing">Licensing</a>
</p>

> [!WARNING]
> **Experimental pre-release — not production-ready.**
> Keep a copy of important data. This version has not been fully tested.

The download links point to the latest **published** pre-release, `0.1.0-pre1`. The sources are at `0.2.0-pre1`, which is not published yet: see the [changelog](CHANGELOG.md).

<picture>
  <source media="(prefers-color-scheme: dark)" srcset="assets/icons/archives/DeZippa-Archive-Dark.png">
  <img src="assets/icons/archives/DeZippa-Archive.png" width="150" align="right" alt="DeZippa archive icon">
</picture>

DeZippa is a native Windows utility that extracts an archive right next to the archive itself. There is no main window, no resident process and no archive manager to learn: double-click a supported file and the content appears in the same folder. A progress window appears only when an extraction takes a while, and you are asked for a password only when one is needed.

## What it does

- An archive with a single top-level item is extracted as that item; otherwise the content goes into a folder named after the archive.
- Existing files are not overwritten: a numbered name is used instead.
- Content is extracted into a temporary staging folder and renamed into place only when the whole extraction succeeds.
- Symbolic links and hard links stored in archives are not created (you get a warning).
- On NTFS, the Mark of the Web of a downloaded archive is copied to the extracted files.
- The 7-Zip decoder (`7z.dll`) is loaded only by a separate worker process, `DeZippaWorker.exe`, which runs in a Windows AppContainer with no capabilities. This reduces the impact of a decoder flaw; it does not rule one out. See the [threat model](docs/threat-model.md) for what was checked and what was not.
- After a successful extraction the extracted item is selected in File Explorer, without taking the focus (from 0.2.0-pre1).
- No telemetry and no network access. Passwords are not written to disk.

## Supported formats

| Format | Extensions | Notes |
|---|---|---|
| ZIP, ZIP64 | `.zip` | ZipCrypto and AES passwords |
| 7z | `.7z` | including encrypted headers |
| RAR 4 and RAR 5 | `.rar` | extraction only, with passwords |
| TAR | `.tar` | |
| gzip, bzip2, xz, Zstandard | `.gz` `.bz2` `.xz` `.zst` | single files and compressed TAR (`.tgz` `.tbz2` `.txz` `.tzst`) |
| Split archives | `.001`, `.zip` + `.z01`, `.partN.rar` | open the first volume (`.001`, `.part1.rar`) or, for `.z01` sets, the `.zip` |

Creating or modifying archives is out of scope. Other formats (ISO, CAB, ...) are not supported.

## Requirements and installation

Windows 11 x64. Windows 10 (1809 or later) has **not** been tested: its compatibility has only been looked at statically. There is no ARM64 build.

- **Installer** (`DeZippa-0.1.0-pre1-x64-setup.exe`): current user only, no administrator rights. It installs to `%LOCALAPPDATA%\Programs\DeZippa` and assigns the supported types to DeZippa; uninstalling restores the previous assignments. Windows keeps choices you had already made, and may ask which app to use for `.tar .bz2 .tbz2 .xz .txz .zst .tzst` until you pick DeZippa in Settings.
- **Portable** (`DeZippa-0.1.0-pre1-x64-portable.zip`): unzip into a folder only you can write to and drag an archive onto `DeZippa.exe`. `--register` adds it to "Open with"; `--unregister` removes it. The AppContainer profile created on first use stays on the system.

**Signature.** The published executables are signed with a **self-signed test certificate** only. Windows does not recognise the publisher and SmartScreen may warn. Do **not** add that certificate to any trusted store. Compare the SHA-256 of your download with `SHA256SUMS.txt` (this detects a damaged download; it is not proof of origin).

## Known limitations of the pre-release

- Not verified: Windows 10; FAT32, exFAT and ReFS volumes; network shares on another computer or NAS (UNC paths were tested only through the local share of the test machine); removable drives; a really full disk; installation under Program Files; a standard (non-administrator) account.
- Not verified: the installer's own dialogs, uninstalling from Settings, display scaling above 100%, high contrast, screen readers.
- FAT32 and exFAT have no Mark of the Web, and DeZippa does not apply its staging-folder checks or automatic crash recovery there.
- A program running as the same user can still tamper with extracted files during publication: the window is narrowed, not closed.
- After a wrong password the whole extraction is repeated, which is slow for large archives.
- Default safety limits: 256 GiB of output, 1,000,000 entries, expansion ratio 1000 (above 1 GiB), decoder memory 4 GiB or half the RAM, 2 hours of CPU time, 256 MiB of disk space kept free.
- Some archives accepted by other tools are rejected (for example a ZIP with a truncated comment or data after the compressed stream). Some RAR4 files with legacy name encodings may show unreadable names.
- The review fixes are recorded as **conditional pass**: see [docs/fixes-2b](docs/fixes-2b/README.md) and [docs/pre1](docs/pre1/README.md) (in Italian).

## Building from source

See [docs/BUILDING.md](docs/BUILDING.md).

## Contributing and security

See [CONTRIBUTING.md](CONTRIBUTING.md). Please report vulnerabilities privately, as described in [SECURITY.md](SECURITY.md).

## Licensing

- **DeZippa's own source code** is licensed under the [Apache License 2.0](LICENSE). Copyright 2026 anSofts. See [NOTICE](NOTICE).
- **7-Zip (`7z.dll`)**, Copyright (C) Igor Pavlov, is a separate, replaceable library under the GNU LGPL, with BSD-licensed parts and the **unRAR restriction**. Because of that restriction, the binary distribution as a whole should not be considered open source under the Open Source Definition.
- **Icons and logos** in `assets/` are property of anSofts and are **not** covered by the Apache License.

Details: [THIRD-PARTY.md](THIRD-PARTY.md).

## Project documents

Design documents and test reports are in Italian: [specification](docs/SPECIFICA.md), [architecture](docs/architettura.md), [engine decision](docs/decisioni/0001-motore-di-estrazione.md), [IPC protocol](docs/protocollo-ipc.md), [threat model](docs/threat-model.md). They are dated records and may describe earlier stages of the project.
