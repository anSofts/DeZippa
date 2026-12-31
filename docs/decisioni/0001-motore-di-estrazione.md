# 0001 — Motore di estrazione e distribuzione

**Stato: deciso il 31/12/2026 — A + DAL.**

## Storia

| Passo | Proposta o decisione | Motivo |
|---|---|---|
| [Fase 1](../fase1/README.md) | `7z.dll` unico motore | unico candidato con formati e cifrature richiesti |
| Revisione | richiesta di un core indipendente e di valutare la distribuzione OSI | |
| [Fase 1.1](../fase1.1/README.md) | **C′**: 7-Zip senza RAR, `dz-rar.dll` separata, TAR proprio, due pacchetti | 7-Zip documenta come escludere il codice unRAR |
| Revisione indipendente | *conditional pass* su C′; `dz-rar.dll` come ipotesi da dimostrare | |
| Prototipo C′ | costruito e provato: **70/70**, RAR5 cifrati compresi | ramo locale `prototipo/dz-rar` |
| **Decisione finale** | **A + DAL**: `7z.dll` completa e non modificata, un solo pacchetto | semplicità; la conformità OSI dell'intero binario non è un requisito |

C′ **non** è stata abbandonata perché non funzionasse: la separazione si compila e passa le prove. È stata abbandonata perché due build, due DLL e due distribuzioni costavano più del beneficio.

## Decisioni

- D1: C++20 e Win32.
- D2: `7z.dll` completa dai sorgenti ufficiali 26.07 non modificati, dietro il DAL.
- D3: codice Apache-2.0, dipendenze con le proprie licenze, un solo pacchetto. LGPL e restrizione unRAR accettate.
- D4: niente symlink né hardlink nell'MVP.
- D5: formati previsti, x64.
- D6: download dei sorgenti, versione fissata e SHA-256.
- Niente libarchive, minizip-ng o altri motori. Parser TAR e ZIP propri dopo l'MVP, salvo necessità dimostrate.

## Parser TAR

Ne era stato scritto uno (presente nel ramo `prototipo/dz-rar`). Su `main` è stato rimosso: il gestore TAR di 7-Zip legge in sequenza (`IArchiveOpenSeq`) e, con un tubo a memoria limitata nel core, copre lo streaming dei TAR compressi. Nessuna necessità tecnica di un parser nostro, per ora.

## Vincolo permanente

Nessun tipo o dettaglio di 7-Zip nel core. Ogni formato deve poter essere assegnato a un decoder diverso, anche proprio di anSofts.
