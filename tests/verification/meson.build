core_lean_diff_exe = executable(
  'dxca-core-lean-differential-spec',
  files(
    'property/lean_oracle_client.cpp',
    'property/lean_diff_core_runtime.cpp',
    'property/lean_diff_frontends.cpp',
    'property/lean_diff_binary_mutations.cpp',
    'property/lean_diff_semantic_and_x3d.cpp',
    'property/core_lean_differential_spec.cpp',
  ),
  include_directories: [
    dxca_inc,
    include_directories('../../src'),
    include_directories('property'),
  ],
  link_with: [dxca_protocol_rt_lib, dxca_trace_rt_lib, dxca_dsp_rt_lib, dxca_auhal_capture_ioproc_rt_lib],
  dependencies: [dxca_apple_audio_dep],
)

test(
  'dxca-core-lean-differential-spec',
  core_lean_diff_exe,
  args: [
    join_paths(
      meson.project_source_root(),
      'formal',
      'lean',
      '.lake',
      'build',
      'bin',
      'dxca-core-lean-oracle',
    ),
  ],
  suite: ['lean', 'verification', 'cpu'],
)

dsp_diff_exe = executable(
  'dxca-dsp-differential-spec',
  files('property/dsp_differential_spec.cpp'),
  include_directories: [
    dxca_inc,
    include_directories('../native/support'),
    include_directories('../../src'),
  ],
  link_with: [dxca_dsp_rt_lib, dxca_rt_guard_lib],
)

test(
  'dxca-dsp-differential-spec',
  dsp_diff_exe,
  suite: ['dsp', 'rt', 'verification', 'cpu'],
)

semantic_lowering_exe = executable(
  'dxca-semantic-lowering-spec',
  files('property/semantic_lowering_spec.cpp'),
  include_directories: [
    dxca_inc,
    include_directories('../native/support'),
    include_directories('../../src'),
  ],
  link_with: [dxca_dsp_rt_lib, dxca_rt_guard_lib],
)

test(
  'dxca-semantic-lowering-spec',
  semantic_lowering_exe,
  suite: ['dsp', 'rt', 'verification', 'cpu'],
)

parser_adv_exe = executable(
  'dxca-parser-adversarial-spec',
  files('fuzz/parser_adversarial_spec.cpp'),
  include_directories: [
    dxca_inc,
    include_directories('../native/support'),
    include_directories('../../src'),
    include_directories('fuzz'),
  ],
  link_with: [dxca_dsp_rt_lib, dxca_protocol_rt_lib],
)

test(
  'dxca-parser-adversarial-spec',
  parser_adv_exe,
  suite: ['fuzz', 'verification', 'cpu'],
)

dxca_runtime_hunt_exe = executable(
  'dxca-runtime-hunt',
  files('hunt/runtime_hunt_driver.cpp'),
  include_directories: [
    dxca_inc,
    include_directories('../../src'),
  ],
  link_with: [dxca_runtime_lib, dxca_dsp_rt_lib, dxca_rt_guard_lib],
)

domain_stateful_pbt_exe = executable(
  'dxca-domain-stateful-pbt-spec',
  files('property/domain_stateful_pbt_spec.cpp'),
  include_directories: [
    dxca_inc,
    include_directories('../native/support'),
    include_directories('../../src'),
    include_directories('fuzz'),
  ],
  link_with: [dxca_runtime_lib, dxca_tts_lib, dxca_dsp_rt_lib, dxca_protocol_rt_lib, dxca_rt_guard_lib],
  dependencies: [dxca_apple_audio_dep],
)

test(
  'dxca-domain-stateful-pbt-spec',
  domain_stateful_pbt_exe,
  suite: ['verification', 'property', 'cpu'],
)
