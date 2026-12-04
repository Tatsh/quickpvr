# QuickPVR

<!-- WISWA-GENERATED-README:START -->

[![C++](https://img.shields.io/badge/C++-00599C?logo=c%2B%2B)](https://isocpp.org)
[![GitHub tag (with filter)](https://img.shields.io/github/v/tag/Tatsh/quickpvr)](https://github.com/Tatsh/quickpvr/tags)
[![License](https://img.shields.io/github/license/Tatsh/quickpvr)](https://github.com/Tatsh/quickpvr/blob/master/LICENSE.txt)
[![GitHub commits since latest release (by SemVer including pre-releases)](https://img.shields.io/github/commits-since/Tatsh/quickpvr/v0.0.1/master)](https://github.com/Tatsh/quickpvr/compare/v0.0.1...master)
[![Dependabot](https://img.shields.io/badge/Dependabot-enabled-blue?logo=dependabot)](https://github.com/dependabot)
[![Stargazers](https://img.shields.io/github/stars/Tatsh/quickpvr?logo=github&style=flat)](https://github.com/Tatsh/quickpvr/stargazers)
[![pre-commit.ci status](https://results.pre-commit.ci/badge/github/Tatsh/quickpvr/master.svg)](https://results.pre-commit.ci/latest/github/Tatsh/quickpvr/master)
[![CMake](https://img.shields.io/badge/CMake-6E6E6E?logo=cmake)](https://cmake.org/)
[![Prettier](https://img.shields.io/badge/Prettier-black?logo=prettier)](https://prettier.io/)

[![@Tatsh](https://img.shields.io/badge/dynamic/json?url=https%3A%2F%2Fpublic.api.bsky.app%2Fxrpc%2Fapp.bsky.actor.getProfile%2F%3Factor=did%3Aplc%3Auq42idtvuccnmtl57nsucz72&query=%24.followersCount&label=Follow+%40Tatsh&logo=bluesky&style=social)](https://bsky.app/profile/Tatsh.bsky.social)
[![Buy Me A Coffee](https://img.shields.io/badge/Buy%20Me%20a%20Coffee-Tatsh-black?logo=buymeacoffee)](https://buymeacoffee.com/Tatsh)
[![Libera.Chat](https://img.shields.io/badge/Libera.Chat-Tatsh-black?logo=liberadotchat)](irc://irc.libera.chat/Tatsh)
[![Mastodon Follow](https://img.shields.io/mastodon/follow/109370961877277568?domain=hostux.social&style=social)](https://hostux.social/@Tatsh)
[![Patreon](https://img.shields.io/badge/Patreon-Tatsh2-F96854?logo=patreon)](https://www.patreon.com/Tatsh2)

<!-- WISWA-GENERATED-README:STOP -->

Finder previews and thumbnails, a viewer, and a command-line converter for PowerVR and Sega
Dreamcast PVR textures on macOS, Dolphin thumbnails and Gwenview support on Linux, and Explorer
thumbnails and previews on Windows.

QuickPVR began as [Limbic Software's QuickLook plugin](https://github.com/Volcore/quickpvr) for
iPhone-era PVR files. This fork adds a bounds-checked decoder for many more formats, including the
Dreamcast textures and texture packs documented by [Dade](https://github.com/Tatsh/dade), modern
QuickLook extensions, `pvr2png`, and KDE integration.

## Contents

- **QuickPVR.app** includes:
  - QuickLook preview and thumbnail app extensions for macOS 12 and later, including macOS 15 and
    later, where legacy generators are no longer loaded.
  - The legacy QuickPVR.qlgenerator in `Contents/Library/QuickLook`, used by macOS 14 and earlier.
  - A viewer. Open a `.pvr` file in the app to see it with its format details.
- **pvr2png** converts textures to PNG files on every platform. See `man pvr2png`.
- **A Qt image format plugin** (`pvr`) lets Gwenview and other Qt applications open the textures.
- **A KIO thumbnailer** shows the textures as thumbnails in Dolphin and other KDE file views.
- **The `image/x-pvr` MIME type** identifies the files on freedesktop desktops.
- **QuickPVRShell.dll**, an Explorer thumbnail provider and preview handler for Windows.
- **libpvr** is the static C++23 library behind all of them.

A texture pack is shown as a contact sheet of all its textures. Small textures are enlarged
without smoothing so their texels remain sharp.

## Supported formats

| Container                                       | Formats                                                                                                                                                                                                                                                                                                 |
| ----------------------------------------------- | ------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------------- |
| PowerVR legacy (v1 and v2, `PVR!`)              | 4444, 1555, 5551, 565, 555, 888, 8888, 8332, BGRA8888, RGB332, I8, AI88, A8, AL44, PVRTC 2 and 4 bpp, DXT1 to DXT5, and ETC1. Other uncompressed types use the header masks.                                                                                                                            |
| PowerVR v3 (`PVR\x03`)                          | Any uncompressed channel layout (integer, normalised, signed, half float, and float), PVRTC and PVRTC-II 2 and 4 bpp, BC1 to BC7, ETC1, ETC2 (RGB, RGBA, and punch-through alpha), EAC R11 and RG11 (unsigned and signed), ASTC (LDR and HDR, every 2D block size), UYVY, YUY2, RGBG8888, and GRGB8888. |
| Apple `texturetool` PVRTC without a header      | Square power-of-two textures at 2 and 4 bpp.                                                                                                                                                                                                                                                            |
| Sega Dreamcast `PVRT`, optionally after `GBIX`  | ARGB1555, RGB565, ARGB4444, RGB555, YUV422, and bump maps in twiddled, twiddled rectangle, rectangle, stride, VQ, and small VQ layouts, with or without mipmaps.                                                                                                                                        |
| Sega Dreamcast palettised `PVRT`                | 4 and 8 bpp indices with a `.pvp` palette.                                                                                                                                                                                                                                                              |
| Dreamcast texture packs (for example `*_T.PVR`) | A table of `(offset, size)` pairs pointing at `PVRT` chunks, including the overstated last entry of _Incoming_ packs.                                                                                                                                                                                   |

Twiddled PVR v2 data, the PVR v2 vertical-flip flag, PVR v3 orientation metadata, and premultiplied
alpha are honoured. BC6H and HDR ASTC values are clamped to [0, 1], and illegal ASTC blocks are
shown in magenta. EAC RG11 and BC5 textures are shown as normal maps, with blue reconstructed from
red and green. PVRTC-II has no public specification, and its decoder follows the PVRTC chapter of
the Khronos Data Format Specification. 3D ASTC textures are not decoded.

A palettised Dreamcast texture needs its palette (`.pvp`) for colour. `pvr2png` and the legacy
generator use a `.pvp` with the same name automatically. The sandboxed extensions can read only the
texture and show palette indices as greys.

Some PVR v2 files written for OpenGL, including the Limbic samples in `pvrsamples/pvr2`, are stored
bottom-up without the vertical-flip flag and appear upside down. The header does not
distinguish them from files stored top-down.

## Building

Building requires CMake 3.25 or later and a C++23 compiler with `std::expected` (Clang 17, GCC 13, or
later), and fmt. `pvr2png` also needs spdlog, argparse, and stb. Each library is downloaded when it
is not installed.
The macOS parts need the macOS 12 SDK or later. The Qt plugin needs Qt 6. The thumbnailer needs
KDE Frameworks 6 (KIO and KCoreAddons) and Extra CMake Modules, and the metadata extractor needs
KFileMetaData from KDE Frameworks 6.

```shell
cmake -S . -B build -G Ninja -DCMAKE_BUILD_TYPE=Release
cmake --build build
ctest --test-dir build
cmake --install build --prefix /usr/local
```

| Option                            | Default                 | Description                                                         |
| --------------------------------- | ----------------------- | ------------------------------------------------------------------- |
| `QUICKPVR_BUILD_CLI`              | `ON`                    | Build `pvr2png`.                                                    |
| `QUICKPVR_BUILD_QUICKLOOK`        | `ON` on macOS           | Build QuickPVR.app with the QuickLook extensions.                   |
| `QUICKPVR_BUILD_QLGENERATOR`      | `ON` on macOS           | Build the legacy generator, embedded in the app.                    |
| `QUICKPVR_CODESIGN_IDENTITY`      | `-`                     | Signing identity for the bundles (`-` is ad hoc).                   |
| `QUICKPVR_INSTALL_APPDIR`         | `<prefix>/Applications` | Where QuickPVR.app is installed.                                    |
| `QUICKPVR_BUILD_QT_PLUGIN`        | `ON` on Linux and BSD   | Build the Qt image format plugin.                                   |
| `QUICKPVR_BUILD_KDE_THUMBNAILER`  | `ON` on Linux and BSD   | Build the KIO thumbnailer for Dolphin.                              |
| `QUICKPVR_BUILD_KDE_METADATA`     | `ON` on Linux and BSD   | Build the metadata extractor for the Details tab of Dolphin.        |
| `QUICKPVR_INSTALL_GWENVIEW_ENTRY` | `ON` on Linux and BSD   | Install a hidden desktop entry that opens `.pvr` files in Gwenview. |
| `QUICKPVR_BUILD_WINDOWS_SHELL`    | `ON` on Windows         | Build the Explorer thumbnail and preview DLL.                       |
| `BUILD_DOCS`                      | `OFF`                   | Build the API documentation with Doxygen.                           |

On Linux and BSD, set the prefix of Qt, normally `/usr`, either at configure time with
`-DCMAKE_INSTALL_PREFIX=/usr` or at install time with `cmake --install build --prefix /usr`. The
image format plugin, the thumbnailer, and the metadata extractor go in the plugin directory of Qt
under the prefix (for example `/usr/lib64/qt6/plugins/imageformats`, `kf6/thumbcreator`, and
`kf6/kfilemetadata`), where Qt and KIO load them. After installing, register the `image/x-pvr` type
by running `update-mime-database` on the `mime` directory the files went to (for example
`update-mime-database /usr/share/mime`). Also run `update-desktop-database` on the `applications`
directory (for example `update-desktop-database /usr/share/applications`). Distribution packages
usually run both commands.

On Windows, build with Visual Studio 2022 or MinGW-w64 (GCC 13 or later). To cross-compile with
MinGW-w64, pass `-DCMAKE_TOOLCHAIN_FILE=cmake/toolchains/mingw-w64-x86_64.cmake`.

## Using QuickPVR on Linux

Gwenview opens `.pvr` files, including on a double-click in Dolphin. In Dolphin, enable
PowerVR and Dreamcast textures under Configure Dolphin, Interface, and Previews. For a texture, the
Details tab of the file properties shows the dimensions, the pixel format and bit depth, and the
container. For a pack, it shows the number of textures and the size and format of each.

## Using the QuickLook extensions

Install QuickPVR.app, for example in `/Applications`, and open it once. If previews do not appear,
enable the QuickPVR extensions in System Settings, under General, Login Items & Extensions, and
Quick Look (or under Privacy & Security and Extensions on macOS 13 and 14).

## Using QuickPVR on Windows

The installer offers to install for everyone or only for the current user. Explorer then shows
thumbnails of `.pvr` files and previews them in the preview pane. Installing for everyone needs
administrator rights and also adds the dimensions, bit depth, pixel format, and texture count to
the Details tab of Properties and to the details pane. Windows loads property handlers only when
they are registered for every user. For a silent installation, pass `/S` with `/AllUsers` or
`/CurrentUser`.

To register the DLL by hand, place `QuickPVR.propdesc` next to it and run
`regsvr32 /n /i:machine QuickPVRShell.dll` as an administrator for every user, or
`regsvr32 QuickPVRShell.dll` for the current user. Add `/u` to remove the registration. Restart
Explorer if thumbnails of files already viewed do not change.
