<!-- markdownlint-configure-file {"MD024": { "siblings_only": true } } -->

# Changelog

All notable changes to this project will be documented in this file.

The format is based on [Keep a Changelog](https://keepachangelog.com/en/1.1.1/), and this project
adheres to [Semantic Versioning](https://semver.org/spec/v2.0.0.html).

## [unreleased]

### Added

- PVR v3 support for ETC1, ETC2 (RGB, RGBA, and punch-through alpha), EAC R11 and RG11 (unsigned
  and signed), BC6H (unsigned and signed), BC7, PVRTC-II at 2 and 4 bpp, and ASTC (LDR and HDR) in
  every 2D block size.
  - BC6H and HDR ASTC values are clamped to [0, 1]. EAC RG11 textures are shown as normal maps,
    like BC5.
  - Illegal ASTC blocks are shown in magenta, the error colour of the format.
  - PVRTC-II has no public specification. Its decoder follows the PVRTC chapter of the Khronos Data
    Format Specification.
- PVR v2 support for ETC1.

### Changed

- Building now requires fmt, which is downloaded when it is not installed. Every component uses
  the header-only library, so no shared library is added at run time. A downloaded spdlog uses the
  same fmt.

### Fixed

- PVR v3 format names for identifiers 26 and later. Identifier 26 is EAC RG11, and 27 to 40 are
  the 2D ASTC block sizes.

## [0.0.1] - 2026-12-03

First release.

### Changes since 6601dfd

#### Added

- Sega Dreamcast `PVRT` textures, with or without `GBIX`: ARGB1555, RGB565, ARGB4444, RGB555,
  YUV422, and bump-map texels in twiddled, twiddled rectangle, rectangle, stride, VQ, and small VQ
  layouts with or without mipmaps, and 4 and 8 bpp palettised textures with `PVPL` palettes.
- Dreamcast texture packs, such as the `*_T.PVR` files of _Incoming_, previewed as a contact sheet.
- PVR v2 support for every documented uncompressed pixel type, header masks for other types, DXT1
  to DXT5, twiddled data, the vertical-flip flag, and version 1 headers.
- PVR v3 support for any uncompressed channel layout, BC1 to BC5, UYVY, YUY2, RGBG8888, GRGB8888,
  orientation metadata, and premultiplied alpha.
- QuickPVR.app, a `.pvr` viewer with Quick Look preview and thumbnail app extensions for macOS 12
  and later.
- The `pvr2png` converter and its manual page. It writes PNG files with stb_image_write.
- A Qt 6 image format plugin, for Gwenview and other Qt applications.
- A hidden desktop entry for Linux and BSD that opens `.pvr` files in Gwenview, installed with the
  Qt plugin (CMake option `QUICKPVR_INSTALL_GWENVIEW_ENTRY`).
- A KIO thumbnailer, for Dolphin.
- A KFileMetaData extractor, for the Details tab of Dolphin: dimensions, pixel format and bit depth,
  container, and the number of textures in a pack.
- The `image/x-pvr` MIME type for freedesktop systems.
- An Explorer thumbnail provider, preview handler, and property handler for Windows. The property
  handler shows the dimensions, bit depth, pixel format, and texture count in the Details tab and
  the details pane, and needs an installation for every user.
- Version information in the Windows executables, DLL, and installer.
- Unit tests, run with `ctest`.
- Release packages: a disk image of QuickPVR.app, an installer package for the legacy generator,
  and a `pvr2png` archive for macOS; NSIS installers and archives for Windows on x86-64 and Arm;
  and `pvr2png` as an AppImage, a Flatpak, and a snap for Linux on x86-64 and aarch64.

#### Changed

- libpvr is rewritten in C++23. It checks every read against the data, reports failures through
  `std::expected`, and rejects oversized textures.
- The legacy generator uses the new decoder and is embedded in QuickPVR.app.
- PVR v2 textures are flipped only when the vertical-flip flag is set (previously always).
- The build uses CMake. The Xcode project is removed.

#### Fixed

- PVRTC decoding no longer fails an assertion in debug builds.

#### Removed

- The Qt 5 viewer (`qtpvr`), replaced by QuickPVR.app and `pvr2png`.

[unreleased]: https://github.com/Tatsh/quickpvr/compare/v0.0.1...HEAD
[0.0.1]: https://github.com/Tatsh/quickpvr/releases/tag/v0.0.1
