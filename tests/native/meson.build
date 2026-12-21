smoke_exe = executable(
  'dxca-smoke',
  files('smoke_spec.cpp'),
  include_directories: [dxca_inc],
)

test(
  'dxca-smoke',
  smoke_exe,
  suite: ['smoke', 'cpu'],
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
  suite: ['dsp', 'cpu'],
)

mixer_rt_exe = executable(
  'dxca-mixer-rt-spec',
  files('dsp/mixer_rt_spec.cpp'),
  include_directories: [
    dxca_inc,
    include_directories('support'),
    include_directories('../../src'),
  ],
  link_with: [dxca_dsp_rt_lib, dxca_rt_guard_lib],
)

test(
  'dxca-mixer-rt-spec',
  mixer_rt_exe,
  suite: ['dsp', 'cpu'],
)

mixer_efx_prop_exe = executable(
  'dxca-mixer-efx-prop-spec',
  files('dsp/mixer_efx_prop_spec.cpp'),
  include_directories: [
    dxca_inc,
    include_directories('support'),
    include_directories('../../src'),
  ],
  link_with: [dxca_dsp_rt_lib, dxca_rt_guard_lib],
)

test(
  'dxca-mixer-efx-prop-spec',
  mixer_efx_prop_exe,
  suite: ['dsp', 'rt', 'cpu'],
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
  suite: ['rt', 'cpu'],
)

bridge_abi_exe = executable(
  'dxca-bridge-abi-spec',
  [files('bridge/bridge_abi_spec.cpp'), dxca_bridge_codegen],
  include_directories: [
    dxca_inc,
    dxca_bridge_gen_inc,
    include_directories('../../src/winedxca'),
  ],
)

test(
  'dxca-bridge-abi-spec',
  bridge_abi_exe,
  suite: ['bridge', 'cpu'],
)

control_ring_prop_exe = executable(
  'dxca-control-ring-prop-spec',
  files('bridge/control_ring_prop_spec.cpp'),
  include_directories: [
    dxca_inc,
    include_directories('support'),
    include_directories('../../src'),
  ],
  link_with: [dxca_protocol_rt_lib],
)

test(
  'dxca-control-ring-prop-spec',
  control_ring_prop_exe,
  suite: ['bridge', 'cpu'],
)

