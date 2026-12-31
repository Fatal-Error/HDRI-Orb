<div align="center">

<img src="docs/images/icon.png" width="128" alt="">

# HDRI Orb

**I tuoi HDRI in Esplora file come sfere cromate, da girare con un doppio clic.**

[English](README.md) · Italiano

<img src="docs/images/spin.gif" width="480" alt="Un panorama HDRI che ruota su una sfera cromata nel visualizzatore di HDRI Orb">

</div>

Windows mostra la stessa icona generica per tutti i file `.hdr` e `.exr`: per scegliere un ambiente bisogna aprirli uno a uno o andare a intuito dal nome. HDRI Orb aggiunge due cose:

- **Anteprime in Esplora file.** Ogni panorama appare riflesso su una sfera cromata, come chi lavora in 3D è abituato a valutare la luce.
- **Un visualizzatore.** Con un doppio clic la sfera si apre in una finestra: trascinala per girarla, usa la rotella per ingrandire.

È un piccolo programma nativo: niente processi in background, nessun account, nessun accesso alla rete.

![Una cartella di HDRI in Esplora file, ciascuno mostrato come sfera cromata](docs/images/explorer.png)

## Installazione

1. Scarica `HDRI-Orb-<versione>-setup.exe` dall'[ultima release](../../releases/latest).
2. Avvialo. Si installa solo per il tuo utente e non chiede i permessi di amministratore.
3. Apri una cartella di HDRI in Esplora file, con icone medie o più grandi.

**Requisiti:** Windows 10 (versione 1809 o successiva) o Windows 11 a 64 bit su processore Intel o AMD, con scheda grafica Direct3D 11 per il visualizzatore. Windows su ARM non è supportato.

> **«PC protetto da Windows»?** L'installer non ha una firma digitale, quindi SmartScreen può mostrare questo avviso. Scegli **Ulteriori informazioni → Esegui comunque**. Puoi confrontare lo SHA-256 del file con quello nella pagina della release, oppure [compilarlo da te](#compilare-dai-sorgenti).

> **«Come vuoi aprire questo file?»** Windows può chiederlo una volta per `.hdr` e una per `.exr`. Scegli **HDRI Orb** e poi **Sempre**.

## Anteprime

- Le immagini in formato 2:1 sono trattate come panorami equirettangolari e disegnate su una sfera cromata con sfondo trasparente.
- Le altre immagini, per esempio un render salvato in `.exr`, hanno una normale anteprima piatta, con la trasparenza se presente.
- L'esposizione è automatica, ma le scene notturne restano più scure di quelle diurne.
- I file non vengono mai modificati e non viene creato nulla accanto a loro. Windows conserva le anteprime nella propria cache.
- Un file danneggiato o non supportato mantiene semplicemente la sua icona.

## Visualizzatore

| Sfera a specchio | Mappamondo | Ingrandimento |
|:---:|:---:|:---:|
| ![Vista a specchio](docs/images/mirror.png) | ![Vista mappamondo](docs/images/globe.png) | ![Vista ingrandita](docs/images/zoom.png) |
| Tutto l'ambiente in un colpo d'occhio, come lo riflette una sfera cromata. Come in ogni specchio, destra e sinistra sono invertite. | Il panorama avvolto attorno alla sfera. Ne vedi metà alla volta e le scritte si leggono dritte. | I panorami sono caricati fino a 8192 × 4096 se la scheda grafica ha almeno 6 GB di memoria, altrimenti fino a 4096 × 2048. |

### Comandi

