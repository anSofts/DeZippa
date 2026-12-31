# Third-party notices

## Which licence applies to what

| Part | Terms |
|---|---|
| DeZippa source code (anSofts) | [Apache License 2.0](LICENSE) |
| 7-Zip: `7z.dll` and the interface headers compiled into `DeZippaWorker.exe` | GNU LGPL 2.1 or later, BSD 2- and 3-clause parts, public-domain files; RAR code under the **unRAR restriction** |
| Icons and logos in `assets/`, also embedded in the executables | property of anSofts, not covered by the Apache License |
| MSVC C runtime (statically linked) and Windows SDK | Microsoft terms |

The unRAR restriction limits how that code may be used. The distribution that includes `7z.dll` therefore should not be described as open source in the sense of the Open Source Definition; the Apache License applies to DeZippa's own code only.

## Required notices

- DeZippa uses 7-Zip 26.07, Copyright (C) Igor Pavlov, <https://www.7-zip.org>, distributed under the GNU LGPL.
- The unRAR sources cannot be used to re-create the RAR compression algorithm, or to develop a RAR (WinRAR) compatible archiver.
- Full texts: [`licenses/7-Zip-License.txt`](licenses/7-Zip-License.txt) (includes the BSD clauses), [`licenses/LGPL-2.1.txt`](licenses/LGPL-2.1.txt), [`licenses/unRAR-License.txt`](licenses/unRAR-License.txt).

## 7-Zip source and build

- Version 26.07, [ip7z/7zip](https://github.com/ip7z/7zip), commit `c1cca6e5e2f62b5db537c5ab7c2d918e6718cc9b`, built without modifications.
- The corresponding source, with the build scripts, is published as `7-Zip-26.07-source.zip` **in the same GitHub release** as the binaries.
- SHA-256 of all 1295 source files: `third_party/7zip.sha256` (the manifest itself: `5028ab2cedc81c89183712bca57e47e4a6d646e22c0a3a4d50cd4724f297385c`). `scripts/fetch-7zip.ps1` stops if any file differs.
- The DLL contains the 285 objects of the official makefile `CPP/7zip/Bundles/Format7zF`.
- Headers compiled into the worker: `C/{7zTypes,7zWindows,Compiler}.h`, `CPP/7zip/{IDecl,IPassword,IProgress,IStream,PropID}.h`, `CPP/7zip/Archive/IArchive.h`, `CPP/Common/{Common0,MyInitGuid,MyTypes,MyUnknown,MyWindows,NewHandler}.h`.
- Unsigned build: 1,667,584 bytes, SHA-256 `e4a4b8bc8574d0d6f1d43daaa29da5a557ed2c7bba28106146103283f9629b7c`. The DLL in the published packages carries an additional self-signed test signature, so its size and hash differ.

## Replacing `7z.dll`

`7z.dll` is a separate file, loaded only by `DeZippaWorker.exe` from the application folder without signature or hash checks: you can replace it with your own build. Nothing in DeZippa's terms forbids modifying it for your own use or reverse engineering to debug such modifications. See [docs/BUILDING.md](https://github.com/anSofts/DeZippa/blob/main/docs/BUILDING.md).

## Not distributed

- External test corpus, downloaded on request: files from libarchive (BSD-2-Clause), Go (BSD-3-Clause) and Apache Commons Compress (Apache-2.0), with origin and SHA-256 in `tests/corpus.json`.
- Development tools: `7zz.exe` (built from the same sources), WinRAR (installed and licensed by the developer) to create test archives, Python, CMake, Ninja, the MSVC AddressSanitizer and libFuzzer runtimes.

## Graphic assets

The assets are preliminary and have not been checked as a trademark (see `assets/branding/guidelines/brand-pack-0.1.md`). Some originals were generated with an AI image tool, as their embedded provenance metadata records. The logo lettering is a vector reconstruction based on the Poppins typeface (SIL Open Font License); no font file is included.

## Updating 7-Zip

1. Check release notes and vulnerabilities at <https://www.7-zip.org/history.txt>.
2. Change `tag` and `commit` in `third_party/7zip.lock.json` and delete `third_party/7zip`.
3. Run `scripts/fetch-7zip.ps1 -WriteManifest` and review the manifest diff.
4. Run `build-7zip.ps1`, `build.ps1` and the full test suite; update this page.

This page is not legal advice.
