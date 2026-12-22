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
  'dxca-clang-format-audit',
  python3,
  args: [
    join_paths(meson.project_source_root(), 'scripts', 'check', 'audit_clang_format.py'),
    '--all',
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
  is_parallel: false,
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
    '--require-symbol',
    '_dxcaAudioSessionRtRenderTrampoline',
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
test(
  'dxca-static-safety-gates-spec',
  python3,
  args: [
    join_paths(meson.project_source_root(), 'tests', 'native', 'scripts', 'test_static_safety_gates.py'),
  ],
  suite: ['rt', 'scripts', 'audits'],
)
