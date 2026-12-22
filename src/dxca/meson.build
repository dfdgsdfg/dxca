if host_machine.system() != 'darwin'
  subdir_done()
endif

add_languages('objcpp', native: false, required: true)
add_project_arguments(
  meson.get_compiler('objcpp').get_supported_arguments(['-Wthread-safety', '-Wthread-safety-beta']),
  language: 'objcpp',
)
if dxca_libcpp_hardening_args.length() > 0
  add_project_arguments(dxca_libcpp_hardening_args, language: 'objcpp')
endif
if get_option('b_sanitize') != 'none'
  add_project_arguments(
    meson.get_compiler('objcpp').get_supported_arguments(['-fno-sanitize-recover=all']),
    language: 'objcpp',
  )
endif
dxca_rt_effect_args = meson.get_compiler('cpp').get_supported_arguments(['-Wfunction-effects'])
dxca_apple_audio_dep = dependency('appleframeworks', modules: ['CoreAudio', 'AudioToolbox', 'CoreFoundation', 'CoreMIDI'])
dxca_apple_tts_dep = dependency('appleframeworks', modules: ['AVFAudio', 'Foundation', 'CoreMotion'])

dxca_dsp_rt_lib = static_library(
  'dxca_dsp_rt',
  files(
    'dsp/rt_kernel_stub.cpp',
    'dsp/pcm_decode.cpp',
    'dsp/efx_dsp_rt.cpp',
    'dsp/mixer_rt.cpp',
    'dsp/hrtf_hrir.cpp',
  ),
  include_directories: [dxca_inc, dxca_runtime_root_inc],
  cpp_args: ['-fno-exceptions', '-fno-rtti'] + dxca_rt_effect_args,
)

dxca_protocol_rt_lib = static_library(
  'dxca_protocol_rt',
  files(
    'protocol/control_ring_state.cpp',
    'protocol/frontend_protocol_state.cpp',
  ),
  include_directories: [dxca_inc, dxca_runtime_root_inc],
  cpp_args: ['-fno-exceptions', '-fno-rtti'] + dxca_rt_effect_args,
)

dxca_trace_rt_lib = static_library(
  'dxca_trace_rt',
  files('tracing/rt_trace_ring.cpp'),
  include_directories: [dxca_inc, dxca_runtime_root_inc],
  cpp_args: ['-fno-exceptions', '-fno-rtti'] + dxca_rt_effect_args,
)

dxca_auhal_ioproc_rt_lib = static_library(
  'dxca_auhal_ioproc_rt',
  files(
    'coreaudio/auhal_ioproc_rt.cpp',
    'runtime/audio_session_rt.cpp',
  ),
  include_directories: [dxca_inc, dxca_runtime_root_inc],
  cpp_args: ['-fno-exceptions', '-fno-rtti'] + dxca_rt_effect_args,
  dependencies: [dxca_apple_audio_dep],
)

dxca_auhal_capture_ioproc_rt_lib = static_library(
  'dxca_auhal_capture_ioproc_rt',
  files('coreaudio/auhal_capture_ioproc_rt.cpp'),
  include_directories: [dxca_inc, dxca_runtime_root_inc],
  cpp_args: ['-fno-exceptions', '-fno-rtti'] + dxca_rt_effect_args,
  dependencies: [dxca_apple_audio_dep],
)

dxca_trace_drain_deps = []
dxca_trace_drain_cpp_args = []
if get_option('dxca_perfetto')
  dxca_trace_drain_deps += [dependency('perfetto', required: true)]
  dxca_trace_drain_cpp_args += ['-DDXCA_ENABLE_PERFETTO=1']
endif

dxca_trace_drain_lib = static_library(
  'dxca_trace_drain',
  files('tracing/trace_drain.cpp'),
  include_directories: [dxca_inc],
  cpp_args: dxca_trace_drain_cpp_args,
  dependencies: dxca_trace_drain_deps,
)

dxca_metrics_lib = static_library(
  'dxca_metrics',
  files('perf/metrics_table.cpp'),
  include_directories: [dxca_inc],
)

dxca_runtime_lib = static_library(
  'dxca_runtime',
  files(
    'coreaudio/auhal_output.cpp',
    'coreaudio/auhal_capture.cpp',
    'coreaudio/coremidi_input.cpp',
    'coreaudio/coremidi_output.cpp',
    'coreaudio/dlssynth_midi.cpp',
    'coreaudio/head_tracker_coremotion.mm',
    'coreaudio/mach_thread_qos.cpp',
    'runtime/audio_session_telemetry.cpp',
    'runtime/audio_session_control.cpp',
    'runtime/audio_session.cpp',
  ),
  include_directories: [dxca_inc, dxca_runtime_root_inc],
  cpp_args: dxca_rt_effect_args,
  objcpp_args: ['-std=c++23', '-fobjc-arc', '-Werror'],
  link_with: [dxca_dsp_rt_lib, dxca_trace_rt_lib, dxca_auhal_ioproc_rt_lib, dxca_auhal_capture_ioproc_rt_lib],
  dependencies: [dxca_apple_audio_dep, dxca_apple_tts_dep],
)

dxca_tts_lib = static_library(
  'dxca_tts',
  files(
    'coreaudio/macos_tts.cpp',
    'coreaudio/macos_tts_avspeech.mm',
  ),
  include_directories: [dxca_inc, dxca_runtime_root_inc],
  cpp_args: dxca_rt_effect_args,
  objcpp_args: ['-std=c++23', '-fobjc-arc', '-Werror'],
  dependencies: [dxca_apple_tts_dep],
)

if get_option('build_tests') and not meson.is_cross_build()
  dxca_rt_guard_lib = static_library(
    'dxca_rt_guard',
    files('rt_guard.cpp'),
    include_directories: [dxca_inc],
    cpp_args: ['-DDXCA_RT_ALLOC_GUARD=1', '-fno-exceptions', '-fno-rtti'],
  )
endif
