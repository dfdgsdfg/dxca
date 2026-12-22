#!/usr/bin/env python3
"""Audit source/header hygiene, collision-free includes, layer DAG, and clean-room policy."""

from __future__ import annotations

import re
import sys
from pathlib import Path

REPO_ROOT = Path(__file__).resolve().parents[2]
SCAN_ROOTS = ("include", "src", "tests")
SOURCE_SUFFIXES = {".h", ".hpp", ".c", ".cpp", ".m", ".mm"}
HEADER_SUFFIXES = {".h", ".hpp"}
CPP_SUFFIXES = {".cpp", ".hpp", ".mm"}
OBJC_SUFFIXES = {".m", ".mm"}

PE_FRONTENDS = (
    "asio",
    "avrt",
    "dmusic",
    "dsound",
    "openal",
    "sapi",
    "wasapi",
    "xact",
    "xaudio2",
)
FRONTEND_ALT_RE = "|".join(PE_FRONTENDS)
INTERNAL_DXCA_DOMAINS_RE = r"(?:generated|config|protocol|tracing|perf|dsp|coreaudio|runtime)"
NAMESPACE_COLLISION_PREFIXES = ("dxca/", "winedxca/") + tuple(f"{f}/" for f in PE_FRONTENDS)

RESERVED_GUARD_RE = re.compile(r"^\s*#\s*ifndef\s+(_[A-Z0-9_]+_H(?:PP)?)\b", re.M)
RESERVED_DXCA_GUARD_RE = re.compile(r"^\s*#\s*(ifndef|define)\s+_DXCA_[A-Z0-9_]*_H_?\b")
FORBIDDEN_LICENSE_RE = re.compile(
    r"(GNU Lesser General Public License|GNU General Public License|Free Software Foundation|WineHQ)",
    re.IGNORECASE,
)
USING_NS_STD_RE = re.compile(r"^\s*using\s+namespace\s+std\s*;", re.M)
RAW_GETENV_RE = re.compile(r"\b(?:std::)?getenv\s*\(")
ASSERT_MACRO_RE = re.compile(r"\bassert\s*\(")
C_INC_HPP_RE = re.compile(r'^\s*#\s*include\s+"[^"]+\.hpp"', re.M)
RELATIVE_PARENT_INC_RE = re.compile(r'^\s*#\s*include\s+"\.\./', re.M)
QUOTED_INCLUDE_RE = re.compile(r'^\s*#\s*include\s+"([^"]+)"', re.M)
PP_IF_OPEN_RE = re.compile(r"^#\s*if(?:n?def)?\b")
PP_ENDIF_RE = re.compile(r"^#\s*endif\b")
INCLUDE_DIRECTIVE_RE = re.compile(r'^#\s*include\s+([<"][^>"]+[>"])')
OBJC_DIRECTIVE_RE = re.compile(r"@(?:interface|implementation|protocol)\b")
IMPORT_DIRECTIVE_RE = re.compile(r"^\s*#\s*import\b", re.M)

# Apple audio/UI/ObjC frameworks — strictly confined to src/dxca/coreaudio/ (and tests/native/midi/).
APPLE_FRAMEWORK_RE = re.compile(
    r"^\s*#\s*(?:import\b|include\s*<\s*(?:CoreAudio|CoreMIDI|CoreMotion|AudioToolbox|AudioUnit|"
    r"CoreFoundation|AVFoundation|AVFAudio|Foundation|AppKit|Cocoa|Metal|Speech|"
    r"ApplicationServices|objc)/)",
    re.M,
)

# Darwin kernel headers (<mach/*>, <dispatch/*>, <os/*>) — strictly confined to
# src/dxca/coreaudio/ (including mach_thread_qos.{hpp,cpp}) and tests/native/midi/.
DARWIN_KERNEL_RE = re.compile(
    r"^\s*#\s*include\s*<\s*(?:mach|dispatch|os)/",
    re.M,
)

