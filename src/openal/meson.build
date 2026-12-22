if host_machine.system() != 'windows'
  subdir_done()
endif

openal32_dll = shared_library(
  'openal32',
  files(
    'openal_state.cpp',
    'openal_buffer.cpp',
    'openal_efx.cpp',
    'openal_source.cpp',
    'openal_eax.cpp',
    'openal_alc.cpp',
    'openal32.cpp',
  ),
  name_prefix: '',
  name_suffix: 'dll',
  vs_module_defs: files('openal32.def')[0],
  include_directories: [
    dxca_inc,
    include_directories('..'),
    include_directories('../winedxca/pe'),
  ],
  dependencies: dxca_pe_builtin_deps + [dxca_winedxca_pe_dep],
  cpp_args: dxca_pe_builtin_cpp_args,
  link_args: dxca_pe_builtin_link_args,
  link_depends: dxca_pe_builtin_link_depends,
  install: true,
  install_dir: winedxca_install_dir,
)

dxca_openal_pe_dep = declare_dependency(
  link_with: openal32_dll,
  include_directories: [include_directories('.')],
)

if wine_builtin_dll
  custom_target(
    'openal32_builtin_postprocess',
    input: openal32_dll,
    output: 'openal32.dll.postproc',
    command: [
      'sh', '-c', '"$1" --builtin "$2" && touch "$3"',
      'sh', dxca_winebuild, '@INPUT@', '@OUTPUT@',
    ],
    depends: openal32_dll,
    build_by_default: true,
  )
endif
