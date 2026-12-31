# 0002 — Isolamento dei decoder

31/12/2026. Stato: **requisito deciso**, progettazione da approvare.

L'isolamento dei decoder è necessario per la prima release pubblica stabile: ciclo 1C, dopo l'irrobustimento (1B) e prima dell'interfaccia grafica. Restano invariati A + DAL, 7-Zip e Apache-2.0.

La decisione viene da una revisione tecnica indipendente, che ha riscontrato in Apple Archive Utility 10.15 (build 178) la separazione dei servizi di estrazione in processi isolati. L'evidenza è riportata come ricevuta: non è stata verificata in questo progetto. DeZippa non usa né riproduce codice Apple; l'implementazione sarà originale e basata su funzionalità Windows documentate.

Requisiti: worker nativo separato che è l'unico a caricare `7z.dll`; IPC locale convalidata; archivi passati come handle in sola lettura; scrittura solo tramite il core; nessuna rete, nessun servizio, nessun privilegio amministrativo; password, avanzamento, annullamento, arresti, cifrati, multivolume, streaming e concorrenza conservati.

Proposta: [ciclo 1C](../ciclo1c/PROPOSTA.md).