INCLUDE_DIRS_CALL_RE = re.compile(r"\binclude_directories\s*\((.*?)\)", re.S)
PARENT_INC_ARG_RE = re.compile(r"""['"]\.\.(?:/[^'"]*)?['"]""")
SRC_ROOT_INC_ARG_RE = re.compile(r"""['"]src/?['"]""")
TEST_REL_SRC_RE = re.compile(r"""['"](?:\.\./)+src/""")
TEST_ONLY_IN_SRC_RE = re.compile(r"(?:_test(?:_helpers)?|_spec)\.")


def _strip_line_comments(text: str) -> str:
    return "\n".join(line.split("//", 1)[0] for line in text.splitlines())


def _is_skipped_path(rel: str) -> bool:
    return (
        "/target/" in f"/{rel}/"
        or "/out/" in f"/{rel}/"
        or rel.startswith(("build", ".venv/", ".git/"))
    )


def _is_coreaudio_rt(rel: str) -> bool:
    return rel.startswith("src/dxca/coreaudio/") and bool(
        re.search(r"_rt\.(?:h|hpp|c|cpp)$", rel)
    )


def _frontend_of_src(rel: str) -> str | None:
    if not rel.startswith("src/"):
        return None
    parts = rel.split("/")
    if len(parts) >= 3 and parts[1] in PE_FRONTENDS:
        return parts[1]
    return None


def _check_isrc_collision(repo_root: Path, inc: str) -> str | None:
    if inc.startswith(NAMESPACE_COLLISION_PREFIXES):
        if re.match(rf"^dxca/{INTERNAL_DXCA_DOMAINS_RE}/", inc):
            return f"include '{inc}' relies on -Isrc or collides with public include/ namespace"
        if (repo_root / "src" / inc).exists() and not (repo_root / "include" / inc).exists():
            return f"include '{inc}' relies on -Isrc or collides with public include/ namespace"
    return None


