# Ciclo 1C — Decoder Isolation: proposta

31/12/2026. **Solo proposta: nulla di quanto segue è implementato. Serve approvazione.**

Requisito deciso: decoder isolati prima della prima release pubblica stabile, con A + DAL, 7-Zip non modificato e Apache-2.0.

## Fattibilità

Fattibile con API Windows documentate, senza framework. Il lavoro vero è in tre punti del core:

| Oggi | Dopo |
|---|---|
| `engine::Extract` riconosce, decodifica e scrive | diviso in *decodifica* (nel worker) e *destinazione* (nel processo principale), stessa libreria `dzcore` |
| l'adapter apre archivio e volumi per percorso | riceve un `VolumeProvider` che gli consegna handle già aperti |
| `EntrySink` chiamato direttamente | `EntrySink` remoto: stessi metodi, serializzati sul canale |

Nessun codice duplicato, nessuna modifica a 7-Zip.

```
DeZippa (principale)                      DeZippaWorker.exe (isolato)
  apre archivio e volumi, sola lettura      carica 7z.dll
  duplica gli handle nel worker       --->  riconosce, decodifica, Pipe per i TAR
  convalida ogni messaggio            <---  Entry / Data / End / NeedVolume / NeedPassword
  Destination: limiti, MOTW, rollback
```

## Modello di sicurezza

Ipotesi: un archivio ostile ottiene l'esecuzione di codice nel worker.

| Meccanismo | Ruolo | È un confine di sicurezza? |
|---|---|---|
| AppContainer senza capability | niente rete, niente accesso ai file dell'utente oltre agli handle ricevuti | **sì**, è il confine proposto |
| Restricted token / integrità bassa | limita soprattutto le scritture; non impedisce letture né rete | solo parziale: scartato come unica difesa |
| Job Object | memoria, CPU, un solo processo, chiusura con il padre, restrizioni UI | **no**: limita le risorse |
| Mitigazioni di processo | niente processi figli, restrizioni sul caricamento di immagini; divieto di codice dinamico da verificare con 7-Zip | riduce lo sfruttamento |

Con il worker compromesso l'attaccante può ancora leggere l'archivio che ha già e inviare al padre voci e byte arbitrari: è comunque contenuto suo, e passa da `Destination`. Non deve poter scrivere, leggere altri file, usare la rete o avviare processi.

Il padre **non si fida** del worker:

- messaggi con lunghezza massima (dati a blocchi di 1 MiB), tipo noto e ordine imposto da una macchina a stati; il resto chiude il worker e annulla;
- limiti di byte, voci, rapporto e disco restano nel padre; la dimensione dell'input la calcola il padre dagli handle che apre, non la dichiara il worker;
- nomi dei volumi: solo nomi semplici della stessa cartella, come oggi.

**Canale.** Proposta: **pipe anonime** con ereditarietà esplicita degli handle, invece di Named Pipes: nessun nome da indovinare o occupare e nessuna ACL da concedere all'AppContainer. Se il prototipo mostrasse problemi, Named Pipe con nome casuale, una sola istanza e ACL limitata.

**Password.** La chiede il padre e la invia sul canale; buffer azzerati; mai in riga di comando, ambiente o log.

**Annullamento e arresti.** Annullare termina il Job. Se il worker muore, il canale si chiude: esito dedicato e rollback. Se muore il padre, il Job chiude il worker e al riavvio agisce il registro dei residui.

**Memoria.** Oggi per 7z il limite è applicato dal Job Object, non da una richiesta del decoder (visto con la build ASan): il Job del worker è quindi necessario.

## Impatto sulle prestazioni (stime, da misurare)

- Una copia in più dei dati attraverso la pipe. Ipotesi: trascurabile rispetto a decompressione e scrittura; possibile effetto sui metodi "store".
- Avvio del worker e dell'AppContainer: qualche decina di millisecondi per estrazione. Nessun servizio residente, nessun pool.
- Molti file piccoli: il costo dominante resta la creazione dei file.

Riferimenti attuali, senza isolamento (Ryzen 5 7533HS): 4,5 GiB ZIP in 57 s, TAR.GZ in 28 s, 20.000 file piccoli in 62 s. Se le misure superano le soglie, si passa a memoria condivisa per i dati, mantenendo la pipe per il controllo.

## Criteri di accettazione

1. `7z.dll` non è caricata nel processo principale.
2. Nel worker falliscono, con prova automatica: lettura di un file non consegnato, scrittura su disco utente e nella cartella dell'archivio, connessione di rete, avvio di un processo.
3. Messaggi malformati, fuori ordine o troppo grandi: estrazione annullata, nessun residuo; fuzzing del lettore del protocollo.
4. Terminazione forzata del worker e del padre in vari momenti: nessun risultato parziale pubblicato.
5. Suite e corpus attuali superati, compresi cifrati, multivolume, TAR in streaming ed estrazioni concorrenti.
6. Tempo entro +15% sui casi grandi ed entro +150 ms sugli archivi piccoli, rispetto ai riferimenti misurati sulla stessa macchina.
7. Nessun privilegio amministrativo, nessun processo dopo la fine dell'operazione.

## Piano

1. Prototipo di fattibilità: AppContainer + handle ereditati + `7z.dll` nel worker, un ZIP. **Se fallisce, ci si ferma e si ridiscute.**
2. Divisione di `engine` e `VolumeProvider`.
3. Protocollo, limiti, password, annullamento.
4. Prove di isolamento, fuzzing, misure.

## Da verificare nel prototipo

- L'AppContainer deve poter leggere l'eseguibile e la DLL: in `Program Files` i permessi predefiniti dovrebbero bastare; per la cartella di build o una versione portabile potrebbe servire un'ACL.
- Creazione del profilo AppContainer per utente, e sua rimozione in disinstallazione.
- Comportamento con archivi su rete o dispositivi rimovibili tramite handle ereditati.