core_lean_diff_exe = executable(
  'dxca-core-lean-differential-spec',
  files('../verification/property/core_lean_differential_spec.cpp'),
  include_directories: [
    dxca_inc,
    include_directories('../../src'),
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
  files('../verification/property/dsp_differential_spec.cpp'),
  include_directories: [
    dxca_inc,
    include_directories('support'),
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
  files('../verification/property/semantic_lowering_spec.cpp'),
  include_directories: [
    dxca_inc,
    include_directories('support'),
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
  files('../verification/fuzz/parser_adversarial_spec.cpp'),
  include_directories: [
    dxca_inc,
    include_directories('support'),
    include_directories('../../src'),
    include_directories('../verification/fuzz'),
  ],
  link_with: [dxca_dsp_rt_lib, dxca_protocol_rt_lib],
)

test(
  'dxca-parser-adversarial-spec',
  parser_adv_exe,
  suite: ['fuzz', 'verification', 'cpu'],
)

trace_sink_exe = executable(
  'dxca-trace-sink-spec',
  files('observability/trace_sink_spec.cpp'),
  include_directories: [dxca_inc],
  link_with: [dxca_trace_rt_lib, dxca_trace_drain_lib, dxca_rt_guard_lib, dxca_metrics_lib],
)

test(
  'dxca-trace-sink-spec',
  trace_sink_exe,
  suite: ['observability', 'cpu'],
)

live_status_exe = executable(
  'dxca-live-status-spec',
  files('observability/live_status_spec.cpp'),
  include_directories: [dxca_inc],
)

test(
  'dxca-live-status-spec',
  live_status_exe,
  args: [dxca_mon_exe.full_path()],
  depends: [dxca_mon_exe],
  suite: ['observability', 'cpu'],
)

audio_session_exe = executable(
  'dxca-audio-session-spec',
  files('runtime/audio_session_spec.cpp'),
  include_directories: [dxca_inc, include_directories('../../src')],
  link_with: [dxca_runtime_lib, dxca_dsp_rt_lib, dxca_rt_guard_lib],
)

test(
  'dxca-audio-session-spec',
  audio_session_exe,
  suite: ['runtime', 'cpu'],
)

dsound_core_exe = executable(
  'dxca-dsound-core-spec',
  files('dsound/dsound_core_spec.cpp'),
  include_directories: [
    dxca_inc,
    include_directories('support'),
    include_directories('../../src'),
  ],
)

test(
  'dxca-dsound-core-spec',
  dsound_core_exe,
  suite: ['dsound', 'cpu'],
)

openal_core_exe = executable(
  'dxca-openal-core-spec',
  files('openal/openal_core_spec.cpp'),
  include_directories: [
    dxca_inc,
    include_directories('support'),
    include_directories('../../src'),
  ],
)

test(
  'dxca-openal-core-spec',
  openal_core_exe,
  suite: ['openal', 'cpu'],
)

wasapi_core_exe = executable(
  'dxca-wasapi-core-spec',
  files('wasapi/wasapi_core_spec.cpp'),
  include_directories: [
    dxca_inc,
    include_directories('support'),
    include_directories('../../src'),
  ],
)

test(
  'dxca-wasapi-core-spec',
  wasapi_core_exe,
  suite: ['wasapi', 'cpu'],
)

dlssynth_midi_exe = executable(
  'dxca-dlssynth-midi-spec',
  files('midi/dlssynth_midi_spec.cpp'),
  include_directories: [
    dxca_inc,
    include_directories('../../src'),
  ],
  link_with: [dxca_runtime_lib, dxca_dsp_rt_lib, dxca_trace_rt_lib],
  dependencies: [dxca_apple_audio_dep],
)

test(
  'dxca-dlssynth-midi-spec',
  dlssynth_midi_exe,
  suite: ['midi', 'cpu'],
)

coremidi_in_exe = executable(
  'dxca-coremidi-in-spec',
  files('midi/coremidi_in_spec.cpp'),
  include_directories: [
    dxca_inc,
    include_directories('../../src'),
  ],
  link_with: [dxca_runtime_lib, dxca_dsp_rt_lib, dxca_trace_rt_lib],
  dependencies: [dxca_apple_audio_dep],
)

test(
  'dxca-coremidi-in-spec',
  coremidi_in_exe,
  suite: ['midi', 'cpu'],
)

coremidi_out_exe = executable(
  'dxca-coremidi-out-spec',
  files('midi/coremidi_out_spec.cpp'),
  include_directories: [
    dxca_inc,
    include_directories('../../src'),
  ],
  link_with: [dxca_runtime_lib, dxca_dsp_rt_lib, dxca_trace_rt_lib],
  dependencies: [dxca_apple_audio_dep],
)

test(
  'dxca-coremidi-out-spec',
  coremidi_out_exe,
  suite: ['midi', 'cpu'],
)

frontends_prop_exe = executable(
  'dxca-frontends-prop-spec',
  files('frontends/frontends_prop_spec.cpp'),
  include_directories: [
    dxca_inc,
    include_directories('support'),
    include_directories('../../src'),
  ],
  link_with: [dxca_runtime_lib, dxca_protocol_rt_lib, dxca_dsp_rt_lib, dxca_trace_rt_lib],
  dependencies: [dxca_apple_audio_dep],
)

test(
  'dxca-frontends-prop-spec',
  frontends_prop_exe,
  suite: ['frontends', 'cpu'],
)

asio_core_exe = executable(
  'dxca-asio-core-spec',
  files('asio/asio_core_spec.cpp'),
  include_directories: [
    dxca_inc,
    include_directories('../../src'),
  ],
)

test(
  'dxca-asio-core-spec',
  asio_core_exe,
  suite: ['asio', 'cpu'],
)

xact_core_exe = executable(
  'dxca-xact-core-spec',
  files('xact/xact_core_spec.cpp'),
  include_directories: [
    dxca_inc,
    include_directories('../../src'),
  ],
)

test(
  'dxca-xact-core-spec',
  xact_core_exe,
  suite: ['xact', 'cpu'],
)

dmusic_core_exe = executable(
  'dxca-dmusic-core-spec',
  files('dmusic/dmusic_core_spec.cpp'),
  include_directories: [
    dxca_inc,
    include_directories('../../src'),
  ],
  link_with: [dxca_runtime_lib, dxca_dsp_rt_lib, dxca_trace_rt_lib],
  dependencies: [dxca_apple_audio_dep],
)

test(
  'dxca-dmusic-core-spec',
  dmusic_core_exe,
  suite: ['dmusic', 'cpu'],
)

xaudio2_core_exe = executable(
  'dxca-xaudio2-core-spec',
  files('xaudio2/xaudio2_core_spec.cpp'),
  include_directories: [
    dxca_inc,
    include_directories('support'),
    include_directories('../../src'),
  ],
)

test(
  'dxca-xaudio2-core-spec',
  xaudio2_core_exe,
  suite: ['xaudio2', 'cpu'],
)

avrt_policy_exe = executable(
  'dxca-avrt-policy-spec',
  files('avrt/avrt_policy_spec.cpp'),
  include_directories: [
    dxca_inc,
    include_directories('../../src'),
  ],
)

test(
  'dxca-avrt-policy-spec',
  avrt_policy_exe,
  suite: ['avrt', 'cpu'],
)

config_parser_exe = executable(
  'dxca-config-parser-spec',
  files('config/config_parser_spec.cpp'),
  include_directories: [
    dxca_inc,
    include_directories('../../src'),
  ],
)

test(
  'dxca-config-parser-spec',
  config_parser_exe,
  suite: ['config', 'cpu'],
)

sapi_core_exe = executable(
  'dxca-sapi-core-spec',
  files('sapi/sapi_core_spec.cpp'),
  include_directories: [
    dxca_inc,
    include_directories('../../src'),
  ],
  link_with: [dxca_tts_lib],
  dependencies: [dxca_apple_tts_dep],
)

test(
  'dxca-sapi-core-spec',
  sapi_core_exe,
  suite: ['sapi', 'cpu'],
)

runtime_ring_prop_exe = executable(
  'dxca-runtime-ring-prop-spec',
  files('runtime/runtime_ring_prop_spec.cpp'),
  include_directories: [
    dxca_inc,
    include_directories('support'),
    include_directories('../../src'),
  ],
  link_with: [dxca_runtime_lib, dxca_dsp_rt_lib, dxca_rt_guard_lib],
)

test(
  'dxca-runtime-ring-prop-spec',
  runtime_ring_prop_exe,
  suite: ['runtime', 'bridge', 'cpu'],
)

cop_xrsound_prop_exe = executable(
  'dxca-cop-xrsound-prop-spec',
  files('runtime/cop_xrsound_prop_spec.cpp'),
  include_directories: [
    dxca_inc,
    include_directories('support'),
    include_directories('../../src'),
  ],
  link_with: [dxca_runtime_lib, dxca_dsp_rt_lib, dxca_rt_guard_lib],
)

test(
  'dxca-cop-xrsound-prop-spec',
  cop_xrsound_prop_exe,
  suite: ['runtime', 'dsp', 'cpu'],
)

dxca_runtime_hunt_exe = executable(
  'dxca-runtime-hunt',
  files('../verification/hunt/runtime_hunt_driver.cpp'),
  include_directories: [
    dxca_inc,
    include_directories('../../src'),
  ],
  link_with: [dxca_runtime_lib, dxca_dsp_rt_lib, dxca_rt_guard_lib],
)

dxca_bench_exe = executable(
  'dxca-bench',
  files('bench/dxca_bench.cpp'),
  include_directories: [
    dxca_inc,
    include_directories('../../src'),
  ],
  link_with: [dxca_dsp_rt_lib, dxca_rt_guard_lib],
)

benchmark(
  'dxca-bench',
  dxca_bench_exe,
  suite: ['bench', 'dsp'],
)

test(
  'dxca-bench-gate',
  dxca_bench_exe,
  args: ['--iters', '300'],
  suite: ['bench', 'dsp'],
)

dxca_fuzz_bench_exe = executable(
  'dxca-fuzz-bench',
  files('bench/dxca_fuzz_bench.cpp'),
  include_directories: [
    dxca_inc,
    include_directories('support'),
    include_directories('../../src'),
  ],
  link_with: [dxca_runtime_lib, dxca_dsp_rt_lib, dxca_rt_guard_lib, dxca_trace_rt_lib],
  dependencies: [dxca_apple_audio_dep],
)

benchmark(
  'dxca-fuzz-bench',
  dxca_fuzz_bench_exe,
  suite: ['bench', 'dsp', 'fuzz'],
)

test(
  'dxca-fuzz-bench-gate',
  dxca_fuzz_bench_exe,
  args: ['--cases', '16', '--steps', '32'],
  suite: ['bench', 'dsp', 'fuzz'],
)
