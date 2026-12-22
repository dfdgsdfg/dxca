#!/usr/bin/env python3
"""Unit tests for scripts/check/audit_code_style.py."""

from __future__ import annotations

import importlib.util
import sys
import tempfile
import unittest
from pathlib import Path

REPO_ROOT = Path(__file__).resolve().parents[3]
SCRIPT_PATH = REPO_ROOT / "scripts" / "check" / "audit_code_style.py"

SPEC = importlib.util.spec_from_file_location("audit_code_style", SCRIPT_PATH)
assert SPEC and SPEC.loader
audit_mod = importlib.util.module_from_spec(SPEC)
sys.modules["audit_code_style"] = audit_mod
SPEC.loader.exec_module(audit_mod)


class AuditCodeStyleTest(unittest.TestCase):
    def _write(self, root: Path, rel: str, content: str) -> Path:
        path = root / rel
        path.parent.mkdir(parents=True, exist_ok=True)
        path.write_text(content, encoding="utf-8")
        return path

    def _audit_single(self, rel: str, content: str) -> list[str]:
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            p = self._write(root, rel, content)
            return audit_mod.audit_file(p, repo_root=root, check_boundaries=True)

    def test_real_repo_passes(self) -> None:
        errors, scanned, meson_count = audit_mod.audit_repo(REPO_ROOT)
        self.assertEqual(errors, [], "\n".join(errors))
        self.assertGreater(scanned, 100)
        self.assertGreater(meson_count, 10)

    def test_isrc_namespace_collision_rejected(self) -> None:
        errs = self._audit_single(
            "src/dxca/runtime/a.cpp",
            '#include "dxca/protocol/wire_validate.hpp"\n',
        )
        self.assertTrue(any("-Isrc" in e for e in errs), errs)
        errs_fe = self._audit_single(
            "src/dxca/runtime/a.cpp",
            '#include "dxca/generated/id_space.generated.hpp"\n',
        )
        self.assertTrue(any("-Isrc" in e for e in errs_fe), errs_fe)

    def test_cross_frontend_violations(self) -> None:
        for rel, bad_inc in (
            ("src/openal/openal_state.hpp", '#pragma once\n#include "xaudio2/xaudio2_math.hpp"\n'),
            ("src/openal/openal_state.hpp", '#pragma once\n#include "xaudio2_math.hpp"\n'),
            ("src/xact/xact_core.hpp", '#pragma once\n#include "xaudio2_math.hpp"\n'),
            ("src/dsound/dsound_state.hpp", '#pragma once\n#include "openal_math.hpp"\n'),
        ):
            errs = self._audit_single(rel, bad_inc)
            self.assertTrue(any("sibling frontend" in e for e in errs), f"{rel}: {errs}")

    def test_upward_layer_violations(self) -> None:
        cases = (
            ("src/dxca/dsp/mixer.cpp", '#include "coreaudio/auhal_output.hpp"\n'),
            ("src/dxca/coreaudio/out.cpp", '#include "runtime/audio_session.hpp"\n'),
            ("src/dxca/protocol/p.hpp", '#pragma once\n#include "dsp/mixer_rt.hpp"\n'),
            ("src/dxca/config/c.hpp", '#pragma once\n#include "protocol/wire_validate.hpp"\n'),
            ("src/dxca/tracing/t.cpp", '#include "perf/metrics_table.hpp"\n'),
            ("src/dxca/perf/m.cpp", '#include "tracing/rt_trace_ring.hpp"\n'),
            ("src/dxca/runtime/r.cpp", '#include "winedxca/pe/winedxca_pe.h"\n'),
            ("src/winedxca/pe/b.cpp", '#include "runtime/audio_session.hpp"\n'),
            ("src/winedxca/unix/u.cpp", '#include "winedxca/pe/winedxca_pe.h"\n'),
            ("src/tools/mon.cpp", '#include "runtime/audio_session.hpp"\n'),
            ("include/dxca/audio_c.h", '#pragma once\n#include "protocol/wire_validate.hpp"\n'),
        )
        for rel, content in cases:
            errs = self._audit_single(rel, content)
            self.assertTrue(errs, f"expected violation for {rel}")

    def test_public_id_space_exception_allowed(self) -> None:
        errs = self._audit_single(
            "include/dxca/id_space.h",
            '#pragma once\n#include "generated/id_space.generated.hpp"\n',
        )
        self.assertEqual(errs, [])

    def test_apple_darwin_and_mm_boundaries(self) -> None:
        self.assertTrue(self._audit_single("src/dxca/dsp/x.cpp", "#include <CoreAudio/CoreAudio.h>\n"))
        self.assertTrue(self._audit_single("src/dxca/runtime/x.cpp", "#import <Foundation/Foundation.h>\n"))
        self.assertTrue(self._audit_single("src/openal/x.cpp", "#include <AudioToolbox/AudioToolbox.h>\n"))
        self.assertTrue(self._audit_single("src/openal/x.mm", "int f() { return 0; }\n"))
        self.assertTrue(self._audit_single("src/winedxca/unix/x.cpp", "#include <CoreAudio/CoreAudio.h>\n"))
        self.assertTrue(self._audit_single("src/winedxca/unix/x.cpp", "#include <mach/mach.h>\n"))
        self.assertTrue(self._audit_single("src/winedxca/pe/x.cpp", "#include <mach/mach.h>\n"))
        self.assertTrue(self._audit_single("tests/native/dsp/x_spec.cpp", "#include <CoreAudio/CoreAudio.h>\n"))
        self.assertTrue(self._audit_single("tests/native/dsp/x_spec.mm", "int main() { return 0; }\n"))
        # Apple and Darwin kernel headers are strictly permitted in src/dxca/coreaudio/ (and tests/native/midi/).
        self.assertEqual(
            self._audit_single("src/dxca/coreaudio/x.mm", "#import <Foundation/Foundation.h>\n"),
            [],
        )
        self.assertEqual(
            self._audit_single("src/dxca/coreaudio/mach_thread_qos.cpp", "#include <mach/mach.h>\n"),
            [],
        )
        self.assertEqual(
            self._audit_single("tests/native/midi/x_spec.cpp", "#include <CoreFoundation/CoreFoundation.h>\n"),
            [],
        )

    def test_hard_rt_coreaudio_rules(self) -> None:
        errs = self._audit_single(
            "src/dxca/coreaudio/foo_rt.cpp",
            '#include "config/env.hpp"\n#import <Foundation/Foundation.h>\n',
        )
        self.assertTrue(any("config header" in e for e in errs), errs)
        self.assertTrue(any("#import" in e for e in errs), errs)

    def test_include_cycle_detection(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            self._write(root, "src/dxca/protocol/a.hpp", '#pragma once\n#include "protocol/b.hpp"\n')
            self._write(root, "src/dxca/protocol/b.hpp", '#pragma once\n#include "protocol/a.hpp"\n')
            cycles2 = audit_mod.detect_include_cycles(root)
            self.assertEqual(len(cycles2), 1, cycles2)
            self.assertIn("include cycle:", cycles2[0])

        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            self._write(root, "src/dxca/protocol/x.hpp", '#pragma once\n#include "protocol/y.hpp"\n')
            self._write(root, "src/dxca/protocol/y.hpp", '#pragma once\n#include "protocol/z.hpp"\n')
            self._write(root, "src/dxca/protocol/z.hpp", '#pragma once\n#include "protocol/x.hpp"\n')
            cycles3 = audit_mod.detect_include_cycles(root)
            self.assertEqual(len(cycles3), 1, cycles3)

    def test_getenv_centralization(self) -> None:
        errs = self._audit_single("src/dxca/runtime/a.cpp", 'const char* p = std::getenv("FOO");\n')
        self.assertTrue(any("getenv()" in e for e in errs), errs)
        ok = self._audit_single(
            "src/dxca/config/env.hpp",
            '#pragma once\n#include <cstdlib>\ninline const char* f(const char* k) { return std::getenv(k); }\n',
        )
        self.assertEqual(ok, [])

    def test_hygiene_assert_using_dup_c_hpp_internal_relparent(self) -> None:
        self.assertTrue(self._audit_single("src/dxca/protocol/a.cpp", "void f() { assert(1); }\n"))
        self.assertTrue(self._audit_single("tests/native/dsp/a_spec.cpp", "int main() { assert(1); }\n"))
        self.assertEqual(
            self._audit_single("tests/verification/genmc/m.c", "int main(void) { assert(1); return 0; }\n"),
            [],
        )
        self.assertTrue(self._audit_single("src/dxca/protocol/a.cpp", "using namespace std;\n"))
        self.assertTrue(
            self._audit_single(
                "src/dxca/protocol/a.cpp",
                '#include <cstdint>\n#include <cstdint>\n',
            )
        )
        self.assertTrue(self._audit_single("src/winedxca/pe/a.c", '#include "foo.hpp"\n'))
        self.assertTrue(
            self._audit_single("src/dxca/runtime/a.cpp", '#include "dsp/dsp_math_internal.hpp"\n')
        )
        self.assertTrue(
            self._audit_single("tests/native/runtime/a_spec.cpp", '#include "dsp/dsp_math_internal.hpp"\n')
        )
        self.assertTrue(
            self._audit_single("src/dxca/runtime/a.cpp", '#include "../dsp/mixer_rt.hpp"\n')
        )

    def test_meson_rules_and_test_registration(self) -> None:
        with tempfile.TemporaryDirectory() as tmp:
            root = Path(tmp)
            self._write(root, "meson.build", "src_inc = include_directories('src')\n")
            self._write(root, "src/openal/meson.build", "inc = include_directories('..')\n")
            self._write(root, "tests/native/meson.build", "s = files('../../src/foo.cpp')\n")
            self._write(root, "tests/native/dsp/orphan_spec.cpp", "int main() { return 0; }\n")
            self._write(root, "scripts/test_misplaced.py", "pass\n")
            meson_errs, meson_count = audit_mod.audit_meson_files(root)
            self.assertEqual(meson_count, 3)
            self.assertTrue(any("-Isrc" in e for e in meson_errs), meson_errs)
            self.assertTrue(any("reverse-parent" in e for e in meson_errs), meson_errs)
            self.assertTrue(any("../src/" in e for e in meson_errs), meson_errs)
            reg_errs = audit_mod.audit_test_registration(root)
            self.assertTrue(any("orphan_spec.cpp" in e for e in reg_errs), reg_errs)
            self.assertTrue(any("test_misplaced.py" in e for e in reg_errs), reg_errs)


if __name__ == "__main__":
    unittest.main()