def _check_src_layer_include(rel: str, inc: str) -> str | None:
    if rel.startswith("src/") and inc.startswith(("tests/", "../tests/")):
        return f"src file must not include test header '{inc}'"

    if rel.startswith("src/") and inc.endswith("_internal.hpp") and "/" in inc:
        return f"cross-domain include of private internal header '{inc}'"

    if rel.startswith("include/dxca/"):
        if rel == "include/dxca/id_space.h" and inc == "generated/id_space.generated.hpp":
            return None
        if re.match(
            rf"^(?:{INTERNAL_DXCA_DOMAINS_RE}/|winedxca|tests/|(?:{FRONTEND_ALT_RE})(?:/|_))",
            inc,
        ):
            return f"public ABI header must not depend on internal header '{inc}'"
        return None

    if rel.startswith("src/dxca/generated/"):
        if not inc.startswith("generated/"):
            return f"generated header must only include sibling generated/* headers, got '{inc}'"
        return None

    if rel.startswith("src/dxca/config/"):
        if re.match(
            rf"^(?:(?:protocol|tracing|perf|dsp|coreaudio|runtime)/|winedxca|(?:{FRONTEND_ALT_RE})(?:/|_))",
            inc,
        ):
            return f"config layer must not include '{inc}'"
        return None

    if rel.startswith("src/dxca/protocol/"):
        if re.match(
            rf"^(?:(?:config|tracing|perf|dsp|coreaudio|runtime)/|winedxca|(?:{FRONTEND_ALT_RE})(?:/|_))",
            inc,
        ):
            return f"protocol layer must not include '{inc}'"
        return None

    if rel.startswith("src/dxca/tracing/"):
        if re.match(
            rf"^(?:(?:perf|dsp|coreaudio|runtime|protocol|config)/|winedxca|(?:{FRONTEND_ALT_RE})(?:/|_))",
            inc,
        ):
            return f"tracing leaf layer must not include '{inc}'"
        return None

    if rel.startswith("src/dxca/perf/"):
        if re.match(
            rf"^(?:(?:tracing|dsp|coreaudio|runtime|protocol|config)/|winedxca|(?:{FRONTEND_ALT_RE})(?:/|_))",
            inc,
        ):
            return f"perf leaf layer must not include '{inc}'"
        return None

    if rel.startswith("src/dxca/dsp/"):
        if re.match(
            rf"^(?:(?:coreaudio|runtime|tracing|perf|config)/|winedxca|(?:{FRONTEND_ALT_RE})(?:/|_))",
            inc,
        ):
            return f"hard-RT dsp layer must not include '{inc}'"
        return None

    if rel.startswith("src/dxca/coreaudio/"):
        if re.match(
            rf"^(?:(?:runtime|perf)/|winedxca|(?:{FRONTEND_ALT_RE})(?:/|_))",
            inc,
        ):
            return f"coreaudio backend must not include '{inc}'"
        if _is_coreaudio_rt(rel) and inc.startswith("config/"):
            return f"hard-RT coreaudio unit must not include config header '{inc}'"
        return None

    if rel.startswith("src/dxca/runtime/"):
        if re.match(rf"^(?:winedxca|(?:{FRONTEND_ALT_RE})(?:/|_))", inc):
            return f"runtime orchestrator must not include '{inc}'"
        return None

    if rel == "src/winedxca/winedxca_bridge_args.h":
        if re.match(
            rf"^(?:(?:config|protocol|tracing|perf|dsp|coreaudio|runtime)/|winedxca/|(?:{FRONTEND_ALT_RE})(?:/|_))",
            inc,
        ):
            return f"shared bridge args header must not include '{inc}'"
        return None

    if rel.startswith("src/winedxca/pe/"):
        if re.match(
            rf"^(?:winedxca/unix/|(?:dsp|coreaudio|runtime|tracing|perf)/|(?:{FRONTEND_ALT_RE})(?:/|_))",
            inc,
        ):
            return f"PE bridge must not include '{inc}'"
        return None

    if rel.startswith("src/winedxca/unix/"):
        if re.match(rf"^(?:winedxca/pe/|winedxca_pe\.h|(?:{FRONTEND_ALT_RE})(?:/|_))", inc):
            return f"Unix bridge must not include '{inc}'"
        return None

    if rel.startswith("src/tools/"):
        if re.match(
            rf"^(?:(?:protocol|dsp|coreaudio|runtime|tracing|perf)/|winedxca|(?:{FRONTEND_ALT_RE})(?:/|_))",
            inc,
        ):
            return f"CLI tool must not include '{inc}'"
        return None

    frontend = _frontend_of_src(rel)
    if frontend is not None:
        if re.match(r"^(?:(?:dsp|coreaudio|runtime|tracing|perf)/|winedxca/unix/)", inc):
            return f"PE frontend '{frontend}' must not include '{inc}'"
        for other in PE_FRONTENDS:
            if other == frontend:
                continue
            if re.match(rf"^(?:.*/)?{other}/", inc) or re.match(rf"^{other}_", inc):
                return f"PE frontend '{frontend}' must not include sibling frontend header '{inc}'"
        return None

    return None


