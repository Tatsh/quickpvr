add_subdirectory(pvr)
if(QUICKPVR_BUILD_CLI)
  add_subdirectory(pvr2png)
endif()
if(APPLE
   AND (QUICKPVR_BUILD_QUICKLOOK
        OR QUICKPVR_BUILD_QLGENERATOR
        OR QUICKPVR_BUILD_MDIMPORTER))
  add_subdirectory(macos)
endif()
if(QUICKPVR_BUILD_QT_PLUGIN OR QUICKPVR_BUILD_KDE_THUMBNAILER)
  add_subdirectory(qt)
endif()
if(QUICKPVR_BUILD_KDE_THUMBNAILER OR QUICKPVR_BUILD_KDE_METADATA)
  add_subdirectory(kde)
endif()
if(WIN32 AND QUICKPVR_BUILD_WINDOWS_SHELL)
  add_subdirectory(windows)
endif()
