if host_machine.system() != 'windows'
  subdir_done()
endif

x3daudio_link_args = dxca_pe_builtin_link_args
if host_machine.cpu_family() == 'x86'
  x3daudio_link_args += ['-Wl,--kill-at']
endif

x3daudio1_7_dll = shared_library(
  'x3daudio1_7',
  files('x3daudio1_7.cpp'),
  name_prefix: '',
  name_suffix: 'dll',
  vs_module_defs: files('x3daudio1_7.def')[0],
  include_directories: [
    dxca_inc,
    include_directories('..'),
  ],
  dependencies: dxca_pe_builtin_deps,
  cpp_args: dxca_pe_builtin_cpp_args,
  link_args: x3daudio_link_args,
  link_depends: dxca_pe_builtin_link_depends,
  install: true,
  install_dir: winedxca_install_dir,
)

xaudio2_link_args = dxca_pe_builtin_link_args + ['-lole32', '-ladvapi32']
if host_machine.cpu_family() == 'x86'
  xaudio2_link_args += ['-Wl,--kill-at']
endif

xaudio2_9_dll = shared_library(
  'xaudio2_9',
  files('xaudio2_9.cpp'),
  name_prefix: '',
  name_suffix: 'dll',
  vs_module_defs: files('xaudio2_9.def')[0],
  include_directories: [
    dxca_inc,
    include_directories('..'),
    include_directories('../winedxca/pe'),
  ],
  dependencies: dxca_pe_builtin_deps + [dxca_winedxca_pe_dep],
  cpp_args: dxca_pe_builtin_cpp_args,
  link_args: xaudio2_link_args,
  link_depends: dxca_pe_builtin_link_depends,
  install: true,
  install_dir: winedxca_install_dir,
)

xaudio2_7_dll = shared_library(
  'xaudio2_7',
  files('xaudio2_7.cpp'),
  name_prefix: '',
  name_suffix: 'dll',
  vs_module_defs: files('xaudio2_7.def')[0],
  include_directories: [
    dxca_inc,
    include_directories('..'),
    include_directories('../winedxca/pe'),
  ],
  dependencies: dxca_pe_builtin_deps + [dxca_winedxca_pe_dep],
  cpp_args: dxca_pe_builtin_cpp_args,
  link_args: xaudio2_link_args,
  link_depends: dxca_pe_builtin_link_depends,
  install: true,
  install_dir: winedxca_install_dir,
)

if wine_builtin_dll
  custom_target(
    'x3daudio1_7_builtin_postprocess',
    input: x3daudio1_7_dll,
    output: 'x3daudio1_7.dll.postproc',
    command: [
      'sh', '-c', '"$1" --builtin "$2" && touch "$3"',
      'sh', dxca_winebuild, '@INPUT@', '@OUTPUT@',
    ],
    depends: x3daudio1_7_dll,
    build_by_default: true,
  )
  custom_target(
    'xaudio2_9_builtin_postprocess',
    input: xaudio2_9_dll,
    output: 'xaudio2_9.dll.postproc',
    command: [
      'sh', '-c', '"$1" --builtin "$2" && touch "$3"',
      'sh', dxca_winebuild, '@INPUT@', '@OUTPUT@',
    ],
    depends: xaudio2_9_dll,
    build_by_default: true,
  )
  custom_target(
    'xaudio2_7_builtin_postprocess',
    input: xaudio2_7_dll,
    output: 'xaudio2_7.dll.postproc',
    command: [
      'sh', '-c', '"$1" --builtin "$2" && touch "$3"',
      'sh', dxca_winebuild, '@INPUT@', '@OUTPUT@',
    ],
    depends: xaudio2_7_dll,
    build_by_default: true,
  )
endif
