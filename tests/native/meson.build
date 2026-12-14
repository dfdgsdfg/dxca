smoke_exe = executable(
  'dxca-smoke',
  files('smoke_spec.cpp'),
  include_directories: [dxca_inc],
)

test(
  'dxca-smoke',
  smoke_exe,
  suite: 'smoke',
)
