# Security policy

## Supported versions

DeZippa is an experimental pre-release. Only the latest published pre-release (currently `v0.1.0-pre1`) is considered for fixes. No response time or fix schedule is guaranteed.

## Reporting a vulnerability

**Do not open a public issue, pull request or discussion for a suspected vulnerability.**

- Preferred: GitHub private vulnerability reporting — open the repository's **Security** tab and choose **Report a vulnerability**.
- If that option is not available, write to <developer@ansofts.it> with the subject `DeZippa security`.

Please include the DeZippa version, the Windows version and file system, the steps to reproduce, the impact, and, if possible, a minimal sample archive. Do not send archives containing personal or confidential data.

## What is particularly relevant

- Writing, overwriting or deleting files outside the extraction destination.
- Code execution, or escaping the AppContainer of `DeZippaWorker.exe`.
- Loss of the Mark of the Web on NTFS.
- Disclosure of passwords.
- Installer or file-association flaws that affect other programs or users.

Vulnerabilities in 7-Zip itself should also be reported to the [7-Zip project](https://www.7-zip.org); please tell us as well, so that the bundled `7z.dll` can be updated.

Known residual risks are listed in the [threat model](docs/threat-model.md) (in Italian).
