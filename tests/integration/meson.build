if host_machine.system() != 'windows'
  subdir_done()
endif

executable(
  'openal_probe_x86',
  files('openal_probe_x86.cpp'),
  include_directories: [
    dxca_inc,
    dxca_openal_inc,
  ],
  dependencies: [dxca_openal_pe_dep],
  cpp_args: dxca_pe_builtin_cpp_args,
  link_args: ['-fno-exceptions', '-fno-rtti', '-static-libgcc', '-static-libstdc++'],
)

executable(
  'openal_efx_bench_x86',
  files('openal_efx_bench_x86.cpp'),
  include_directories: [
    dxca_inc,
    dxca_openal_inc,
  ],
  dependencies: [dxca_openal_pe_dep],
  cpp_args: dxca_pe_builtin_cpp_args,
  link_args: ['-fno-exceptions', '-fno-rtti', '-static-libgcc', '-static-libstdc++'],
)

executable(
  'cop_xrsound_pbt_x86',
  files('cop_xrsound_pbt_x86.cpp'),
  include_directories: [
    dxca_inc,
    dxca_openal_inc,
    dxca_winedxca_pe_inc,
  ],
  dependencies: [dxca_openal_pe_dep],
  cpp_args: dxca_pe_builtin_cpp_args,
  link_args: ['-fno-exceptions', '-fno-rtti', '-static-libgcc', '-static-libstdc++'],
)

executable(
  'dsound_probe_x86',
  files('dsound_probe_x86.cpp'),
  include_directories: [
    dxca_inc,
    dxca_winedxca_pe_inc,
  ],
  dependencies: [dxca_dsound_pe_dep, dxca_winedxca_pe_dep],
  cpp_args: dxca_pe_builtin_cpp_args,
  link_args: ['-fno-exceptions', '-fno-rtti', '-static-libgcc', '-static-libstdc++'],
)

executable(
  'wasapi_probe_x86',
  files('wasapi_probe_x86.cpp'),
  include_directories: [dxca_inc],
  cpp_args: dxca_pe_builtin_cpp_args,
  link_args: [
    '-fno-exceptions',
    '-fno-rtti',
    '-static-libgcc',
    '-static-libstdc++',
    '-lole32',
    '-lwinmm',
    '-luuid',
  ],
)

executable(
  'midi_probe_x86',
  files('midi_probe_x86.cpp'),
  include_directories: [dxca_inc],
  cpp_args: dxca_pe_builtin_cpp_args,
  link_args: [
    '-fno-exceptions',
    '-fno-rtti',
    '-static-libgcc',
    '-static-libstdc++',
    '-lwinmm',
  ],
)

executable(
  'xaudio2_probe_x86',
  files('xaudio2_probe_x86.cpp'),
  include_directories: [dxca_inc],
  cpp_args: dxca_pe_builtin_cpp_args,
  link_args: [
    '-fno-exceptions',
    '-fno-rtti',
    '-static-libgcc',
    '-static-libstdc++',
    '-lole32',
  ],
)

executable(
  'midi_winmm_harness_x86',
  files('midi_winmm_harness_x86.cpp'),
  include_directories: [dxca_inc],
  cpp_args: dxca_pe_builtin_cpp_args,
  link_args: [
    '-fno-exceptions',
    '-fno-rtti',
    '-static-libgcc',
    '-static-libstdc++',
    '-lwinmm',
  ],
)

executable(
  'wasapi_mmcss_harness_x86',
  files('wasapi_mmcss_harness_x86.cpp'),
  include_directories: [dxca_inc],
  cpp_args: dxca_pe_builtin_cpp_args,
  link_args: [
    '-fno-exceptions',
    '-fno-rtti',
    '-static-libgcc',
    '-static-libstdc++',
    '-lole32',
    '-luuid',
  ],
)

executable(
  'xaudio2_scene_harness_x86',
  files('xaudio2_scene_harness_x86.cpp'),
  include_directories: [dxca_inc],
  cpp_args: dxca_pe_builtin_cpp_args,
  link_args: [
    '-fno-exceptions',
    '-fno-rtti',
    '-static-libgcc',
    '-static-libstdc++',
    '-lole32',
  ],
)

