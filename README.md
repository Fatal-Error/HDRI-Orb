<div align="center">

<img src="docs/images/icon.png" width="128" alt="">

# HDRI Orb

**See your HDRIs in Windows Explorer as chrome-ball thumbnails, and double-click to spin them.**

English · [Italiano](README.it.md)

<img src="docs/images/spin.gif" width="480" alt="An HDRI panorama spinning on a chrome ball in the HDRI Orb viewer">

</div>

Windows shows the same generic icon for every `.hdr` and `.exr` file, so picking an environment map means opening them one by one or guessing from the file name. HDRI Orb adds two things:

- **Thumbnails in Explorer.** Each panorama appears reflected on a chrome ball, the way 3D artists are used to judging light.
- **A viewer.** Double-click a file and the ball opens in a window: drag it to turn it, scroll to zoom in.

It is a small native program with no background process, no account and no network access.

![A folder of HDRIs in Windows Explorer, each shown as a chrome ball](docs/images/explorer.png)

## Install

1. Download `HDRI-Orb-<version>-setup.exe` from the [latest release](../../releases/latest).
2. Run it. It installs for your user only and does not ask for administrator rights.
3. Open a folder of HDRIs in Explorer, using medium icons or larger.

**Requirements:** 64-bit Windows 10 (version 1809 or later) or Windows 11 on an Intel or AMD processor, with a Direct3D 11 graphics card for the viewer. Windows on ARM is not supported.

> **"Windows protected your PC"?** The installer is not code-signed, so SmartScreen may show this message. Choose **More info → Run anyway**. You can compare the file's SHA-256 with the one on the release page, or [build it yourself](#build-from-source).

> **"How do you want to open this file?"** Windows may ask this once for `.hdr` and once for `.exr`. Choose **HDRI Orb**, then **Always**.

## Thumbnails

- 2:1 images are treated as equirectangular panoramas and drawn on a chrome ball with a transparent background.
- Any other image, such as a render saved as `.exr`, gets a normal flat thumbnail, with transparency if it has any.
- Exposure is automatic, but night scenes stay darker than daylight ones.
- Files are never modified, and nothing is written next to them. Windows keeps the thumbnails in its own cache.
- A damaged or unsupported file simply keeps its normal icon.

## Viewer

| Mirror ball | Globe | Zoomed in |
|:---:|:---:|:---:|
| ![Mirror ball view](docs/images/mirror.png) | ![Globe view](docs/images/globe.png) | ![Zoomed-in view](docs/images/zoom.png) |
| The whole environment at once, as a chrome ball reflects it. Like any mirror, it swaps left and right. | The panorama wrapped around the ball. You see half of it at a time, and text reads the right way round. | Panoramas are loaded at up to 8192 × 4096 when the graphics card has 6 GB of memory or more, otherwise at up to 4096 × 2048. |

### Controls

| Input | Action |
|---|---|
| Drag | Turn the ball. Let go while moving and it keeps spinning, then slows down. |
| Mouse wheel | Zoom |
| Double-click | Reset the view and the exposure |
| <kbd>Space</kbd> | Switch between mirror ball and globe |
| <kbd>+</kbd> / <kbd>−</kbd> | Brighter / darker, half a stop at a time |
| <kbd>←</kbd> / <kbd>→</kbd> | Previous / next `.hdr` or `.exr` file in the folder |
| <kbd>F11</kbd> | Full screen |
| <kbd>Ctrl</kbd>+<kbd>O</kbd>, or drop a file on the window | Open another file |
| Right-click | Menu with all the commands, plus **Open with another app** |
| <kbd>Esc</kbd> | Leave full screen, or close the window |

Images that are not panoramas open flat: drag to pan, scroll to zoom in on the point under the cursor.

The interface is in Italian on Italian systems and in English everywhere else.

## Supported files

| Format | Details |
|---|---|
| Radiance `.hdr` | RGBE and XYZE; run-length encoded (new and old style) or uncompressed |
| OpenEXR `.exr` | Read with the official OpenEXR library: scanline and tiled files, half and float. In multi-layer files without a main RGB image, the first colour layer is shown. |

`.exr` files larger than 2 GB are skipped, as are images over 65,536 pixels on a side.

## Uninstall

**Settings → Apps → Installed apps → HDRI Orb → Uninstall.**

This removes the program and its registry entries. If another program was set for these files in your user settings when you installed HDRI Orb, that setting is restored. Windows may ask you again which app should open `.hdr` and `.exr` files.

## Troubleshooting

**I still see the old icons.** Press <kbd>F5</kbd>. Then check that the folder uses medium icons or larger, and that *Always show icons, never thumbnails* is off in Folder Options → View. If only some files are wrong, clear the thumbnail cache with Disk Cleanup → Thumbnails.

**I want another program to open these files.** Right-click a file → *Open with* → *Choose another app*, pick it, then choose *Always*. The ball thumbnails keep working.

## Build from source

You need Visual Studio 2019 or later (the free Build Tools are enough) with the C++ workload, and Git. For the installer you also need [Inno Setup 6](https://jrsoftware.org/isinfo.php) (`winget install JRSoftware.InnoSetup`).

```powershell
powershell -ExecutionPolicy Bypass -File .\build.ps1
```

The first build downloads and compiles OpenEXR. The programs end up in `build\bin` and the installer in `dist`.

| Path | Contents |
|---|---|
| `src/HdrLoad.h` | `.hdr`/`.exr` decoding and automatic exposure, shared by both programs |
| `src/HdriOrbShell.cpp` | Thumbnail provider for Explorer (`IThumbnailProvider`) |
| `src/HdriOrb.cpp`, `src/Viewer.hlsl` | Direct3D 11 viewer |
| `installer/HdriOrb.iss` | Installer |

Windows runs the thumbnail provider in a separate process, so a problem with a file cannot take Explorer down.

## License

HDRI Orb is released under the [MIT License](LICENSE), © 2026 Adriano Cori.

It includes [OpenEXR](https://openexr.com) and [Imath](https://github.com/AcademySoftwareFoundation/Imath) (BSD 3-Clause) and [libdeflate](https://github.com/ebiggers/libdeflate) (MIT). Their licenses are installed with the program.

The panoramas in the screenshots are from [Poly Haven](https://polyhaven.com/hdris) (CC0) and are not included.
