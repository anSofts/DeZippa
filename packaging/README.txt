DeZippa 0.1.0-pre1 - by anSofts
Experimental pre-release - not production-ready

Double-click. Done. DeZippa extracts an archive next to the archive itself, without a main window.
Keep a copy of important data: this version has not been fully tested.

REQUIREMENTS
  Windows 11 x64. Windows 10 (1809 or later) has NOT been tested.

SIGNATURE
  The executables are NOT signed by a recognised publisher (at most with a self-signed test
  certificate): Windows shows an unknown publisher and SmartScreen may warn before running them.
  Check the SHA-256 of your download against SHA256SUMS.txt.

INSTALL (current user only, no administrator)
  Run DeZippa-0.1.0-pre1-x64-setup.exe. Files go to %LOCALAPPDATA%\Programs\DeZippa.
  The installer assigns every supported archive type to DeZippa. Windows only lets you confirm some of
  them: types for which you had already chosen an app, and often .tar .bz2 .tbz2 .xz .txz .zst .tzst.
  The installer lists them and offers to open Settings, where you can assign them to DeZippa.
  Uninstalling restores the previous assignments.
  Running a newer setup updates the installation.

UNINSTALL
  Settings > Apps > Installed apps > DeZippa. This removes the program, its file associations and its
  isolated decoder profile. If an interrupted extraction is still waiting to be cleaned up, its record
  in %LOCALAPPDATA%\Dezippa is kept.

PORTABLE PACKAGE
  Unzip into a folder only you can write to and drag an archive onto DeZippa.exe.
  Optional: "DeZippa.exe --register" adds it to "Open with"; "DeZippa.exe --unregister" removes it.
  The first extraction creates a per-user Windows AppContainer profile, which stays on the system;
  --unregister does not remove it.

FORMATS
  ZIP, 7z, TAR, TAR.GZ, TAR.BZ2, TAR.XZ, TAR.ZST, RAR 4/5, multi-volume archives, with password.

PRIVACY
  No telemetry, no network access. Passwords are never written to disk.

KNOWN LIMITS
  Not tested: Windows 10, FAT32/exFAT/ReFS volumes, network shares, removable drives, full disk,
  screen scaling above 100%, screen readers.

LICENSE
  DeZippa: Apache License 2.0. 7z.dll: 7-Zip, GNU LGPL with unRAR restriction. See NOTICE.txt.
  7z.dll can be replaced with your own build; its source is published alongside the binaries.
