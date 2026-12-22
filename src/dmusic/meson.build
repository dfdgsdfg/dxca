if host_machine.system() != 'windows'
  subdir_done()
endif

dmusic_link_args = dxca_pe_builtin_link_args + ['-lole32', '-ladvapi32', '-luuid']
if host_machine.cpu_family() == 'x86'
  dmusic_link_args += ['-Wl,--kill-at']
endif

dmusic_modules = [
  ['dmusic', 'DXCA_DMUS_MOD_DMUSIC'],
  ['dmime', 'DXCA_DMUS_MOD_DMIME'],
  ['dmloader', 'DXCA_DMUS_MOD_DMLOADER'],
  ['dmsynth', 'DXCA_DMUS_MOD_DMSYNTH'],
  ['dmband', 'DXCA_DMUS_MOD_DMBAND'],
  ['dmstyle', 'DXCA_DMUS_MOD_DMSTYLE'],
  ['dmcompos', 'DXCA_DMUS_MOD_DMCOMPOS'],
  ['dmscript', 'DXCA_DMUS_MOD_DMSCRIPT'],
]

dxca_dmusic_core_lib = static_library(
  'dxca_dmusic_core',
  files(
    'dmusic_state.cpp',
    'dmusic_content.cpp',
    'dmusic_stubs.cpp',
    'dmusic_performance.cpp',
  ),
  include_directories: [
    dxca_inc,
    include_directories('..'),
    include_directories('../winedxca/pe'),
  ],
  dependencies: dxca_pe_builtin_deps + [dxca_winedxca_pe_dep],
  cpp_args: dxca_pe_builtin_cpp_args,
)

dmusic_targets = []
foreach entry : dmusic_modules
  dll_base = entry[0]
  mod_macro = entry[1]
  def_cfg = configure_file(
    input: 'dmusic.def.in',
    output: dll_base + '.def',
    configuration: {'DLL_NAME': dll_base + '.dll'},
  )
  dll = shared_library(
    dll_base,
    files('dmusic_com.cpp'),
    name_prefix: '',
    name_suffix: 'dll',
    vs_module_defs: def_cfg,
    include_directories: [
      dxca_inc,
      include_directories('..'),
      include_directories('../winedxca/pe'),
    ],
    link_with: [dxca_dmusic_core_lib],
    dependencies: dxca_pe_builtin_deps + [dxca_winedxca_pe_dep],
    cpp_args: dxca_pe_builtin_cpp_args + ['-D' + mod_macro + '=1'],
    link_args: dmusic_link_args,
    link_depends: dxca_pe_builtin_link_depends,
    install: true,
    install_dir: winedxca_install_dir,
  )
  dmusic_targets += [[dll_base, dll]]
endforeach

if wine_builtin_dll
  foreach pair : dmusic_targets
    custom_target(
      pair[0] + '_builtin_postprocess',
      input: pair[1],
      output: pair[0] + '.dll.postproc',
      command: [
        'sh', '-c', '"$1" --builtin "$2" && touch "$3"',
        'sh', dxca_winebuild, '@INPUT@', '@OUTPUT@',
      ],
      depends: pair[1],
      build_by_default: true,
    )
  endforeach
endif
