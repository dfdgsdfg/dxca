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

pcm_oracle_exe = executable(
  'dxca-pcm-oracle-spec',
  files('dsp/pcm_oracle_spec.cpp'),
  include_directories: [
    dxca_inc,
    include_directories('support'),
    include_directories('../../src'),
  ],
  link_with: [dxca_dsp_rt_lib],
)

test(
  'dxca-pcm-oracle-spec',
  pcm_oracle_exe,
  suite: 'dsp',
)

rt_guard_exe = executable(
  'dxca-rt-guard-spec',
  files('rt/rt_guard_spec.cpp'),
  include_directories: [dxca_inc, include_directories('../../src')],
  link_with: [dxca_dsp_rt_lib, dxca_rt_guard_lib],
)

test(
  'dxca-rt-guard-spec',
  rt_guard_exe,
  suite: 'rt',
)

bridge_abi_exe = executable(
  'dxca-bridge-abi-spec',
  [files('bridge/bridge_abi_spec.cpp'), dxca_bridge_codegen],
  include_directories: [dxca_inc, dxca_bridge_gen_inc],
)

test(
  'dxca-bridge-abi-spec',
  bridge_abi_exe,
  suite: 'bridge',
)
