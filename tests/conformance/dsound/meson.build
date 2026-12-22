if host_machine.system() != 'windows'
  subdir_done()
endif

executable(
  'dsound_conformance_x86',
  files('dsound_conformance_x86.cpp'),
  include_directories: [
    dxca_inc,
    dxca_winedxca_pe_inc,
  ],
  dependencies: [dxca_dsound_pe_dep, dxca_winedxca_pe_dep],
  cpp_args: dxca_pe_builtin_cpp_args,
  link_args: ['-fno-exceptions', '-fno-rtti', '-static-libgcc', '-static-libstdc++'],
)
