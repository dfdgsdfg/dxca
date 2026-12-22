project(
  'dxca',
  ['cpp', 'c'],
  version: '0.1.2',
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

if host_machine.system() == 'windows' and get_option('dxca_perfetto')
  error('Perfetto is private to the unix provider; PE SDK linkage is forbidden.')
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
  dxca_libcpp_hardening_args = [
    '-U_LIBCPP_HARDENING_MODE',
    '-D_LIBCPP_HARDENING_MODE=_LIBCPP_HARDENING_MODE_FAST',
  ]
elif dxca_hardening_mode == 'extensive'
  dxca_libcpp_hardening_args = [
    '-U_LIBCPP_HARDENING_MODE',
    '-D_LIBCPP_HARDENING_MODE=_LIBCPP_HARDENING_MODE_EXTENSIVE',
  ]
elif dxca_hardening_mode == 'debug'
  dxca_libcpp_hardening_args = [
    '-U_LIBCPP_HARDENING_MODE',
    '-D_LIBCPP_HARDENING_MODE=_LIBCPP_HARDENING_MODE_DEBUG',
  ]
endif

if dxca_libcpp_hardening_args.length() > 0
  add_project_arguments(dxca_libcpp_hardening_args, language: 'cpp')
endif

dxca_inc = include_directories('include')
dxca_src_inc = include_directories('src')
dxca_winedxca_inc = include_directories('src/winedxca')
dxca_winedxca_pe_inc = include_directories('src/winedxca/pe')
dxca_openal_inc = include_directories('src/openal')
dxca_test_support_inc = include_directories('tests/native/support')
dxca_bridge_gen_inc = include_directories('.')

python3 = find_program(
  join_paths(meson.project_source_root(), 'scripts', 'run_python.sh'),
  required: true,
)

dxca_bridge_codegen = custom_target(
  'dxca_wine_bridge_codegen',
  input: files(
    'include/dxca/shared_planes.h',
    'include/dxca/audio_c.h',
    'src/winedxca/winedxca_bridge_args.h',
  ),
  output: [
    'dxca_bridge_ops.generated.h',
    'dxca_bridge_table.generated.h',
    'dxca_wine_unix_entries.generated.h',
    'dxca_wine_pe_dispatch.generated.h',
  ],
  command: [
    python3,
    files('scripts/codegen/gen_wine_bridge.py'),
    '--schema-header', '@INPUT0@',
    '--schema-header', '@INPUT1@',
    '--args-header', '@INPUT2@',
    '--ops-header', '@OUTPUT0@',
    '--table-header', '@OUTPUT1@',
    '--unix-entries-header', '@OUTPUT2@',
    '--pe-dispatch-header', '@OUTPUT3@',
  ],
  depend_files: files('scripts/codegen/gen_wine_bridge.py'),
)

if host_machine.system() == 'darwin'
  add_languages('objcpp', native: false, required: true)
  dxca_apple_audio_dep = dependency('appleframeworks', modules: ['CoreAudio', 'AudioToolbox', 'CoreFoundation', 'CoreMIDI'])
  dxca_apple_tts_dep = dependency('appleframeworks', modules: ['AVFAudio', 'Foundation', 'CoreMotion'])

  dxca_dsp_rt_lib = static_library(
    'dxca_dsp_rt',
    files(
      'src/dxca/dsp/rt_kernel_stub.cpp',
      'src/dxca/dsp/pcm_decode.cpp',
      'src/dxca/dsp/efx_dsp_rt.cpp',
      'src/dxca/dsp/mixer_rt.cpp',
      'src/dxca/dsp/hrtf_hrir.cpp',
    ),
    include_directories: [dxca_inc, dxca_src_inc],
    cpp_args: ['-fno-exceptions', '-fno-rtti'],
  )

  dxca_protocol_rt_lib = static_library(
    'dxca_protocol_rt',
    files(
      'src/dxca/protocol/control_ring_state.cpp',
      'src/dxca/protocol/frontend_protocol_state.cpp',
    ),
    include_directories: [dxca_inc, dxca_src_inc],
    cpp_args: ['-fno-exceptions', '-fno-rtti'],
  )

  dxca_trace_rt_lib = static_library(
    'dxca_trace_rt',
    files('src/dxca/tracing/rt_trace_ring.cpp'),
    include_directories: [dxca_inc, dxca_src_inc],
    cpp_args: ['-fno-exceptions', '-fno-rtti'],
  )

  dxca_auhal_ioproc_rt_lib = static_library(
    'dxca_auhal_ioproc_rt',
    files('src/dxca/coreaudio/auhal_ioproc_rt.cpp'),
    include_directories: [dxca_inc, dxca_src_inc],
    cpp_args: ['-fno-exceptions', '-fno-rtti'],
    dependencies: [dxca_apple_audio_dep],
  )

  dxca_auhal_capture_ioproc_rt_lib = static_library(
    'dxca_auhal_capture_ioproc_rt',
    files('src/dxca/coreaudio/auhal_capture_ioproc_rt.cpp'),
    include_directories: [dxca_inc, dxca_src_inc],
    cpp_args: ['-fno-exceptions', '-fno-rtti'],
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
    files('src/dxca/tracing/trace_drain.cpp'),
    include_directories: [dxca_inc],
    cpp_args: dxca_trace_drain_cpp_args,
    dependencies: dxca_trace_drain_deps,
  )

  dxca_metrics_lib = static_library(
    'dxca_metrics',
    files('src/dxca/perf/metrics_table.cpp'),
    include_directories: [dxca_inc],
  )

  dxca_runtime_lib = static_library(
    'dxca_runtime',
    files(
      'src/dxca/coreaudio/auhal_output.cpp',
      'src/dxca/coreaudio/auhal_capture.cpp',
      'src/dxca/coreaudio/coremidi_input.cpp',
      'src/dxca/coreaudio/coremidi_output.cpp',
      'src/dxca/coreaudio/dlssynth_midi.cpp',
      'src/dxca/coreaudio/head_tracker_coremotion.mm',
      'src/dxca/runtime/audio_session_telemetry.cpp',
      'src/dxca/runtime/audio_session_control.cpp',
      'src/dxca/runtime/audio_session.cpp',
    ),
    include_directories: [dxca_inc, dxca_src_inc],
    objcpp_args: ['-std=c++23', '-fobjc-arc', '-Werror'],
    link_with: [dxca_dsp_rt_lib, dxca_trace_rt_lib, dxca_auhal_ioproc_rt_lib, dxca_auhal_capture_ioproc_rt_lib],
    dependencies: [dxca_apple_audio_dep, dxca_apple_tts_dep],
  )

  dxca_tts_lib = static_library(
    'dxca_tts',
    files(
      'src/dxca/coreaudio/macos_tts.cpp',
      'src/dxca/coreaudio/macos_tts_avspeech.mm',
    ),
    include_directories: [dxca_inc, dxca_src_inc],
    objcpp_args: ['-std=c++23', '-fobjc-arc', '-Werror'],
    dependencies: [dxca_apple_tts_dep],
  )

  subdir('src/winedxca/unix')

  if not meson.is_cross_build()
    dxca_mon_exe = executable(
      'dxca-mon',
      files('src/tools/dxca_mon.cpp'),
      include_directories: [dxca_inc, dxca_src_inc],
      install: true,
    )
  endif

  if get_option('build_tests') and not meson.is_cross_build()
    dxca_rt_guard_lib = static_library(
      'dxca_rt_guard',
      files('src/dxca/rt_guard.cpp'),
      include_directories: [dxca_inc],
      cpp_args: ['-DDXCA_RT_ALLOC_GUARD=1', '-fno-exceptions', '-fno-rtti'],
    )
    test(
      'dxca-specs-hygiene-audit',
      python3,
      args: [
        join_paths(meson.project_source_root(), 'scripts', 'check', 'audit_specs_hygiene.py'),
        '--strict-gaps',
      ],
      suite: ['specs', 'audits'],
    )
    test(
      'dxca-code-style-audit',
      python3,
      args: [
        join_paths(meson.project_source_root(), 'scripts', 'check', 'audit_code_style.py'),
      ],
      suite: ['style', 'audits'],
    )
    test(
      'dxca-test-audit-code-style',
      python3,
      args: [
        join_paths(meson.project_source_root(), 'tests', 'native', 'scripts', 'test_audit_code_style.py'),
      ],
      suite: ['style', 'scripts', 'audits'],
    )
    test(
      'dxca-pe-boundary-audit',
      python3,
      args: [
        join_paths(meson.project_source_root(), 'scripts', 'check', 'audit_pe_boundary.py'),
      ],
      suite: ['boundary', 'audits'],
    )
    test(
      'dxca-pe-exports-audit',
      python3,
      args: [
        join_paths(meson.project_source_root(), 'scripts', 'check', 'audit_pe_exports.py'),
      ],
      suite: ['boundary', 'audits'],
    )
    test(
      'dxca-audioprobe-pe-spec',
      python3,
      args: [
        join_paths(meson.project_source_root(), 'tests', 'native', 'scripts', 'test_probe_pe_audio.py'),
      ],
      suite: ['scripts', 'audits'],
    )
    test(
      'dxca-audiotrace-spec',
      python3,
      args: [
        join_paths(meson.project_source_root(), 'tests', 'native', 'scripts', 'test_analyze_audiotrace.py'),
      ],
      suite: ['scripts', 'audits'],
    )
    test(
      'dxca-experiments-catalogue-check',
      python3,
      args: [
        join_paths(meson.project_source_root(), 'scripts', 'run_apps', 'run_experiment.py'),
        '--check-catalogue',
      ],
      suite: ['scripts', 'audits'],
    )
    test(
      'dxca-test-run-experiment',
      python3,
      args: [
        join_paths(meson.project_source_root(), 'tests', 'native', 'scripts', 'test_run_experiment.py'),
      ],
      suite: ['scripts', 'audits'],
    )
    test(
      'dxca-test-packaging',
      python3,
      args: [
        join_paths(meson.project_source_root(), 'tests', 'native', 'scripts', 'test_packaging.py'),
      ],
      suite: ['scripts', 'audits'],
    )
    test(
      'dxca-tts-bridge-spec',
      python3,
      args: [
        join_paths(meson.project_source_root(), 'tests', 'native', 'scripts', 'test_dxca_tts_bridge.py'),
      ],
      suite: ['scripts', 'sapi', 'audits'],
    )
    test(
      'dxca-headtrack-bridge-spec',
      python3,
      args: [
        join_paths(meson.project_source_root(), 'tests', 'native', 'scripts', 'test_dxca_headtrack_bridge.py'),
      ],
      suite: ['scripts', 'audits'],
    )
    test(
      'dxca-install-name-audit-arm64',
      python3,
      args: [
        join_paths(meson.project_source_root(), 'scripts', 'check', 'audit_winedxca_install_names.py'),
        '--target',
        join_paths(meson.project_source_root(), 'build-arm64-builtin', 'src', 'winedxca', 'unix', 'winedxca.so'),
        '--allow-missing',
      ],
      suite: ['scripts', 'audits'],
    )
    test(
      'dxca-install-name-audit-x86_64',
      python3,
      args: [
        join_paths(meson.project_source_root(), 'scripts', 'check', 'audit_winedxca_install_names.py'),
        '--target',
        join_paths(meson.project_source_root(), 'build-x86_64-builtin', 'src', 'winedxca', 'unix', 'winedxca.so'),
        '--allow-missing',
      ],
      suite: ['scripts', 'audits'],
    )
    test(
      'dxca-ephyra-manifest-check',
      python3,
      args: [
        join_paths(meson.project_source_root(), 'scripts', 'check', 'check_ephyra_manifest.py'),
      ],
      suite: ['ephyra', 'audits'],
    )
    test(
      'dxca-perf-counter-table-audit',
      python3,
      args: [
        join_paths(meson.project_source_root(), 'scripts', 'check', 'audit_perf_counter_table.py'),
      ],
      suite: ['observability', 'audits'],
    )
    test(
      'dxca-rt-symbols-audit',
      python3,
      args: [
        join_paths(meson.project_source_root(), 'scripts', 'check', 'audit_rt_symbols.py'),
        '--target',
        dxca_dsp_rt_lib.full_path(),
        '--target',
        dxca_protocol_rt_lib.full_path(),
        '--target',
        dxca_trace_rt_lib.full_path(),
        '--target',
        dxca_auhal_ioproc_rt_lib.full_path(),
        '--target',
        dxca_auhal_capture_ioproc_rt_lib.full_path(),
        '--require-symbol',
        '_dxcaAudioHalRenderCallback',
        '--require-symbol',
        '_dxcaAudioHalInputCallback',
      ],
      depends: [
        dxca_dsp_rt_lib,
        dxca_protocol_rt_lib,
        dxca_trace_rt_lib,
        dxca_auhal_ioproc_rt_lib,
        dxca_auhal_capture_ioproc_rt_lib,
      ],
      suite: ['rt', 'audits'],
    )
    test(
      'dxca-python-env-audit',
      find_program('bash'),
      args: [
        join_paths(meson.project_source_root(), 'scripts', 'run_python.sh'),
        join_paths(meson.project_source_root(), 'scripts', 'check', 'audit_python_environment.py'),
      ],
      suite: ['scripts', 'audits'],
    )
    test(
      'dxca-tla-table-check',
      python3,
      args: [
        join_paths(meson.project_source_root(), 'scripts', 'codegen', 'gen_tla_transition_table.py'),
        '--check',
      ],
      suite: ['tla', 'verification'],
    )
    test(
      'dxca-tla-inventory-audit',
      find_program('bash'),
      args: [
        join_paths(meson.project_source_root(), 'scripts', 'check', 'verify_tla.sh'),
        '--inventory-only',
      ],
      suite: ['tla', 'verification'],
    )
    test(
      'dxca-tla-binding-self-test',
      python3,
      args: [
        join_paths(meson.project_source_root(), 'scripts', 'check', 'verify_tla_prop_binding.py'),
        '--offline-traces',
        '--allow-missing-lib',
        '--allow-missing-lean',
      ],
      suite: ['tla', 'lean', 'verification'],
    )
    test(
      'dxca-verify-lean-core',
      find_program('bash'),
      args: [
        join_paths(meson.project_source_root(), 'scripts', 'check', 'verify_lean_core.sh'),
      ],
      suite: ['lean', 'verification'],
      timeout: 120,
    )
    test(
      'dxca-lean-tables-check',
      find_program('bash'),
      args: [
        join_paths(meson.project_source_root(), 'formal', 'generator', 'gen_lean_tables.sh'),
        '--check',
      ],
      suite: ['lean', 'verification', 'audits'],
      timeout: 120,
    )
    test(
      'dxca-formal-binding-audit',
      python3,
      args: [
        join_paths(meson.project_source_root(), 'scripts', 'check', 'check_formal_bindings.py'),
      ],
      suite: ['lean', 'tla', 'verification', 'audits'],
    )
    test(
      'dxca-libfuzzer-smoke',
      find_program('bash'),
      args: [
        join_paths(meson.project_source_root(), 'scripts', 'check', 'run_libfuzzer_smoke.sh'),
      ],
      suite: ['fuzz', 'verification'],
      timeout: 120,
    )
    test(
      'dxca-genmc-smoke',
      find_program('bash'),
      args: [
        join_paths(meson.project_source_root(), 'tests', 'verification', 'genmc', 'run_genmc.sh'),
      ],
      suite: ['genmc', 'verification'],
      timeout: 60,
    )
    subdir('tests/native')
    subdir('tests/verification')
    test(
      'dxca-test-hunt-temporal',
      python3,
      args: [
        join_paths(meson.project_source_root(), 'tests', 'native', 'scripts', 'test_hunt_temporal.py'),
        dxca_runtime_hunt_exe.full_path(),
      ],
      depends: [dxca_runtime_hunt_exe],
      suite: ['scripts', 'audits'],
    )
    test(
      'dxca-test-hunt-ephyra',
      python3,
      args: [
        join_paths(meson.project_source_root(), 'tests', 'native', 'scripts', 'test_hunt_ephyra.py'),
      ],
      suite: ['scripts', 'ephyra', 'audits'],
    )
    test(
      'dxca-harness-manifest-check',
      python3,
      args: [
        join_paths(meson.project_source_root(), 'scripts', 'check', 'check_harness_manifest.py'),
      ],
      suite: ['scripts', 'audits'],
    )
    test(
      'dxca-dsound-conformance-manifest-check',
      python3,
      args: [
        join_paths(meson.project_source_root(), 'scripts', 'run_suites', 'run_dsound_conformance.py'),
        '--check-manifest',
      ],
      suite: ['dsound', 'scripts', 'audits'],
    )
    if get_option('dxca_ephyra')
      subdir('tests/verification/fuzz')
    endif
  endif
elif host_machine.system() == 'windows'
  subdir('src/winedxca/pe')
  subdir('src/avrt')
  subdir('src/asio')
  subdir('src/openal')
  subdir('src/dsound')
  subdir('src/wasapi')
  subdir('src/xaudio2')
  subdir('src/dmusic')
  subdir('src/xact')
  subdir('src/sapi')
  if get_option('build_tests')
    subdir('tests/integration')
    subdir('tests/conformance/dsound')
  endif
endif
