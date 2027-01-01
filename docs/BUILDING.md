# Building DeZippa

## Requirements

- Windows 11 x64.
- Visual Studio with the C++ x64 toolset, a Windows SDK and the "C++ CMake tools for Windows" component (CMake 3.28 or later and Ninja). Tested with Visual Studio 2026 (MSVC 14.52) and Windows SDK 10.0.26100.0; other versions are untested.
- Git and Windows PowerShell 5.1.
- Network access on the first build, to download the 7-Zip sources from GitHub.

## Build

From the repository root, in this order:

```powershell
powershell -ExecutionPolicy Bypass -File scripts\build-7zip.ps1 -Variant dll
powershell -ExecutionPolicy Bypass -File scripts\build.ps1
```

The first script fetches 7-Zip 26.07 at the commit in `third_party/7zip.lock.json`, checks every file against `third_party/7zip.sha256` and builds `build\bin\7z.dll`. The second builds `DeZippa.exe`, `DeZippaWorker.exe`, the installer and the test programs into `build\bin`. The order matters: the installer target is created only if `7z.dll` already exists. A message saying that `vswhere.exe` is not recognised may be printed by the Visual Studio environment script; it does not stop the build.

## Release procedure

```powershell
powershell -ExecutionPolicy Bypass -File scripts\release.ps1
```

From a clean `build\cmake` and `build\bin`, it verifies the pinned 7-Zip sources, builds, runs the test suite, creates the packages and verifies them. It stops at the first failure and **publishes nothing**: no push, tag or release. `-Headless` skips the window and WinRAR tests (used by CI); `-SkipTests` is only for trying the packaging.

The version is set in one place, `CMakeLists.txt` (`project(... VERSION x.y.z)` and `DZ_VERSION_SUFFIX`). `packaging/README.txt` names it too, and `scripts\verify-release.py` fails if they differ. Give every package set that leaves the machine a new version.

## Packages

`scripts\package.ps1` creates the installer, the portable ZIP, the 7-Zip source ZIP and `SHA256SUMS.txt` in `dist\<version>`. **It deletes and recreates that version's folder**, so keep a copy of published files elsewhere. `python scripts\verify-release.py` checks versions, checksums, package contents, licence texts, the 7-Zip sources against the manifest and the installer payload against the portable files.

## Signing

Packages are unsigned unless `-Thumbprint` is given. The only certificate used so far is a **self-signed test certificate**: it proves nothing about the publisher and must not be added to trusted stores. There is no production code signing.

## Continuous integration

`.github/workflows/build.yml` runs the release procedure with `-Headless` on `windows-2025`. It has read-only permissions, uses no secrets and uploads no binaries. It has not run yet.

## Reproducibility

The link step uses `/Brepro`. `7z.dll` built with the toolchain above is 1,667,584 bytes, SHA-256 `e4a4b8bc8574d0d6f1d43daaa29da5a557ed2c7bba28106146103283f9629b7c`, and matches the published DLL once its test signature is removed. `DeZippa.exe` and `DeZippaWorker.exe` are **not** byte-identical when built from a different folder: identifiers derived from the source path and the build hash differ. The published files are signed, so their hashes differ from a local build.

## Tests

The tests need Python 3.14. `build-7zip.ps1` without `-Variant` also builds `7zz.exe`, used to create test archives; RAR test archives require an installed, licensed WinRAR. `python scripts\fetch-corpus.py` downloads the external corpus (not distributed, see `tests/corpus.json`). The suite is run with `python -X utf8 tests\run_prototype_tests.py`.

`tests\release_tests.py`, `tests\admin-tests.ps1` and `tests\explorer-manual.ps1` change the state of the current machine or need manual or administrator action: read them before running them.

## Replacing `7z.dll`

DeZippa loads `7z.dll` from its own folder without checking its signature or hash. To use your own build, replace that file (in `%LOCALAPPDATA%\Programs\DeZippa` or in the portable folder) while DeZippa is not running. `scripts\verify-dll-replacement.ps1` demonstrates this with a modified build. Updating DeZippa with the installer restores the bundled DLL.

The release asset `7-Zip-26.07-source.zip` can be built on its own: unzip it and run `scripts\build-7zip.ps1 -Variant dll` from its root.
