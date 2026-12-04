cmake_minimum_required(VERSION 3.25)
# The QuickLook app extensions need macOS 12. The deployment target is set before project() to
# apply to every target.
if(APPLE AND NOT CMAKE_OSX_DEPLOYMENT_TARGET)
  set(CMAKE_OSX_DEPLOYMENT_TARGET
      "12.0"
      CACHE STRING "Minimum macOS version.")
endif()
project(
  quickpvr
  VERSION 0.0.1
  DESCRIPTION "QuickLook previews and a converter for PowerVR and Sega Dreamcast PVR textures."
  HOMEPAGE_URL "https://github.com/Tatsh/quickpvr"
  LANGUAGES C CXX)

option(BUILD_DOCS "Build documentation alongside the sources." OFF)
option(BUILD_DOCS_ONLY "Build documentation and nothing else." OFF)
option(INSTALL_DOCS "Install documentation." OFF)

set(_quickpvr_macos_default OFF)
set(_quickpvr_freedesktop_default OFF)
set(_quickpvr_windows_default OFF)
if(APPLE)
  set(_quickpvr_macos_default ON)
elseif(WIN32)
  set(_quickpvr_windows_default ON)
else()
  set(_quickpvr_freedesktop_default ON)
endif()
option(QUICKPVR_BUILD_WINDOWS_SHELL
       "Build the Explorer thumbnail provider and preview handler (Windows only)."
       ${_quickpvr_windows_default})
option(QUICKPVR_BUILD_CLI "Build the pvr2png converter." ON)
option(QUICKPVR_BUILD_QT_PLUGIN "Build the Qt image format plugin (Gwenview and other Qt apps)."
       ${_quickpvr_freedesktop_default})
option(QUICKPVR_BUILD_KDE_THUMBNAILER "Build the KIO thumbnailer (Dolphin)."
       ${_quickpvr_freedesktop_default})
option(QUICKPVR_BUILD_KDE_METADATA "Build the KFileMetaData extractor (Dolphin Details tab)."
       ${_quickpvr_freedesktop_default})
option(QUICKPVR_BUILD_QUICKLOOK "Build QuickPVR.app with its QuickLook extensions (macOS only)."
       ${_quickpvr_macos_default})
option(QUICKPVR_BUILD_QLGENERATOR
       "Build the legacy QuickPVR.qlgenerator for macOS 14 and earlier (macOS only)."
       ${_quickpvr_macos_default})
option(QUICKPVR_BUILD_MDIMPORTER "Build the Spotlight importer QuickPVR.mdimporter (macOS only)."
       ${_quickpvr_macos_default})
set(QUICKPVR_CODESIGN_IDENTITY
    "-"
    CACHE STRING "Identity to sign the macOS bundles with (- signs ad hoc).")

set(CMAKE_CXX_STANDARD 23)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

