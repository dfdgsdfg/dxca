if host_machine.system() != 'windows'
  subdir_done()
endif

cc = meson.get_compiler('c')
cpp = meson.get_compiler('cpp')
fs = import('fs')

wine_builtin_dll = get_option('wine_builtin_dll')
wine_build_path = get_option('wine_build_path')
wine_install_path = get_option('wine_install_path')

winedxca_runtime_subdir = host_machine.cpu_family() == 'x86' ? 'i386-windows' : host_machine.cpu_family() + '-windows'
winedxca_install_dir = get_option('prefix') / 'wine' / winedxca_runtime_subdir

dxca_pe_builtin_deps = []
dxca_pe_builtin_link_args = ['-fno-exceptions', '-fno-rtti', '-static-libgcc', '-static-libstdc++']
dxca_pe_builtin_link_depends = []
dxca_pe_builtin_cpp_args = ['-fno-exceptions', '-fno-rtti']
dxca_winebuild = find_program('winebuild', required: false)
dxca_stamp_wine_builtin = join_paths(
  meson.project_source_root(),
  'scripts',
  'tools',
  'stamp_wine_builtin.py',
)
dxca_builtin_postproc_cmd = [
  python3,
  dxca_stamp_wine_builtin,
  '--stamp', '@OUTPUT@',
  '@INPUT@',
]

if wine_builtin_dll
  if wine_build_path != '' or wine_install_path != ''
    if wine_build_path != ''
      winecrt0_dirs = [
        join_paths(wine_build_path, 'libs/winecrt0', winedxca_runtime_subdir),
        join_paths(wine_build_path, 'dlls/winecrt0', winedxca_runtime_subdir),
      ]
      lib_ntdll = cc.find_library('ntdll', dirs: [
        join_paths(wine_build_path, 'dlls/ntdll', winedxca_runtime_subdir),
      ], static: true, required: true)
      dxca_winebuild = join_paths(wine_build_path, 'tools/winebuild/winebuild')
    else
      winecrt0_dirs = [
        join_paths(wine_install_path, 'lib/wine', winedxca_runtime_subdir),
      ]
      lib_ntdll = cc.find_library('ntdll', dirs: [
        join_paths(wine_install_path, 'lib/wine', winedxca_runtime_subdir),
      ], static: true, required: true)
      dxca_winebuild = join_paths(wine_install_path, 'bin/winebuild')
    endif

    winecrt0_path = ''
    foreach dir : winecrt0_dirs
      candidate = join_paths(dir, 'libwinecrt0.a')
      if winecrt0_path == '' and fs.exists(candidate)
        winecrt0_path = candidate
      endif
    endforeach
    if winecrt0_path == ''
      error('could not locate libwinecrt0.a in ' + ', '.join(winecrt0_dirs))
    endif

    llvm_ar = find_program('llvm-ar', 'ar', required: true, native: false)
    dxca_winecrt0_no_tls = custom_target(
      'dxca_winecrt0_no_tls',
      input: winecrt0_path,
      output: 'libwinecrt0_no_tls.a',
      command: [
        'sh', '-c',
        'cp "$1" "$2" && tls_members=$("$3" t "$2" | grep -F "tls.o" || true) && if [ -n "$tls_members" ]; then printf "%s\\n" "$tls_members" | xargs "$3" d "$2"; fi',
        'sh', '@INPUT@', '@OUTPUT@', llvm_ar,
      ],
    )

    dxca_pe_builtin_deps += [lib_ntdll]
    dxca_pe_builtin_link_args += [
      join_paths(meson.current_build_dir(), 'libwinecrt0_no_tls.a'),
      '-Wl,--allow-multiple-definition',
    ]
    dxca_pe_builtin_link_depends += [dxca_winecrt0_no_tls]
    dxca_builtin_postproc_cmd = [
      'sh', '-c', '"$1" --builtin "$2" && touch "$3"',
      'sh', dxca_winebuild, '@INPUT@', '@OUTPUT@',
    ]
  endif
endif

winedxca_dll = shared_library(
  'winedxca',
  [
    files('main.c', 'winedxca_bridge.cpp'),
    dxca_bridge_codegen[0],
    dxca_bridge_codegen[3],
  ],
  name_prefix: '',
  name_suffix: 'dll',
  vs_module_defs: files('winedxca.def')[0],
  include_directories: [
    dxca_inc,
    dxca_bridge_gen_inc,
    dxca_winedxca_inc,
    dxca_runtime_root_inc,
  ],
  dependencies: dxca_pe_builtin_deps,
  cpp_args: dxca_pe_builtin_cpp_args,
  link_args: dxca_pe_builtin_link_args,
  link_depends: dxca_pe_builtin_link_depends,
  install: true,
  install_dir: winedxca_install_dir,
)

dxca_winedxca_pe_dep = declare_dependency(
  link_with: winedxca_dll,
  include_directories: [dxca_inc, include_directories('.')],
)

if wine_builtin_dll
  custom_target(
    'winedxca_builtin_postprocess',
    input: winedxca_dll,
    output: 'winedxca.dll.postproc',
    command: dxca_builtin_postproc_cmd,
    depends: winedxca_dll,
    build_by_default: true,
  )
endif
