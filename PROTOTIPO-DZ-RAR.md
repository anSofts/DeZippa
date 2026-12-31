# Prototipo archiviato: dz-rar.dll (architettura C')

Ramo conservato a titolo di storico: la decisione definitiva e' A + DAL su `main`.

Verificato il 31/12/2026 su Windows 11 x64, MSVC 14.52, 7-Zip 26.07:
- `7z.dll` senza alcun file RAR e `dz-rar.dll` con i soli gestori RAR si compilano;
- suite `tests/run_prototype_tests.py`: 70/70, inclusi RAR5 cifrati, solid e multivolume,
  e il messaggio `component-missing` senza `dz-rar.dll`.

Non verificato: RAR4; audit completo dei simboli della build senza RAR; riproducibilita'.

Riprodurre: `scripts\build-7zip.ps1`, `scripts\build.ps1`, poi la suite con Python 3.14.