def _audit_test_boundaries(path: Path, rel: str, text: str) -> list[str]:
    errors: list[str] = []
    if not rel.startswith("tests/native/"):
        return errors
    parts = rel.split("/")
    if len(parts) < 4:
        return errors
    dom = parts[2]
    if dom == "scripts":
        return errors

    no_mm_domains = (
        {"asio", "avrt", "dsound", "openal", "wasapi", "xact", "xaudio2"}
        | {"dsp", "rt", "bridge", "config", "observability", "support"}
        | {"runtime", "dmusic", "sapi", "frontends"}
    )
    if dom in no_mm_domains and path.suffix in OBJC_SUFFIXES:
        errors.append(f"{rel}: test domain '{dom}' must not contain Objective-C++ ({path.suffix}) sources")

    if dom != "midi":
        if APPLE_FRAMEWORK_RE.search(text):
            errors.append(f"{rel}: test domain '{dom}' must not include/import Apple frameworks")
        if DARWIN_KERNEL_RE.search(text):
            errors.append(f"{rel}: test domain '{dom}' must not include Darwin kernel headers")

    for match in QUOTED_INCLUDE_RE.finditer(text):
        inc = match.group(1)
        if inc.endswith("_internal.hpp") and "/" in inc:
            allowed_prefixes = {
                "dsp": ("dsp/",),
                "observability": ("tracing/", "perf/"),
            }.get(dom, (f"{dom}/",))
            if not inc.startswith(allowed_prefixes):
                errors.append(
                    f"{rel}: cross-domain internal header include '{inc}' is forbidden in tests/native/{dom}/"
                )

        if dom in {"asio", "avrt", "dsound", "openal", "wasapi", "xact", "xaudio2"}:
            if re.match(r"^(?:(?:dsp|coreaudio|runtime)/|winedxca/unix/)", inc):
                errors.append(f"{rel}: frontend test '{dom}' must not include '{inc}'")
            for other in PE_FRONTENDS:
                if other != dom and (re.match(rf"^(?:.*/)?{other}/", inc) or re.match(rf"^{other}_", inc)):
                    errors.append(f"{rel}: frontend test '{dom}' must not include sibling frontend '{inc}'")
        elif dom in {"dsp", "rt", "bridge", "config", "observability", "support"}:
            if re.match(rf"^(?:(?:coreaudio|runtime)/|(?:{FRONTEND_ALT_RE})(?:/|_))", inc):
                errors.append(f"{rel}: infra/RT test '{dom}' must not include '{inc}'")
        elif dom == "runtime":
            if re.match(rf"^(?:(?:{FRONTEND_ALT_RE})(?:/|_))", inc):
                errors.append(f"{rel}: runtime test must not include PE frontend header '{inc}'")
        elif dom in {"dmusic", "sapi"}:
            if inc.startswith("runtime/"):
                errors.append(f"{rel}: '{dom}' test must not include '{inc}'")
            for other in PE_FRONTENDS:
                if other != dom and (re.match(rf"^(?:.*/)?{other}/", inc) or re.match(rf"^{other}_", inc)):
                    errors.append(f"{rel}: '{dom}' test must not include sibling frontend '{inc}'")
        elif dom == "midi":
            if re.match(rf"^(?:(?:{FRONTEND_ALT_RE})(?:/|_))", inc):
                errors.append(f"{rel}: midi test must not include PE frontend header '{inc}'")
        elif dom == "frontends":
            if inc.startswith("runtime/"):
                errors.append(f"{rel}: frontends test must not include '{inc}'")

    return errors


