# DeZippa — Brand Pack 0.1

Identità visiva preliminare per anSofts, 31 dicembre 2026.

## Identità

- Nome: **DeZippa** (maiuscole D e Z).
- Payoff proposto: **Double-click. Done.**
- Verde lime: `#B6F43C`.
- Antracite: `#17191B`.
- Bianco: `#FFFFFF`.
- Bordo chiaro per tema scuro: riferimento `#E8EDF2`.
- Logo: monogramma DZ, con Z nello spazio negativo della D.

## Contenuto

`brand/`: marchio vettoriale autonomo (lime, antracite, bianco), versioni PNG trasparenti, lockup orizzontale e verticale per fondo chiaro/scuro (SVG con testo convertito in tracciati, PNG trasparente), riferimento originale selezionato. Il vettoriale è una ricostruzione geometrica del concept approvato; la tipografia è ricostruita in Poppins Bold, non una riproduzione pixel-esatta dell'originale generato. La cartella-archivio rimane un asset raster.

`icons/application/`: icona dell'eseguibile, SVG master, PNG 1024 px e ICO.

`icons/archives/`: icone per archivi associati; PNG trasparenti 1254 px e ICO. Variante normale e variante Dark con bordo chiaro.

Tutti i file ICO contengono le risoluzioni 16, 24, 32, 48, 64, 128 e 256 pixel. Il PNG master originale della cartella è preservato.

## Integrazione suggerita

- Risorsa icona dell'eseguibile: `icons/application/DeZippa-App.ico`.
- Icona file associati: `icons/archives/DeZippa-Archive.ico`.
- Alternativa per fondo scuro: `icons/archives/DeZippa-Archive-Dark.ico`.
- Registrare l'icona associata attraverso `DefaultIcon` del ProgID di DeZippa; non alterare forzatamente le preferenze dell'utente.
- Non assumere che Windows selezioni automaticamente il file ICO in base al tema: serve una strategia esplicita, da verificare. Evitare processi residenti dedicati unicamente alle icone. Una variante universale è una possibile alternativa.

## Verifiche e limiti

I PNG e gli SVG sono stati renderizzati/verificati; i tre ICO sono stati aperti e la presenza delle sette risoluzioni è stata controllata. L'aspetto effettivo in Esplora file, le associazioni e le necessità di adattamento a 16 px restano da testare su Windows. La distintività del simbolo e la conformità di eventuali usi pubblici del marchio non sono state ancora verificate. Gli asset sono concept destinati alla revisione, non una certificazione di marchio.
