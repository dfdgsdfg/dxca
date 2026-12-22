if host_machine.system() != 'darwin' or meson.is_cross_build()
  subdir_done()
endif

dxca_mon_exe = executable(
  'dxca-mon',
  files('dxca_mon.cpp'),
  include_directories: [dxca_inc, dxca_runtime_root_inc],
  install: true,
)
