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

x3daudio_series = [['x3daudio1_7', x3daudio1_7_dll]]
foreach x3d_minor : ['0', '1', '2']
  x3d_name = 'x3daudio1_' + x3d_minor
  x3d_def = host_machine.cpu_family() == 'x86' ? files(x3d_name + '_i386.def')[0] : files(x3d_name + '.def')[0]
  x3d_dll = shared_library(
    x3d_name,
    files('x3daudio_legacy.cpp'),
    name_prefix: '',
    name_suffix: 'dll',
    vs_module_defs: x3d_def,
    include_directories: [
      dxca_inc,
      include_directories('..'),
    ],
    dependencies: dxca_pe_builtin_deps,
    cpp_args: dxca_pe_builtin_cpp_args,
    link_args: dxca_pe_builtin_link_args,
    link_depends: dxca_pe_builtin_link_depends,
    install: true,
    install_dir: winedxca_install_dir,
  )
  x3daudio_series += [[x3d_name, x3d_dll]]
endforeach

foreach x3d_minor : ['3', '4', '5', '6']
  x3d_name = 'x3daudio1_' + x3d_minor
  x3d_dll = shared_library(
    x3d_name,
    files('x3daudio1_7.cpp'),
    name_prefix: '',
    name_suffix: 'dll',
    vs_module_defs: files(x3d_name + '.def')[0],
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
  x3daudio_series += [[x3d_name, x3d_dll]]
endforeach

xaudio2_link_args = dxca_pe_builtin_link_args + ['-lole32', '-ladvapi32']
if host_machine.cpu_family() == 'x86'
  xaudio2_link_args += ['-Wl,--kill-at']
endif

dxca_xaudio2_engine_lib = static_library(
  'dxca_xaudio2_engine',
  files('xaudio2_voice.cpp', 'xaudio2_engine.cpp'),
  include_directories: [
    dxca_inc,
    include_directories('..'),
    include_directories('../winedxca/pe'),
  ],
  dependencies: dxca_pe_builtin_deps + [dxca_winedxca_pe_dep],
  cpp_args: dxca_pe_builtin_cpp_args,
)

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
  link_with: [dxca_xaudio2_engine_lib],
  dependencies: dxca_pe_builtin_deps + [dxca_winedxca_pe_dep],
  cpp_args: dxca_pe_builtin_cpp_args,
  link_args: xaudio2_link_args,
  link_depends: dxca_pe_builtin_link_depends,
  install: true,
  install_dir: winedxca_install_dir,
)

xaudio2_9redist_dll = shared_library(
  'xaudio2_9redist',
  files('xaudio2_9.cpp'),
  name_prefix: '',
  name_suffix: 'dll',
  vs_module_defs: files('xaudio2_9redist.def')[0],
  include_directories: [
    dxca_inc,
    include_directories('..'),
    include_directories('../winedxca/pe'),
  ],
  link_with: [dxca_xaudio2_engine_lib],
  dependencies: dxca_pe_builtin_deps + [dxca_winedxca_pe_dep],
  cpp_args: dxca_pe_builtin_cpp_args,
  link_args: xaudio2_link_args,
  link_depends: dxca_pe_builtin_link_depends,
  install: true,
  install_dir: winedxca_install_dir,
)

xaudio2_8_dll = shared_library(
  'xaudio2_8',
  files('xaudio2_9.cpp'),
  name_prefix: '',
  name_suffix: 'dll',
  vs_module_defs: files('xaudio2_8.def')[0],
  include_directories: [
    dxca_inc,
    include_directories('..'),
    include_directories('../winedxca/pe'),
  ],
  link_with: [dxca_xaudio2_engine_lib],
  dependencies: dxca_pe_builtin_deps + [dxca_winedxca_pe_dep],
  cpp_args: dxca_pe_builtin_cpp_args + ['-DDXCA_XAUDIO2_IS_28=1'],
  link_args: xaudio2_link_args,
  link_depends: dxca_pe_builtin_link_depends,
  install: true,
  install_dir: winedxca_install_dir,
)

xaudio2_7_series = []
foreach xa_minor : ['0', '1', '2', '3', '4', '5', '6', '7']
  xa_name = 'xaudio2_' + xa_minor
  xa_dll = shared_library(
    xa_name,
    files('xaudio2_7.cpp'),
    name_prefix: '',
    name_suffix: 'dll',
    vs_module_defs: files(xa_name + '.def')[0],
    include_directories: [
      dxca_inc,
      include_directories('..'),
      include_directories('../winedxca/pe'),
    ],
    link_with: [dxca_xaudio2_engine_lib],
    dependencies: dxca_pe_builtin_deps + [dxca_winedxca_pe_dep],
    cpp_args: dxca_pe_builtin_cpp_args + ['-DDXCA_XAUDIO2_MINOR_VER=' + xa_minor],
    link_args: xaudio2_link_args,
    link_depends: dxca_pe_builtin_link_depends,
    install: true,
    install_dir: winedxca_install_dir,
  )
  if xa_minor == '7'
    xaudio2_7_dll = xa_dll
  endif
  xaudio2_7_series += [[xa_name, xa_dll]]
endforeach

xapofx_link_args = dxca_pe_builtin_link_args + ['-lole32']
if host_machine.cpu_family() == 'x86'
  xapofx_link_args += ['-Wl,--kill-at']
endif

xapofx_series = []
foreach fx_minor : ['0', '1', '2', '3', '4', '5']
  fx_name = 'xapofx1_' + fx_minor
  fx_dll = shared_library(
    fx_name,
    files('xapofx_dll.cpp'),
    name_prefix: '',
    name_suffix: 'dll',
    vs_module_defs: files(fx_name + '.def')[0],
    include_directories: [
      dxca_inc,
      include_directories('..'),
    ],
    dependencies: dxca_pe_builtin_deps,
    cpp_args: dxca_pe_builtin_cpp_args + ['-DDXCA_XAPOFX_MINOR_VER=' + fx_minor],
    link_args: xapofx_link_args,
    link_depends: dxca_pe_builtin_link_depends,
    install: true,
    install_dir: winedxca_install_dir,
  )
  xapofx_series += [[fx_name, fx_dll]]
endforeach

if wine_builtin_dll
  foreach pair : x3daudio_series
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
  custom_target(
    'xaudio2_8_builtin_postprocess',
    input: xaudio2_8_dll,
    output: 'xaudio2_8.dll.postproc',
    command: [
      'sh', '-c', '"$1" --builtin "$2" && touch "$3"',
      'sh', dxca_winebuild, '@INPUT@', '@OUTPUT@',
    ],
    depends: xaudio2_8_dll,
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
    'xaudio2_9redist_builtin_postprocess',
    input: xaudio2_9redist_dll,
    output: 'xaudio2_9redist.dll.postproc',
    command: [
      'sh', '-c', '"$1" --builtin "$2" && touch "$3"',
      'sh', dxca_winebuild, '@INPUT@', '@OUTPUT@',
    ],
    depends: xaudio2_9redist_dll,
    build_by_default: true,
  )
  foreach pair : xaudio2_7_series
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
  foreach pair : xapofx_series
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
