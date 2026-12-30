# 06 — MVP, roadmap e rischi

## MVP (versione 0.1.0 = cicli 1–3)

ZIP/ZIP64, 7z, RAR/RAR5, TAR e TAR.GZ/BZ2/XZ/ZST, flussi singoli; password; multivolume RAR e 7z; x64; portable; associazione registrabile per utente; CLI.

Fuori dall'MVP: CAB, ISO, LZH, CPIO, LZMA, ARM64, installer, finestra di configurazione, menu di Windows 11, firma.

### Criteri di accettazione

1. Doppio clic su un archivio associato: contenuto accanto all'archivio, nessuna finestra, processo terminato.
2. Regole radice singola / più elementi / file singolo rispettate.
3. Nessun file esistente modificato, neppure ripetendo l'estrazione.
4. SHA-256 dei file estratti uguali agli originali per ogni formato dichiarato.
5. Tutti gli archivi malevoli di prova: nessuna scrittura fuori dalla destinazione.
6. Errore o annullamento: nessun residuo.
7. Password errata e annullamento gestiti senza output parziale.
8. Funziona da utente non amministratore, con percorsi Unicode e oltre 260 caratteri.
9. Obiettivi da misurare: avvio sotto 100 ms; memoria indipendente dalla dimensione dell'archivio (salvo il dizionario richiesto dal formato).

## Roadmap

| Ciclo | Contenuto | Uscita verificabile |
|---|---|---|
| 1 | Build di `7z.dll`, core, destinazione sicura, CLI; ZIP, 7z, RAR, TAR, flussi e TAR compressi | criteri 2–6 da riga di comando |
| 2 | Eseguibile grafico, avanzamento, annullamento, errori, Mark of the Web, associazioni per utente | criteri 1, 6, 8 |
| 3 | Password e multivolume | criterio 7; **rilascio 0.1.0** |
| 4 | CAB, ISO, LZH, CPIO, LZMA; limiti anti-bomb regolabili; fuzzing esteso | matrice aggiornata |
| 5 | Configurazione, installer, disinstallazione pulita, verbo del menu classico | installazione e rimozione verificate |
| 6 | ARM64, menu di Windows 11, firma, pacchetti, SHA-256, inventario dipendenze | 1.0.0 |

I limiti anti-bomb di base e il confinamento sono nel ciclo 1, non rimandati. Ogni ciclo chiude con build, test, changelog e riepilogo.

## Rischi

| Rischio | Impatto | Mitigazione |
|---|---|---|
| Interfacce 7-Zip poco documentate | ritardi nel ciclo 1 | prototipo iniziale, seguendo gli esempi del SDK |
| TAR compressi in streaming | due fasi con file temporaneo | provare subito la catena di flussi |
| Predefinito scelto solo dall'utente | il «doppio clic» richiede un passaggio | guida al primo avvio |
| Firma a pagamento ([Artifact Signing](https://learn.microsoft.com/en-us/windows/apps/package-and-deploy/smartscreen-reputation) da 9,99 $/mese, o certificato OV) | avvisi SmartScreen; niente menu di Windows 11 | decidere prima del ciclo 6 |
| Aggiornamenti di sicurezza di 7-Zip senza canale automatico (niente rete) | utenti su versioni vulnerabili | rilasci tempestivi; valutare winget |
| Nessun hardware ARM64, Windows 10 o filesystem alternativi | compatibilità non verificata | dichiararlo; CI e macchine esterne |
| Nome e sito | la specifica scrive `Dezippa` e `dezippa`, il repository è `DeZippa` | scegliere la grafia ufficiale |