def audit_file(path: Path, repo_root: Path = REPO_ROOT, check_boundaries: bool = True) -> list[str]:
    errors: list[str] = []
    rel = path.relative_to(repo_root).as_posix()
    raw = path.read_bytes()
    if b"\r\n" in raw:
        errors.append(f"{rel}: contains CRLF line endings")

    text = raw.decode("utf-8", errors="replace")
    if text and not text.endswith("\n"):
        errors.append(f"{rel}: missing final newline")

    lines = text.splitlines()
    for lineno, line in enumerate(lines, 1):
        if "\t" in line:
            errors.append(f"{rel}:{lineno}: contains tab character")
        if line.endswith((" ", "\t")):
            errors.append(f"{rel}:{lineno}: trailing whitespace")
        if RESERVED_DXCA_GUARD_RE.match(line):
            errors.append(f"{rel}:{lineno}: reserved _DXCA_* include guard; use #pragma once")
        if FORBIDDEN_LICENSE_RE.search(line):
            errors.append(f"{rel}:{lineno}: potential LGPL/GPL/WineHQ provenance string")

    if path.suffix in HEADER_SUFFIXES and not rel.endswith(".inc.hpp") and ".generated." not in path.name:
        head = "\n".join(lines[:30])
        if "#pragma once" not in head:
            errors.append(f"{rel}: header missing #pragma once in first 30 lines")
        guard_match = RESERVED_GUARD_RE.search(head)
        if guard_match:
            guard_name = guard_match.group(1)
            if re.search(rf"^\s*#\s*define\s+{re.escape(guard_name)}\b", head, re.M):
                errors.append(f"{rel}: uses reserved underscore include guard '{guard_name}'")

    if path.suffix == ".c" and C_INC_HPP_RE.search(text):
        errors.append(f"{rel}: C source includes a '.hpp' header")

    if path.suffix in CPP_SUFFIXES and USING_NS_STD_RE.search(text):
        errors.append(f"{rel}: uses 'using namespace std;'")

    if path.suffix in SOURCE_SUFFIXES and RELATIVE_PARENT_INC_RE.search(text):
        errors.append(f"{rel}: uses relative '../' include (use downward Meson include_directories)")

    non_comment = _strip_line_comments(text)

    if rel.startswith(("src/", "tests/")) and not rel.startswith("tests/verification/genmc/"):
        if path.suffix in SOURCE_SUFFIXES and ASSERT_MACRO_RE.search(non_comment):
            errors.append(f"{rel}: uses standard assert() (use release-safe DXCA_REQUIRE/require() checks)")

    if rel.startswith("src/") and TEST_ONLY_IN_SRC_RE.search(path.name):
        errors.append(f"{rel}: test-only source file must live under tests/, not src/")

    if rel.startswith(("include/", "src/")) and path.suffix in SOURCE_SUFFIXES:
        if_depth = 0
        seen_includes: set[str] = set()
        for lineno, line in enumerate(lines, 1):
            code = line.split("//", 1)[0].strip()
            if PP_IF_OPEN_RE.match(code):
                if_depth += 1
                continue
            if PP_ENDIF_RE.match(code):
                if_depth = max(0, if_depth - 1)
                continue
            if if_depth > 0:
                continue
            inc_m = INCLUDE_DIRECTIVE_RE.match(code)
            if not inc_m:
                continue
            target = inc_m.group(1)
            if target[1:-1].endswith((".inc", ".inc.hpp", ".generated.h", ".generated.inc")):
                continue
            if target in seen_includes:
                errors.append(f"{rel}:{lineno}: duplicate top-level #include {target}")
            seen_includes.add(target)

    if not check_boundaries or path.suffix not in SOURCE_SUFFIXES:
        return errors

    for match in QUOTED_INCLUDE_RE.finditer(text):
        col_err = _check_isrc_collision(repo_root, match.group(1))
        if col_err:
            errors.append(f"{rel}: {col_err}")

    if rel.startswith(("include/", "src/")):
        if rel != "src/dxca/config/env.hpp" and RAW_GETENV_RE.search(non_comment):
            errors.append(
                f"{rel}: direct getenv() call (use dxca::config::getenvNonEmpty in src/dxca/config/env.hpp)"
            )

        if path.suffix in OBJC_SUFFIXES and not rel.startswith("src/dxca/coreaudio/"):
            errors.append(f"{rel}: Objective-C++ ({path.suffix}) is only permitted in src/dxca/coreaudio/")

        if not rel.startswith("src/dxca/coreaudio/"):
            if APPLE_FRAMEWORK_RE.search(text):
                errors.append(
                    f"{rel}: Apple audio/UI/ObjC framework include or #import is only permitted in src/dxca/coreaudio/"
                )
            if OBJC_DIRECTIVE_RE.search(non_comment):
                errors.append(f"{rel}: Objective-C directive outside src/dxca/coreaudio/")
            if DARWIN_KERNEL_RE.search(text):
                errors.append(
                    f"{rel}: Darwin kernel header (<mach|dispatch|os/>) is only permitted in src/dxca/coreaudio/"
                )

        if _is_coreaudio_rt(rel):
            if IMPORT_DIRECTIVE_RE.search(text):
                errors.append(f"{rel}: hard-RT coreaudio unit must not use #import")
            if OBJC_DIRECTIVE_RE.search(non_comment):
                errors.append(f"{rel}: hard-RT coreaudio unit must not use Objective-C directives")

        for match in QUOTED_INCLUDE_RE.finditer(text):
            msg = _check_src_layer_include(rel, match.group(1))
            if msg:
                errors.append(f"{rel}: {msg}")

    if rel.startswith("tests/"):
        errors.extend(_audit_test_boundaries(path, rel, text))

    return errors


