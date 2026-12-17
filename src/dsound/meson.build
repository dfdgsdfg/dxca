if host_machine.system() != 'windows'
  subdir_done()
endif

dsound_link_args = dxca_pe_builtin_link_args
if host_machine.cpu_family() == 'x86'
  dsound_link_args += ['-Wl,--kill-at']
endif

dsound_dll = shared_library(
  'dsound',
  files('dsound.cpp'),
  name_prefix: '',
  name_suffix: 'dll',
  vs_module_defs: files('dsound.def')[0],
  include_directories: [
    dxca_inc,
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
endif
