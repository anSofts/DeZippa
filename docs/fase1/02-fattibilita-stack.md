# 02 — Fattibilità tecnica e confronto degli stack

Le affermazioni sulle librerie derivano da documentazione e sorgenti pubblici letti il 31/12/2026. **Nessuna è ancora stata provata su file reali.**

## Fattibilità

Il comportamento richiesto (doppio clic, estrazione accanto all'archivio, nessuna finestra, processo che termina) è realizzabile con un normale eseguibile Win32 senza componenti residenti.

Limiti di piattaforma:

1. **Associazioni.** La scelta del predefinito spetta all'utente; l'app può registrarsi e aprire le Impostazioni (`ms-settings:defaultapps`), non impostarsi da sola ([Default Programs](https://learn.microsoft.com/en-us/windows/win32/shell/default-programs)). Lo ZIP è gestito in origine da Esplora file, quindi serve un passaggio manuale dopo l'installazione.
2. **Menu di Windows 11.** La voce nel primo livello richiede `IExplorerCommand` e un'identità di pacchetto, con pacchetto [firmato da un certificato attendibile](https://learn.microsoft.com/en-us/windows/apps/desktop/modernize/grant-identity-to-nonpackaged-apps). Senza firma la voce compare solo in «Mostra altre opzioni».
3. **SmartScreen.** Un eseguibile non firmato mostra un avviso; anche firmato, [la reputazione si accumula nel tempo](https://learn.microsoft.com/en-us/windows/apps/package-and-deploy/smartscreen-reputation).
4. **Percorsi lunghi.** Internamente si useranno percorsi `\\?\`; il manifest dichiarerà `longPathAware`. Altri programmi, Esplora incluso, possono comunque avere difficoltà con i file estratti.

## Motori di decompressione

| Criterio | 7-Zip (`7z.dll`) | libarchive | LZMA SDK | minizip-ng + UnRAR + altri |
|---|---|---|---|---|
| Formati richiesti | tutti, secondo [7-zip.org](https://www.7-zip.org/) e [history](https://www.7-zip.org/history.txt) | quasi tutti | solo 7z/LZMA | da comporre |
| Decifra 7z | sì | **no** ([sorgente](https://github.com/libarchive/libarchive/blob/master/libarchive/archive_read_support_format_7zip.c)) | non documentato | — |
| Decifra RAR / RAR5 | sì | **no** ([rar](https://github.com/libarchive/libarchive/blob/master/libarchive/archive_read_support_format_rar.c), [rar5](https://github.com/libarchive/libarchive/blob/master/libarchive/archive_read_support_format_rar5.c)) | no | sì (UnRAR) |
| Decifra ZIP | ZipCrypto, AES | sì, secondo il README | no | sì (minizip-ng) |
| ARM64 Windows | ufficiale | compilabile | compilabile | da verificare per ciascuno |
| Licenza | LGPL + unRAR + BSD | BSD | pubblico dominio | mista |
| Ultima versione | 26.07 (29/12/2026) | 3.8.12 | 26.07 | — |
| Interfaccia | tipo COM, poco documentata | C, chiara | C | diverse |

**Scelta: `7z.dll`.** È l'unico candidato che copre formati e cifrature richiesti con un solo backend. Consegna i dati attraverso callback, quindi la scrittura su disco resta interamente nostra.

Contro: le interfacce sono scarne; negli ultimi due anni ci sono state diverse vulnerabilità (link simbolici in 25.00 e 25.01, overflow in 26.01 e 26.02, Mark of the Web in 26.03), quindi va tenuta aggiornata.

libarchive resta una possibile alternativa futura per i formati non cifrati, non inclusa ora.

## Stack applicativo

| Stack | Integrazione Windows | Avvio e dimensioni | Toolchain presente | Note |
|---|---|---|---|---|
| **C++20 + Win32** | diretta | minimi | sì | interfacce 7-Zip native; richiede disciplina sulla memoria |
| Rust + `windows-rs` | buona | minimi | no, da installare | più sicuro, ma servono binding FFI/COM per 7-Zip |
| C# NativeAOT | buona, via interop | pochi MB | SDK sì | interop COM con 7-Zip più onerosa |
| Go | debole per la shell | runtime incluso | no | scartato |

**Scelta: C++20**, con RAII, avvisi al massimo livello, `/guard:cf`, `/CETCOMPAT` (x64), ASLR ad alta entropia, ASan e fuzzing nei test.

Prestazioni, memoria e tempi di avvio non sono stati misurati: la tabella esprime aspettative. Le soglie da verificare sono nel documento 06.
