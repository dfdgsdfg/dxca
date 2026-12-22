project(
  'dxca',
  ['cpp', 'c'],
  version: '0.2.1',
  meson_version: '>=1.10.0',
  default_options: [
    'warning_level=2',
    'cpp_std=c++23',
    'c_std=c17',
    'b_ndebug=if-release',
    'buildtype=debugoptimized',
  ],
)

add_project_arguments(
  meson.get_compiler('c').get_supported_arguments(['-Wstrict-prototypes']),
  language: 'c',
)
add_project_arguments(
  meson.get_compiler('cpp').get_supported_arguments(['-Wthread-safety', '-Wthread-safety-beta']),
  language: 'cpp',
)
if get_option('dxca_werror')
  add_project_arguments(['-Werror'], language: ['c', 'cpp'])
endif

if host_machine.system() == 'windows' and get_option('dxca_perfetto')
  error('Perfetto is private to the unix provider; PE SDK linkage is forbidden.')
endif

dxca_hardening_mode = get_option('dxca_libcpp_hardening')
if dxca_hardening_mode == 'auto'
  if get_option('buildtype') == 'debug' or (
    get_option('buildtype') == 'debugoptimized'
    and not meson.is_cross_build()
    and get_option('build_tests')
  )
    dxca_hardening_mode = 'extensive'
  else
    dxca_hardening_mode = 'none'
  endif
endif

dxca_libcpp_hardening_args = []
if dxca_hardening_mode == 'fast'
  dxca_libcpp_hardening_args = [
    '-U_LIBCPP_HARDENING_MODE',
    '-D_LIBCPP_HARDENING_MODE=_LIBCPP_HARDENING_MODE_FAST',
  ]
elif dxca_hardening_mode == 'extensive'
  dxca_libcpp_hardening_args = [
    '-U_LIBCPP_HARDENING_MODE',
    '-D_LIBCPP_HARDENING_MODE=_LIBCPP_HARDENING_MODE_EXTENSIVE',
  ]
elif dxca_hardening_mode == 'debug'
  dxca_libcpp_hardening_args = [
    '-U_LIBCPP_HARDENING_MODE',
    '-D_LIBCPP_HARDENING_MODE=_LIBCPP_HARDENING_MODE_DEBUG',
  ]
endif

if dxca_libcpp_hardening_args.length() > 0
  add_project_arguments(dxca_libcpp_hardening_args, language: 'cpp')
endif

if get_option('b_sanitize') != 'none'
  add_project_arguments(
    meson.get_compiler('cpp').get_supported_arguments(['-fno-sanitize-recover=all']),
    language: ['c', 'cpp'],
  )
endif

# Collision-free downward include roots (zero -Isrc):
#   dxca_inc              -> "dxca/..." (public C17/C++23 ABI only)
#   dxca_runtime_root_inc -> "generated/...", "config/...", "protocol/...",
#                            "dsp/...", "coreaudio/...", "runtime/..."
#   dxca_<frontend>_inc   -> frontend-private headers (never cross-included)
dxca_inc = include_directories('include')
dxca_runtime_root_inc = include_directories('src/dxca')
dxca_winedxca_inc = include_directories('src/winedxca')
dxca_winedxca_pe_inc = include_directories('src/winedxca/pe')
dxca_asio_inc = include_directories('src/asio')
dxca_avrt_inc = include_directories('src/avrt')
dxca_dmusic_inc = include_directories('src/dmusic')
dxca_dsound_inc = include_directories('src/dsound')
dxca_openal_inc = include_directories('src/openal')
dxca_sapi_inc = include_directories('src/sapi')
dxca_wasapi_inc = include_directories('src/wasapi')
dxca_xact_inc = include_directories('src/xact')
dxca_xaudio2_inc = include_directories('src/xaudio2')
dxca_all_frontend_incs = [
  dxca_asio_inc,
  dxca_avrt_inc,
  dxca_dmusic_inc,
  dxca_dsound_inc,
  dxca_openal_inc,
  dxca_sapi_inc,
  dxca_wasapi_inc,
  dxca_xact_inc,
  dxca_xaudio2_inc,
]
dxca_test_support_inc = include_directories('tests/native/support')
dxca_bridge_gen_inc = include_directories('.')

python3 = find_program(
  join_paths(meson.project_source_root(), 'scripts', 'run_python.sh'),
  required: true,
)

dxca_bridge_codegen = custom_target(
  'dxca_wine_bridge_codegen',
  input: files(
    'include/dxca/shared_planes.h',
    'include/dxca/audio_c.h',
    'include/dxca/metrics.h',
    'src/winedxca/winedxca_bridge_args.h',
  ),
  output: [
    'dxca_bridge_ops.generated.h',
    'dxca_bridge_table.generated.h',
    'dxca_wine_unix_entries.generated.h',
    'dxca_wine_pe_dispatch.generated.h',
  ],
  command: [
    python3,
    files('scripts/codegen/gen_wine_bridge.py'),
    '--schema-header', '@INPUT0@',
    '--schema-header', '@INPUT1@',
    '--schema-header', '@INPUT2@',
    '--args-header', '@INPUT3@',
    '--ops-header', '@OUTPUT0@',
    '--table-header', '@OUTPUT1@',
    '--unix-entries-header', '@OUTPUT2@',
    '--pe-dispatch-header', '@OUTPUT3@',
  ],
  depend_files: files('scripts/codegen/gen_wine_bridge.py'),
)

if host_machine.system() == 'darwin'
  subdir('src/dxca')
  subdir('src/winedxca/unix')
  if not meson.is_cross_build()
    subdir('src/tools')
  endif
  if get_option('build_tests') and not meson.is_cross_build()
    subdir('tests')
  endif
elif host_machine.system() == 'windows'
  subdir('src/winedxca/pe')
  subdir('src/avrt')
  subdir('src/asio')
  subdir('src/openal')
  subdir('src/dsound')
  subdir('src/wasapi')
  subdir('src/xaudio2')
  subdir('src/dmusic')
  subdir('src/xact')
  subdir('src/sapi')
  if get_option('build_tests')
    subdir('tests')
  endif
endif
