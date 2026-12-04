{
  uses_user_defaults: true,
  project_name: 'quickpvr',
  project_type: 'c++',
  version: '0.0.1',
  description: 'QuickLook previews and a converter for PowerVR and Sega Dreamcast PVR textures.',
  keywords: ['dreamcast', 'powervr', 'pvr', 'pvrtc', 'quicklook', 'texture'],
  license: 'BSD-3-Clause',
  security_policy_supported_versions: { '0.0.x': ':white_check_mark:' },
  // .github/workflows/codeql.yml is maintained by hand to build on each platform.
  want_codeql: false,
  want_tests: false,
  want_winget: false,
  clang_format_args: "$(git ls-files '*.cpp' '*.h' '*.mm' ':!:src/pvr/pvrtc.cpp')",
  clang_format+: {
    BreakInheritanceList: 'AfterColon',
    IncludeBlocks: 'Regroup',
    // Standard library, then windows.h, which other Windows headers need first, then other
    // lower-case system and third-party headers, then frameworks and Qt or KDE headers, then the
    // project's own headers.
    IncludeCategories: [
      {
        CaseSensitive: true,
        Priority: 1,
        Regex: '^<[a-z_]+>$',
      },
      {
        CaseSensitive: true,
        Priority: 2,
        Regex: '^<windows\\.h>$',
      },
      {
        CaseSensitive: true,
        Priority: 3,
        Regex: '^<[a-z]',
      },
      {
        CaseSensitive: true,
        Priority: 4,
        Regex: '^<[A-Z]',
      },
      {
        CaseSensitive: true,
        Priority: 5,
        Regex: '^"',
      },
    ],
    ReflowComments: true,
  },
  cz+: {
    commitizen+: {
      version_files+: ['man/pvr2png.1', 'sh.tat.pvr2png.yml', 'snapcraft.yaml'],
    },
  },
  gitattributes+: ['*.pvp binary', '*.pvr binary', '*.PVR binary'],
  package_json+: {
    // The Doxygen tag files list names of the C, C++, and Windows APIs, not prose.
    cspell+: {
      ignorePaths+: ['docs/*.tags'],
    },
    prettier+: {
      overrides+: [
        {
          files: ['*.plist', '*.plist.in'],
          options: {
            parser: 'xml',
          },
        },
      ],
    },
  },
  // codesign rejects entitlements with self-closing tags written as <true />.
  prettierignore+: [
    '*.c',
    '*.cmake',
    '*.cpp',
    '*.entitlements',
    '*.h',
    '*.mm',
    '*.pvp',
    '*.pvr',
    '*.PVR',
  ],
  shared_ignore+: ['/*.snap', '/.flatpak-builder/', '/build-*/', '/flatpak_app/', '/repo/'],
  vcpkg+: {
    dependencies: [
      { name: 'argparse' },
      { name: 'fmt' },
      { name: 'spdlog' },
      { name: 'stb' },
    ],
  },
  pre_commit_config+: {
    exclude: '^src/(macos/qlgenerator/main\\.c|pvr/pvrtc\\.cpp)$',
    // The tag files of cppreference and Qt are upstream files larger than the default limit.
    repos: [
      repo + (if std.objectHas(repo, 'hooks') then {
                hooks: [
                  if hook.id == 'check-added-large-files' then
                    hook { exclude: '^docs/(cppreference|qtcore|qtgui)\\.tags$|' + hook.exclude }
                  else hook
                  for hook in repo.hooks
                ],
              } else {})
      for repo in super.repos
    ],
  },
}
