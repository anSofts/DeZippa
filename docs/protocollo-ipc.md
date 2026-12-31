# Protocollo IPC (versione 1)

Tra `dzproto` (padre) e `DeZippaWorker.exe`. Codice: `src/ipc/protocol.*`, lato padre `src/core/serve.cpp`, lato worker `src/worker/main.cpp`.

## Canale

Due pipe anonime, create dal padre per ogni estrazione ed ereditate come stdin e stdout del worker (elenco esplicito di handle: nessun altro). Non hanno nome, quindi nessun altro processo può collegarsi.

Messaggio: `tipo u32`, `lunghezza u32`, dati. Interi little-endian; testo = `u32` numero di caratteri + UTF-16.

Limiti, controllati **prima** di allocare: `Data` 1 MiB; ogni altro messaggio 65.662 byte; testo 32.767 caratteri.

## Messaggi

| Tipo | Verso | Dati |
|---|---|---|
| `Hello` 100 | worker → padre | versione |
| `Job` 1 | padre → worker | versione, formato, diagnostica sì/no, limiti, handle, dimensione, nome del file (senza percorso) |
| `Expect` 101 | worker → padre | byte totali dichiarati dall'archivio |
| `Entry` 102 | worker → padre | tipo, quali campi sono presenti, dimensione, data, percorso interno |
| `Data` 103 | worker → padre | contenuto del file aperto |
| `End` 104 | worker → padre | — |
| `NeedVolume` 105 | worker → padre | nome del volume |
| `VolumeReply` 2 | padre → worker | trovato, handle, dimensione |
| `NeedPassword` 106 | worker → padre | — |
| `PasswordReply` 3 | padre → worker | presente, testo |
| `Line` 107 | worker → padre | riga diagnostica (`--describe`) |
| `Done` 108 | worker → padre | esito |

## Macchina a stati del padre

```
Hello ──► (invia Job) ──► { Expect? Entry [Data*] End }* ──► Done
                           NeedVolume, NeedPassword, Line in qualunque momento prima di Done
```

Violazione = estrazione annullata (`worker-failed`), worker terminato. In particolare:

- `Data` solo dentro una voce di tipo file, mai vuoto; `End` solo a voce aperta; niente voci annidate;
- `Expect` al massimo una volta e prima della prima voce;
- `Done` con esito `ok` solo senza voci aperte; gli esiti che spettano al padre (percorso pericoloso, disco pieno, annullamento) non sono accettati dal worker;
- tipi sconosciuti o riservati al padre, lunghezze errate o dati in eccesso;
- tetti: voci (`maxEntries`), richieste di volume (10.000), richieste di password (`maxEntries` + 16), righe diagnostiche (1.000).

Percorsi, dimensioni, rapporto di espansione e spazio libero sono poi controllati da `Destination`, come prima dell'isolamento.

## Volumi

Il worker chiede un nome. Il padre lo accetta solo se appartiene alla serie dell'archivio aperto (`paths::IsVolumeName`: `.NNN`, `.zip`/`.zNN`, `.partN.rar`, `.rar`/`.rNN`), lo apre in sola lettura nella stessa cartella, rifiuta collegamenti verso altrove, ne legge la dimensione e duplica l'handle nel worker con i soli diritti di lettura. La dimensione usata per il rapporto di espansione è quella vista dal padre.

## Password

Chiesta solo se il decoder ne ha bisogno. Passa sulla pipe, mai su riga di comando, ambiente, registro dei residui o log. I buffer del protocollo vengono azzerati; le copie interne di 7-Zip non sono controllabili.

## Annullamento, timeout, fine

- Annullamento (Ctrl+C nella CLI): un thread di sorveglianza termina il Job; `Destination` annulla.
- Silenzio: se il padre resta bloccato su una pipe oltre 120 s, il worker è terminato.
- CPU: il Job termina il worker oltre 7.200 s di tempo utente.
- Alla fine il padre chiude il canale; il worker esce. Se il padre muore, il Job (`KILL_ON_JOB_CLOSE`) termina il worker.
