# Changelog

## 0.2.0-pre1 — not published

Experimental pre-release — not production-ready.

### Added
- The extracted item is selected in File Explorer after a successful extraction.
- `scripts/release.ps1` and `scripts/verify-release.py`: repeatable, verified packaging.
- GitHub Actions build and test workflow (no publication).
- Tests for installer upgrade, repair and failure cases, UNC paths and the password dialog keyboard order.

### Fixed
- Upgrading an installation whose folder held other files could later bring the previous version back.
- The installer refused to repair an installation whose `DeZippa.exe` had disappeared.
- Read-only installed files were left behind by upgrade and uninstallation, and the latter still reported success.
- `uninstall.exe --uninstall --quiet` returned success even when nothing was removed.
- Two setups could run at the same time.
- A previous version that could not be removed after an upgrade could be restored by a later run.
- A failed or interrupted upgrade could leave the new version number in Installed apps next to the old files.
- The installer could delete or overwrite files outside its folder through junctions; it now never follows them and refuses a linked installation folder.
- The test suite no longer needs WinRAR in headless mode, and the out-of-space case no longer depends on the real disk.

## 0.1.0-pre1 — 2026-12-31

First experimental pre-release.
