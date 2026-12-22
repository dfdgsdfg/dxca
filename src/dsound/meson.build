if host_machine.system() != 'windows'
  subdir_done()
endif

dsound_link_args = dxca_pe_builtin_link_args + ['-lole32']
if host_machine.cpu_family() == 'x86'
  dsound_link_args += ['-Wl,--kill-at']
endif

dsound_dll = shared_library(
  'dsound',
  files(
    'dsound_state.cpp',
    'dsound_capture.cpp',
    'dsound_buffer.cpp',
    'dsound_fx.cpp',
    'dsound_eax.cpp',
    'dsound_3d.cpp',
    'dsound.cpp',
  ),
  name_prefix: '',
  name_suffix: 'dll',
  vs_module_defs: files('dsound.def')[0],
  include_directories: [
    dxca_inc,
    include_directories('..'),
    include_directories('../winedxca/pe'),
  ],
  dependencies: dxca_pe_builtin_deps + [dxca_winedxca_pe_dep],
  cpp_args: dxca_pe_builtin_cpp_args,
  link_args: dsound_link_args,
  link_depends: dxca_pe_builtin_link_depends,
  install: true,
  install_dir: winedxca_install_dir,
)

dxca_dsound_pe_dep = declare_dependency(
  link_with: dsound_dll,
  include_directories: [include_directories('.')],
)

dsdmo_link_args = dxca_pe_builtin_link_args + ['-lole32', '-ladvapi32']
if host_machine.cpu_family() == 'x86'
  dsdmo_link_args += ['-Wl,--kill-at']
endif

dsdmo_dll = shared_library(
  'dsdmo',
  files('dsdmo.cpp'),
  name_prefix: '',
  name_suffix: 'dll',
  vs_module_defs: files('dsdmo.def')[0],
  include_directories: [dxca_inc, include_directories('..')],
  dependencies: dxca_pe_builtin_deps,
  cpp_args: dxca_pe_builtin_cpp_args,
  link_args: dsdmo_link_args,
  link_depends: dxca_pe_builtin_link_depends,
  install: true,
  install_dir: winedxca_install_dir,
)

if wine_builtin_dll
  custom_target(
    'dsound_builtin_postprocess',
    input: dsound_dll,
    output: 'dsound.dll.postproc',
    command: [
      'sh', '-c', '"$1" --builtin "$2" && touch "$3"',
      'sh', dxca_winebuild, '@INPUT@', '@OUTPUT@',
    ],
    depends: dsound_dll,
    build_by_default: true,
  )
  custom_target(
    'dsdmo_builtin_postprocess',
    input: dsdmo_dll,
    output: 'dsdmo.dll.postproc',
    command: [
      'sh', '-c', '"$1" --builtin "$2" && touch "$3"',
      'sh', dxca_winebuild, '@INPUT@', '@OUTPUT@',
    ],
    depends: dsdmo_dll,
    build_by_default: true,
  )
endif
