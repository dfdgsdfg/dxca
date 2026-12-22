if host_machine.system() != 'windows'
  subdir_done()
endif

wasapi_link_args = dxca_pe_builtin_link_args + ['-lole32', '-ladvapi32', '-luser32']
if host_machine.cpu_family() == 'x86'
  wasapi_link_args += ['-Wl,--kill-at']
endif

mmdevapi_dll = shared_library(
  'mmdevapi',
  files(
    'wasapi_state.cpp',
    'wasapi_client.cpp',
    'wasapi_spatial.cpp',
    'wasapi_winmm_midi.cpp',
    'wasapi_session_volume.cpp',
    'mmdevapi.cpp',
  ),
  name_prefix: '',
  name_suffix: 'dll',
  vs_module_defs: files('mmdevapi.def')[0],
  include_directories: [
    dxca_inc,
    include_directories('..'),
    include_directories('../winedxca/pe'),
  ],
  dependencies: dxca_pe_builtin_deps + [dxca_winedxca_pe_dep],
  cpp_args: dxca_pe_builtin_cpp_args,
  link_args: wasapi_link_args,
  link_depends: dxca_pe_builtin_link_depends,
  install: true,
  install_dir: winedxca_install_dir,
)

dxca_wasapi_pe_dep = declare_dependency(
  link_with: mmdevapi_dll,
  include_directories: [include_directories('.')],
)

if wine_builtin_dll
  custom_target(
    'mmdevapi_builtin_postprocess',
    input: mmdevapi_dll,
    output: 'mmdevapi.dll.postproc',
    command: [
      'sh', '-c', '"$1" --builtin "$2" && touch "$3"',
      'sh', dxca_winebuild, '@INPUT@', '@OUTPUT@',
    ],
    depends: mmdevapi_dll,
    build_by_default: true,
  )
endif
