if host_machine.system() != 'windows'
  subdir_done()
endif

avrt_link_args = dxca_pe_builtin_link_args
if host_machine.cpu_family() == 'x86'
  avrt_link_args += ['-Wl,--kill-at']
endif

avrt_dll = shared_library(
  'avrt',
  files('avrt.cpp'),
  name_prefix: '',
  name_suffix: 'dll',
  vs_module_defs: files('avrt.def')[0],
  include_directories: [
    dxca_inc,
    include_directories('..'),
    include_directories('../winedxca/pe'),
  ],
  dependencies: dxca_pe_builtin_deps + [dxca_winedxca_pe_dep],
  cpp_args: dxca_pe_builtin_cpp_args,
  link_args: avrt_link_args,
  link_depends: dxca_pe_builtin_link_depends,
  install: true,
  install_dir: winedxca_install_dir,
)

dxca_avrt_pe_dep = declare_dependency(
  link_with: avrt_dll,
  include_directories: [include_directories('.')],
)

if wine_builtin_dll
  custom_target(
    'avrt_builtin_postprocess',
    input: avrt_dll,
    output: 'avrt.dll.postproc',
    command: [
      'sh', '-c', '"$1" --builtin "$2" && touch "$3"',
      'sh', dxca_winebuild, '@INPUT@', '@OUTPUT@',
    ],
    depends: avrt_dll,
    build_by_default: true,
  )
endif