| Comando | Azione |
|---|---|
| Trascina | Gira la sfera. Se la rilasci in movimento continua a ruotare e poi rallenta. |
| Rotella | Zoom |
| Doppio clic | Ripristina vista ed esposizione |
| <kbd>Spazio</kbd> | Passa da sfera a specchio a mappamondo e viceversa |
| <kbd>+</kbd> / <kbd>−</kbd> | Più chiaro / più scuro, mezzo stop alla volta |
| <kbd>←</kbd> / <kbd>→</kbd> | File `.hdr` o `.exr` precedente / successivo della cartella |
| <kbd>F11</kbd> | Schermo intero |
| <kbd>Ctrl</kbd>+<kbd>O</kbd>, o trascina un file sulla finestra | Apre un altro file |
| Tasto destro | Menu con tutti i comandi, più **Apri con un altro programma** |
| <kbd>Esc</kbd> | Esce dallo schermo intero o chiude la finestra |

Le immagini che non sono panorami si aprono piatte: trascina per spostarle, usa la rotella per ingrandire il punto sotto il cursore.

L'interfaccia è in italiano sui sistemi in italiano e in inglese su tutti gli altri.

## File supportati

| Formato | Dettagli |
|---|---|
| Radiance `.hdr` | RGBE e XYZE; compressione run-length (nuova e vecchia) o nessuna |
| OpenEXR `.exr` | Letti con la libreria ufficiale OpenEXR: file a righe e a tasselli, half e float. Nei file a più livelli senza un'immagine RGB principale viene mostrato il primo livello a colori. |

I file `.exr` oltre i 2 GB e le immagini con un lato oltre i 65.536 pixel vengono ignorati.

## Disinstallazione

**Impostazioni → App → App installate → HDRI Orb → Disinstalla.**

Vengono rimossi il programma e le sue voci di registro. Se al momento dell'installazione nelle tue impostazioni utente c'era un altro programma per questi file, viene ripristinato. Windows potrebbe chiederti di nuovo con quale app aprire i file `.hdr` e `.exr`.

## Risoluzione dei problemi

**Vedo ancora le vecchie icone.** Premi <kbd>F5</kbd>. Poi controlla che la cartella usi icone medie o più grandi e che in Opzioni cartella → Visualizzazione sia disattivato *Mostra sempre le icone, mai le anteprime*. Se sono sbagliati solo alcuni file, svuota la cache delle anteprime con Pulizia disco → Anteprime.

**Voglio aprire questi file con un altro programma.** Tasto destro su un file → *Apri con* → *Scegli un'altra app*, selezionala e scegli *Sempre*. Le anteprime a sfera continuano a funzionare.

## Compilare dai sorgenti

Servono Visual Studio 2019 o successivo (bastano i Build Tools gratuiti) con il carico di lavoro C++, e Git. Per l'installer serve anche [Inno Setup 6](https://jrsoftware.org/isinfo.php) (`winget install JRSoftware.InnoSetup`).

```powershell
powershell -ExecutionPolicy Bypass -File .\build.ps1
```

La prima compilazione scarica e compila OpenEXR. I programmi finiscono in `build\bin`, l'installer in `dist`.

| Percorso | Contenuto |
|---|---|
| `src/HdrLoad.h` | Lettura di `.hdr`/`.exr` ed esposizione automatica, comuni ai due programmi |
| `src/HdriOrbShell.cpp` | Gestore delle anteprime per Esplora file (`IThumbnailProvider`) |
| `src/HdriOrb.cpp`, `src/Viewer.hlsl` | Visualizzatore Direct3D 11 |
| `installer/HdriOrb.iss` | Installer |

Windows esegue il gestore delle anteprime in un processo separato, quindi un file problematico non può bloccare Esplora file.

## Licenza

HDRI Orb è distribuito con [licenza MIT](LICENSE), © 2026 Adriano Cori.

Include [OpenEXR](https://openexr.com) e [Imath](https://github.com/AcademySoftwareFoundation/Imath) (BSD 3-Clause) e [libdeflate](https://github.com/ebiggers/libdeflate) (MIT). Le loro licenze vengono installate con il programma.

I panorami nelle immagini vengono da [Poly Haven](https://polyhaven.com/it/hdris) (CC0) e non sono inclusi.
