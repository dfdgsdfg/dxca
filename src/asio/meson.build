if host_machine.system() != 'windows'
  subdir_done()
endif

asio_link_args = dxca_pe_builtin_link_args + ['-lole32', '-ladvapi32', '-luuid', '-luser32', '-lgdi32']
if host_machine.cpu_family() == 'x86'
  asio_link_args += ['-Wl,--kill-at']
endif

dxcaasio_dll = shared_library(
  'dxcaasio',
  files('dxcaasio.cpp'),
  name_prefix: '',
  name_suffix: 'dll',
  vs_module_defs: files('dxcaasio.def')[0],
  include_directories: [
    dxca_inc,
    include_directories('..'),
    include_directories('../winedxca/pe'),
  ],
  dependencies: dxca_pe_builtin_deps + [dxca_winedxca_pe_dep],
  cpp_args: dxca_pe_builtin_cpp_args,
  link_args: asio_link_args,
  link_depends: dxca_pe_builtin_link_depends,
  install: true,
  install_dir: winedxca_install_dir,
)

dxca_asio_pe_dep = declare_dependency(
  link_with: dxcaasio_dll,
  include_directories: [include_directories('.')],
)

if wine_builtin_dll
  custom_target(
    'dxcaasio_builtin_postprocess',
    input: dxcaasio_dll,
    output: 'dxcaasio.dll.postproc',
    command: [
      'sh', '-c', '"$1" --builtin "$2" && touch "$3"',
      'sh', dxca_winebuild, '@INPUT@', '@OUTPUT@',
    ],
    depends: dxcaasio_dll,
    build_by_default: true,
  )
endif
