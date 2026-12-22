if host_machine.system() != 'windows'
  subdir_done()
endif

sapi_link_args = dxca_pe_builtin_link_args + ['-lole32', '-ladvapi32', '-luuid']
if host_machine.cpu_family() == 'x86'
  sapi_link_args += ['-Wl,--kill-at']
endif

sapi_dll = shared_library(
  'sapi',
  files(
    'sapi_state.cpp',
    'sapi_tokens.cpp',
    'sapi_voice.cpp',
    'sapi_com.cpp',
  ),
  name_prefix: '',
  name_suffix: 'dll',
  vs_module_defs: 'sapi.def',
  include_directories: [
    dxca_inc,
    include_directories('..'),
    include_directories('../winedxca/pe'),
  ],
  dependencies: dxca_pe_builtin_deps + [dxca_winedxca_pe_dep],
  cpp_args: dxca_pe_builtin_cpp_args,
  link_args: sapi_link_args,
  link_depends: dxca_pe_builtin_link_depends,
  install: true,
  install_dir: winedxca_install_dir,
)

if wine_builtin_dll
  custom_target(
    'sapi_builtin_postprocess',
    input: sapi_dll,
    output: 'sapi.dll.postproc',
    command: [
      'sh', '-c', '"$1" --builtin "$2" && touch "$3"',
      'sh', dxca_winebuild, '@INPUT@', '@OUTPUT@',
    ],
    depends: sapi_dll,
    build_by_default: true,
  )
endif