if(BUILD_DOCS OR BUILD_DOCS_ONLY)
  set(DOXYGEN_GENERATE_HTML YES)
  set(DOXYGEN_HTML_OUTPUT "${CMAKE_BINARY_DIR}/html")
  set(DOXYGEN_JAVADOC_AUTOBRIEF YES)
  set(DOXYGEN_MARKDOWN_ID_STYLE GITHUB)
  set(DOXYGEN_USE_MDFILE_AS_MAINPAGE "${CMAKE_SOURCE_DIR}/README.md")
  set(DOXYGEN_GENERATE_TAGFILE "${CMAKE_BINARY_DIR}/html/${CMAKE_PROJECT_NAME}.tags")
  # The C and C++ libraries link to cppreference.com, the Win32 and Windows Shell APIs to
  # learn.microsoft.com, the Apple frameworks to developer.apple.com, KIO and KFileMetaData to
  # api.kde.org, and Qt to doc.qt.io. The tag files are checked in under docs/.
  set(DOXYGEN_TAGFILES
      "${CMAKE_SOURCE_DIR}/docs/apple.tags=https://developer.apple.com/documentation/"
      "${CMAKE_SOURCE_DIR}/docs/kde-headers.tags=https://api.kde.org/"
      "${CMAKE_SOURCE_DIR}/docs/kfilemetadata.tags=https://api.kde.org/"
      "${CMAKE_SOURCE_DIR}/docs/kiogui.tags=https://api.kde.org/"
      "${CMAKE_SOURCE_DIR}/docs/qtcore.tags=https://doc.qt.io/qt-6/"
      "${CMAKE_SOURCE_DIR}/docs/qtgui.tags=https://doc.qt.io/qt-6/"
      "${CMAKE_SOURCE_DIR}/docs/qt-extras.tags=https://doc.qt.io/qt-6/"
      "${CMAKE_SOURCE_DIR}/docs/cppreference.tags=https://en.cppreference.com/w/"
      "${CMAKE_SOURCE_DIR}/docs/cppreference-c.tags=https://en.cppreference.com/w/"
      "${CMAKE_SOURCE_DIR}/docs/cppreference-cpp23.tags=https://en.cppreference.com/w/"
      "${CMAKE_SOURCE_DIR}/docs/win32.tags=https://learn.microsoft.com/en-us/windows/win32/api/"
      "${CMAKE_SOURCE_DIR}/docs/windows-shell.tags=https://learn.microsoft.com/en-us/windows/win32/api/"
  )
  set(DOXYGEN_ENABLE_PREPROCESSING YES)
  set(DOXYGEN_MACRO_EXPANSION YES)
  set(DOXYGEN_EXPAND_ONLY_PREDEF YES)
  set(DOXYGEN_PREDEFINED
      "IFACEMETHODIMP=HRESULT"
      "IFACEMETHODIMP_(x)=x"
      "CALLBACK="
      "NS_ASSUME_NONNULL_BEGIN="
      "NS_ASSUME_NONNULL_END="
      "CF_RETURNS_RETAINED="
      "_Nullable="
      "NS_ENUM(type,name)=enum name : type")
  set(DOXYGEN_EXCLUDE_PATTERNS "*/node_modules/*" "*/build*/*" "*/pvrtc.h")
  # Headers sit beside their implementations under src, and only headers are documented.
  set(DOXYGEN_FILE_PATTERNS "*.h")
  find_package(Doxygen REQUIRED)
  doxygen_add_docs(docs README.md src ALL)
  add_custom_command(
    TARGET docs
    POST_BUILD
    COMMAND "${CMAKE_COMMAND}" "-DHTML_DIR=${DOXYGEN_HTML_OUTPUT}" -P
            "${CMAKE_SOURCE_DIR}/cmake/FixInheritedSectionIds.cmake")
  if(INSTALL_DOCS)
    include(GNUInstallDirs)
    install(
      DIRECTORY "${CMAKE_BINARY_DIR}/html"
      DESTINATION "${CMAKE_INSTALL_DATAROOTDIR}/doc/${CMAKE_PROJECT_NAME}-${CMAKE_PROJECT_VERSION}")
  endif()
endif()

if(NOT BUILD_DOCS_ONLY)
  include(CTest)
  include(GNUInstallDirs)
  if(WIN32)
    enable_language(RC)
    include(cmake/VersionResource.cmake)
  endif()
  # fmt comes from vcpkg or the system when available, otherwise from the pinned release below.
  # Every target uses the header-only library, so no shared library is added to the bundles.
  include(FetchContent)
  set(FMT_INSTALL OFF)
  # The C++ module of fmt is not used, and GCC 15.2 fails to compile it.
  set(FMT_MODULE OFF)
  FetchContent_Declare(
    fmt
    URL https://github.com/fmtlib/fmt/archive/refs/tags/12.2.1.tar.gz
    URL_HASH SHA256=449374d74f31b67796dece454d59b93e6f1538efcce0e9ac78000c98142c139e
    SYSTEM
    FIND_PACKAGE_ARGS CONFIG)
  FetchContent_MakeAvailable(fmt)
  # A downloaded fmt builds only what the project links, which for the header-only library is
  # nothing.
  if(fmt_SOURCE_DIR)
    set_property(DIRECTORY "${fmt_SOURCE_DIR}" PROPERTY EXCLUDE_FROM_ALL ON)
  endif()
  add_subdirectory(src)
  if(BUILD_TESTING)
    add_subdirectory(tests)
  endif()
endif()