def detect_include_cycles(repo_root: Path = REPO_ROOT) -> list[str]:
    repo_root = repo_root.resolve()
    files: list[Path] = []
    for top in ("include", "src"):
        root_dir = repo_root / top
        if not root_dir.exists():
            continue
        for p in sorted(root_dir.rglob("*")):
            if p.is_file() and p.suffix in SOURCE_SUFFIXES:
                rel = p.relative_to(repo_root).as_posix()
                if not _is_skipped_path(rel):
                    files.append(p.resolve())

    file_set = set(files)
    search_roots = [
        repo_root / "include",
        repo_root / "src" / "dxca",
        repo_root / "src" / "winedxca",
        repo_root / "src" / "winedxca" / "pe",
        *(repo_root / "src" / f for f in PE_FRONTENDS),
    ]
    adj: dict[Path, list[Path]] = {}
    for f in files:
        deps: list[Path] = []
        txt = f.read_text(encoding="utf-8", errors="replace")
        for m in QUOTED_INCLUDE_RE.finditer(txt):
            inc = m.group(1)
            if inc.endswith((".inc", ".inc.hpp", ".generated.h")):
                continue
            for base in (f.parent, *search_roots):
                cand = (base / inc).resolve()
                if cand in file_set:
                    deps.append(cand)
                    break
        adj[f] = deps

    color: dict[Path, int] = {}
    stack: list[Path] = []
    reported: set[tuple[str, ...]] = set()
    errors: list[str] = []

    def dfs(u: Path) -> None:
        color[u] = 1
        stack.append(u)
        for v in adj.get(u, ()):
            c = color.get(v, 0)
            if c == 1:
                idx = stack.index(v)
                cycle = [p.relative_to(repo_root).as_posix() for p in stack[idx:]]
                min_i = min(range(len(cycle)), key=lambda i: cycle[i])
                canon = tuple(cycle[min_i:] + cycle[:min_i])
                if canon not in reported:
                    reported.add(canon)
                    errors.append(f"include cycle: {' -> '.join(canon)} -> {canon[0]}")
            elif c == 0:
                dfs(v)
        stack.pop()
        color[u] = 2

    for f in files:
        if color.get(f, 0) == 0:
            dfs(f)

    return errors


def audit_meson_files(repo_root: Path = REPO_ROOT) -> tuple[list[str], int]:
    errors: list[str] = []
    meson_files: list[Path] = []
    root_meson = repo_root / "meson.build"
    if root_meson.is_file():
        meson_files.append(root_meson)
    for top in ("src", "tests"):
        root_dir = repo_root / top
        if root_dir.exists():
            meson_files.extend(sorted(root_dir.rglob("meson.build")))

    for meson_path in meson_files:
        rel = meson_path.relative_to(repo_root).as_posix()
        lines = meson_path.read_text(encoding="utf-8", errors="replace").splitlines()
        stripped = "\n".join(line.split("#", 1)[0] for line in lines)
        for match in INCLUDE_DIRS_CALL_RE.finditer(stripped):
            args_text = match.group(1)
            bad = PARENT_INC_ARG_RE.search(args_text)
            if bad:
                errors.append(
                    f"{rel}: include_directories() uses reverse-parent path {bad.group(0)} "
                    "(declare downward variable in root meson.build)"
                )
            bad_src = SRC_ROOT_INC_ARG_RE.search(args_text)
            if bad_src:
                errors.append(
                    f"{rel}: include_directories({bad_src.group(0)}) exposes -Isrc root "
                    "(use dxca_runtime_root_inc or per-frontend include dir)"
                )
        if rel.startswith("tests/") and TEST_REL_SRC_RE.search(stripped):
            errors.append(f"{rel}: references relative '../src/' source path")
    return errors, len(meson_files)


