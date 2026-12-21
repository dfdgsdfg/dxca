if host_machine.system() != 'darwin'
  subdir_done()
endif

winedxca_unix_subdir = host_machine.cpu_family() == 'x86_64' ? 'x86_64-unix' : 'aarch64-unix'
winedxca_unix_install_dir = get_option('libdir') / 'wine' / winedxca_unix_subdir

winedxca_unix_module = shared_library(
  'winedxca',
  [
    files('winedxca_unix.cpp'),
    dxca_bridge_codegen[0],
    dxca_bridge_codegen[2],
  ],
  name_prefix: '',
  name_suffix: 'so',
  include_directories: [
    dxca_inc,
    dxca_bridge_gen_inc,
    include_directories('..'),
    include_directories('../..'),
  ],
  link_whole: [
    dxca_runtime_lib,
    dxca_tts_lib,
    dxca_dsp_rt_lib,
    dxca_trace_rt_lib,
  ],
  dependencies: [
    dxca_apple_audio_dep,
    dxca_apple_tts_dep,
  ],
  cpp_args: ['-DWINE_UNIX_LIB=1'],
  link_args: ['-Wl,-install_name,@rpath/winedxca.so'],
  install_rpath: '@loader_path/',
  install: true,
  install_dir: winedxca_unix_install_dir,
)
