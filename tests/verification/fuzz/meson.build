ephyra_protocol_lib = shared_library(
  'dxca_ephyra_protocol',
  files('protocol_abi.cpp'),
  include_directories: [dxca_inc, include_directories('../../../src')],
  link_with: [dxca_protocol_rt_lib],
)

ephyra_smoke_exe = executable(
  'dxca-ephyra-protocol-smoke',
  files('protocol_smoke.cpp'),
  include_directories: [include_directories('.')],
  link_with: [ephyra_protocol_lib],
)

test(
  'dxca-ephyra-protocol-smoke',
  ephyra_smoke_exe,
  suite: ['ephyra', 'cpu'],
)