def audit_test_registration(repo_root: Path = REPO_ROOT) -> list[str]:
    errors: list[str] = []
    scripts_dir = repo_root / "scripts"
    if scripts_dir.exists():
        for path in sorted(scripts_dir.rglob("test_*.py")):
            rel = path.relative_to(repo_root).as_posix()
            errors.append(f"{rel}: test_*.py belongs under tests/native/scripts/, not scripts/")

    meson_texts: list[str] = []
    root_meson = repo_root / "meson.build"
    if root_meson.is_file():
        meson_texts.append(root_meson.read_text(encoding="utf-8", errors="replace"))
    tests_dir = repo_root / "tests"
    if tests_dir.exists():
        for mp in sorted(tests_dir.rglob("meson.build")):
            meson_texts.append(mp.read_text(encoding="utf-8", errors="replace"))
    combined_meson = "\n".join(meson_texts)

    native_dir = repo_root / "tests" / "native"
    if native_dir.exists():
        for spec_path in sorted(native_dir.rglob("*_spec.*")):
            if spec_path.is_file() and spec_path.suffix in {".cpp", ".mm"}:
                if spec_path.name not in combined_meson:
                    rel = spec_path.relative_to(repo_root).as_posix()
                    errors.append(f"{rel}: unregistered native spec missing from meson.build")

    verif_prop_dir = repo_root / "tests" / "verification" / "property"
    if verif_prop_dir.exists():
        for spec_path in sorted(verif_prop_dir.glob("*_spec.*")):
            if spec_path.is_file() and spec_path.suffix in {".cpp", ".mm"}:
                if spec_path.name not in combined_meson:
                    rel = spec_path.relative_to(repo_root).as_posix()
                    errors.append(f"{rel}: unregistered verification spec missing from meson.build")

    py_tests_dir = repo_root / "tests" / "native" / "scripts"
    if py_tests_dir.exists():
        for py_path in sorted(py_tests_dir.glob("test_*.py")):
            if py_path.name not in combined_meson:
                rel = py_path.relative_to(repo_root).as_posix()
                errors.append(f"{rel}: unregistered Python test missing from meson.build")

    return errors


def audit_repo(repo_root: Path = REPO_ROOT) -> tuple[list[str], int, int]:
    errors: list[str] = []
    scanned = 0

    for top in SCAN_ROOTS:
        root = repo_root / top
        if not root.exists():
            continue
        for path in sorted(root.rglob("*")):
            if not path.is_file():
                continue
            rel = path.relative_to(repo_root).as_posix()
            if _is_skipped_path(rel):
                continue
            if path.suffix in SOURCE_SUFFIXES or path.name == "meson.build":
                scanned += 1
                errors.extend(audit_file(path, repo_root=repo_root, check_boundaries=True))

    root_meson = repo_root / "meson.build"
    if root_meson.is_file():
        scanned += 1
        errors.extend(audit_file(root_meson, repo_root=repo_root, check_boundaries=False))

    errors.extend(detect_include_cycles(repo_root))
    meson_errors, meson_count = audit_meson_files(repo_root)
    errors.extend(meson_errors)
    errors.extend(audit_test_registration(repo_root))
    return errors, scanned, meson_count


def main() -> int:
    errors, scanned, meson_count = audit_repo(REPO_ROOT)
    if errors:
        for err in errors:
            print(f"code style audit: {err}", file=sys.stderr)
        return 1

    print(f"code style audit ok: {scanned} files checked, {meson_count} meson files checked")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
