project(
  'dxca',
  ['cpp', 'c'],
  version: '0.1.0',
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
if get_option('dxca_werror')
  add_project_arguments(['-Werror'], language: ['c', 'cpp'])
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
  dxca_libcpp_hardening_args = ['-U_LIBCPP_HARDENING_MODE', '-D_LIBCPP_HARDENING_MODE=_LIBCPP_HARDENING_MODE_FAST']
elif dxca_hardening_mode == 'extensive'
  dxca_libcpp_hardening_args = ['-U_LIBCPP_HARDENING_MODE', '-D_LIBCPP_HARDENING_MODE=_LIBCPP_HARDENING_MODE_EXTENSIVE']
elif dxca_hardening_mode == 'debug'
  dxca_libcpp_hardening_args = ['-U_LIBCPP_HARDENING_MODE', '-D_LIBCPP_HARDENING_MODE=_LIBCPP_HARDENING_MODE_DEBUG']
endif

if dxca_libcpp_hardening_args.length() > 0
  add_project_arguments(dxca_libcpp_hardening_args, language: 'cpp')
endif

dxca_inc = include_directories('include')

python3 = find_program(
  join_paths(meson.project_source_root(), 'scripts', 'run_python.sh'),
  required: true,
)

if host_machine.system() == 'darwin' and not meson.is_cross_build() and get_option('build_tests')
  test(
    'dxca-specs-hygiene-audit',
    python3,
    args: [
      join_paths(meson.project_source_root(), 'scripts', 'check', 'audit_specs_hygiene.py'),
      '--strict-gaps',
    ],
    suite: 'audit',
  )
  subdir('tests/native')
endif