executable(
  'dsound_fx_harness_x86',
  files('dsound_fx_harness_x86.cpp'),
  include_directories: [dxca_inc],
  cpp_args: dxca_pe_builtin_cpp_args,
  link_args: [
    '-fno-exceptions',
    '-fno-rtti',
    '-static-libgcc',
    '-static-libstdc++',
    '-lole32',
    '-luuid',
  ],
)

executable(
  'openal_ext_harness_x86',
  files('openal_ext_harness_x86.cpp'),
  include_directories: [
    dxca_inc,
    dxca_openal_inc,
  ],
  cpp_args: dxca_pe_builtin_cpp_args,
  link_args: [
    '-fno-exceptions',
    '-fno-rtti',
    '-static-libgcc',
    '-static-libstdc++',
  ],
)

executable(
  'asio_harness_x86',
  files('asio_harness_x86.cpp'),
  include_directories: [
    dxca_inc,
    dxca_runtime_root_inc,
    dxca_asio_inc,
  ],
  cpp_args: dxca_pe_builtin_cpp_args,
  link_args: [
    '-fno-exceptions',
    '-fno-rtti',
    '-static-libgcc',
    '-static-libstdc++',
    '-lole32',
    '-ladvapi32',
  ],
)

executable(
  'midi_in_harness_x86',
  files('midi_in_harness_x86.cpp'),
  include_directories: [
    dxca_inc,
    dxca_winedxca_pe_inc,
  ],
  dependencies: [dxca_winedxca_pe_dep],
  cpp_args: dxca_pe_builtin_cpp_args,
  link_args: [
    '-fno-exceptions',
    '-fno-rtti',
    '-static-libgcc',
    '-static-libstdc++',
    '-lwinmm',
  ],
)

executable(
  'xact_harness_x86',
  files('xact_harness_x86.cpp'),
  include_directories: [
    dxca_inc,
    dxca_runtime_root_inc,
    dxca_xact_inc,
  ],
  cpp_args: dxca_pe_builtin_cpp_args,
  link_args: [
    '-fno-exceptions',
    '-fno-rtti',
    '-static-libgcc',
    '-static-libstdc++',
    '-lole32',
    '-luuid',
  ],
)

executable(
  'dmusic_harness_x86',
  files('dmusic_harness_x86.cpp'),
  include_directories: [
    dxca_inc,
    dxca_runtime_root_inc,
    dxca_dmusic_inc,
  ],
  cpp_args: dxca_pe_builtin_cpp_args,
  link_args: [
    '-fno-exceptions',
    '-fno-rtti',
    '-static-libgcc',
    '-static-libstdc++',
    '-lole32',
    '-luuid',
  ],
)

executable(
  'sapi_harness_x86',
  files('sapi_harness_x86.cpp'),
  include_directories: [
    dxca_inc,
    dxca_runtime_root_inc,
    dxca_sapi_inc,
  ],
  cpp_args: dxca_pe_builtin_cpp_args,
  link_args: [
    '-fno-exceptions',
    '-fno-rtti',
    '-static-libgcc',
    '-static-libstdc++',
    '-lole32',
    '-luuid',
  ],
)

executable(
  'multiapi_conformance_x86',
  files('multiapi_conformance_x86.cpp'),
  include_directories: [
    dxca_inc,
    dxca_openal_inc,
    dxca_runtime_root_inc,
    dxca_asio_inc,
  ],
  cpp_args: dxca_pe_builtin_cpp_args,
  link_args: [
    '-fno-exceptions',
    '-fno-rtti',
    '-static-libgcc',
    '-static-libstdc++',
    '-lole32',
    '-luuid',
  ],
)

executable(
  'concurrency_stress_x86',
  files('concurrency_stress_x86.cpp'),
  include_directories: [
    dxca_inc,
    dxca_openal_inc,
  ],
  dependencies: [dxca_dsound_pe_dep],
  cpp_args: dxca_pe_builtin_cpp_args,
  link_args: [
    '-fno-exceptions',
    '-fno-rtti',
    '-static-libgcc',
    '-static-libstdc++',
    '-lole32',
    '-luuid',
  ],
)
