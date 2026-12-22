if host_machine.system() != 'windows'
  subdir_done()
endif

xact_link_args = dxca_pe_builtin_link_args + ['-lole32', '-ladvapi32', '-luuid']
if host_machine.cpu_family() == 'x86'
  xact_link_args += ['-Wl,--kill-at']
endif

xact_targets = []

xact_sources = files(
  'xact_playback.cpp',
  'xact_engine.cpp',
  'xactengine.cpp',
)

foreach minor : ['0', '1', '2', '3', '4', '5', '6', '7', '8', '9', '10']
  dll_base = 'xactengine2_' + minor
  def_cfg = configure_file(
    input: 'xactengine.def.in',
    output: dll_base + '.def',
    configuration: {'DLL_NAME': dll_base + '.dll'},
  )
  dll = shared_library(
    dll_base,
    xact_sources,
    name_prefix: '',
    name_suffix: 'dll',
    vs_module_defs: def_cfg,
    include_directories: [
      dxca_inc,
      include_directories('..'),
      include_directories('../winedxca/pe'),
    ],
    dependencies: dxca_pe_builtin_deps + [dxca_winedxca_pe_dep],
    cpp_args: dxca_pe_builtin_cpp_args + ['-DDXCA_XACT_MAJOR=2', '-DDXCA_XACT_MINOR=' + minor],
    link_args: xact_link_args,
    link_depends: dxca_pe_builtin_link_depends,
    install: true,
    install_dir: winedxca_install_dir,
  )
  xact_targets += [[dll_base, dll]]
endforeach

foreach minor : ['0', '1', '2', '3', '4', '5', '6', '7']
  dll_base = 'xactengine3_' + minor
  def_cfg = configure_file(
    input: 'xactengine.def.in',
    output: dll_base + '.def',
    configuration: {'DLL_NAME': dll_base + '.dll'},
  )
  dll = shared_library(
    dll_base,
    xact_sources,
    name_prefix: '',
    name_suffix: 'dll',
    vs_module_defs: def_cfg,
    include_directories: [
      dxca_inc,
      include_directories('..'),
      include_directories('../winedxca/pe'),
    ],
    dependencies: dxca_pe_builtin_deps + [dxca_winedxca_pe_dep],
    cpp_args: dxca_pe_builtin_cpp_args + ['-DDXCA_XACT_MAJOR=3', '-DDXCA_XACT_MINOR=' + minor],
    link_args: xact_link_args,
    link_depends: dxca_pe_builtin_link_depends,
    install: true,
    install_dir: winedxca_install_dir,
  )
  xact_targets += [[dll_base, dll]]
endforeach

if wine_builtin_dll
  foreach pair : xact_targets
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
