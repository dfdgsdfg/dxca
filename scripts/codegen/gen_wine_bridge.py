#!/usr/bin/env python3
"""Generate PE<->Unix wine_unix_call dispatch tables, typed PE dispatchers, and ABI hash from C ABI headers."""

from __future__ import annotations

import argparse
import pathlib
import re
from dataclasses import dataclass

ABI_HASH_VERSION_TAG = "dxca-bridge-abi-v3"
_FNV_OFFSET_BASIS_64 = 0xCBF29CE484222325
_FNV_PRIME_64 = 0x100000001B3
_U64_MASK = 0xFFFFFFFFFFFFFFFF

FORBIDDEN_POD_TOKENS = ("size_t", "ssize_t", "long", "uintptr_t", "intptr_t", "wchar_t", "bool")
NON_WIRE_STRUCTS = frozenset({"DxcaCounterDesc"})

PROTOTYPE_RE = re.compile(
    r"^(?P<ret>[A-Za-z_][A-Za-z0-9_\s\*]*?)\s+(?P<name>dxcac_[A-Za-z0-9_]+)\s*\((?P<params>.*)\)$",
    re.S,
)
STRUCT_RE = re.compile(
    r"typedef\s+struct\s+(?P<name>Dxca[A-Za-z0-9_]+)\s*\{(?P<body>.*?)\}\s*(?P<alias>Dxca[A-Za-z0-9_]+)\s*;",
    re.S,
)
ENUM_RE = re.compile(
    r"enum\s+(?P<name>Dxca[A-Za-z0-9_]+)\s*\{(?P<body>.*?)\}\s*;",
    re.S,
)
DEFINE_RE = re.compile(
    r"^\s*#\s*define\s+(?P<name>DXCA_[A-Z0-9_]+)\s+(?P<val>[^\n\\]+)$",
    re.M,
)


@dataclass(frozen=True)
class Proto:
    return_type: str
    name: str
    params: str


@dataclass(frozen=True)
class PodStruct:
    name: str
    fields: tuple[str, ...]


def fnv1a_64(data: bytes) -> int:
    value = _FNV_OFFSET_BASIS_64
    for byte in data:
        value ^= byte
        value = (value * _FNV_PRIME_64) & _U64_MASK
    return value or 1


def strip_comments(text: str) -> str:
    text = re.sub(r"/\*.*?\*/", " ", text, flags=re.S)
    text = re.sub(r"//[^\n]*", "", text)
    return text


def normalize_ws(value: str) -> str:
    return re.sub(r"\s+", " ", value.strip())


def parse_structs(cleaned: str) -> list[PodStruct]:
    structs: list[PodStruct] = []
    for match in STRUCT_RE.finditer(cleaned):
        name = match.group("name")
        if name in NON_WIRE_STRUCTS:
            continue
        alias = match.group("alias")
        if name != alias:
            raise ValueError(f"struct tag '{name}' does not match typedef alias '{alias}'")
        raw_body = match.group("body")
        fields: list[str] = []
        for stmt in raw_body.split(";"):
            norm = normalize_ws(stmt)
            if not norm:
                continue
            if "*" in norm:
                raise ValueError(f"pointer field forbidden in POD struct {name}: '{norm}'")
            for forbidden in FORBIDDEN_POD_TOKENS:
                if re.search(rf"\b{re.escape(forbidden)}\b", norm):
                    raise ValueError(
                        f"pointer-width-dependent token '{forbidden}' forbidden in POD struct {name}: '{norm}'"
                    )
            fields.append(norm)
        if not fields:
            raise ValueError(f"POD struct {name} has no fields")
        structs.append(PodStruct(name=name, fields=tuple(fields)))
    return structs


def parse_prototypes(cleaned: str) -> list[Proto]:
    protos: list[Proto] = []
    for stmt in cleaned.split(";"):
        norm = normalize_ws(stmt)
        if not norm or "dxcac_" not in norm:
            continue
        match = PROTOTYPE_RE.match(norm)
        if not match:
            continue
        ret = normalize_ws(match.group("ret"))
        name = match.group("name")
        params = normalize_ws(match.group("params"))
        if params == "":
            raise ValueError(f"C17 prototype {name}() must use (void) for zero parameters")
        for forbidden in FORBIDDEN_POD_TOKENS:
            if re.search(rf"\b{re.escape(forbidden)}\b", params) or re.search(
                rf"\b{re.escape(forbidden)}\b", ret
            ):
                raise ValueError(f"forbidden width-dependent type '{forbidden}' in {name}")
        protos.append(Proto(return_type=ret, name=name, params=params))
    return protos


def op_enum_name(func_name: str) -> str:
    return "DXCA_OP_" + func_name.removeprefix("dxcac_").upper()


def op_pascal_name(func_name: str) -> str:
    stem = func_name.removeprefix("dxcac_")
    return "".join(part.capitalize() for part in stem.split("_"))


def unix_handler_name(func_name: str) -> str:
    return "unix" + op_pascal_name(func_name)


def args_struct_name(func_name: str) -> str:
    return "DxcaArgs" + op_pascal_name(func_name)


def parse_enums(cleaned: str) -> list[tuple[str, tuple[str, ...]]]:
    enums: list[tuple[str, tuple[str, ...]]] = []
    for match in ENUM_RE.finditer(cleaned):
        name = match.group("name")
        items = tuple(normalize_ws(item) for item in match.group("body").split(",") if normalize_ws(item))
        if items:
            enums.append((name, items))
    return enums


def parse_defines(cleaned: str) -> list[tuple[str, str]]:
    defs: list[tuple[str, str]] = []
    for match in DEFINE_RE.finditer(cleaned):
        defs.append((match.group("name"), normalize_ws(match.group("val"))))
    return defs


def compute_canonical_schema(
    structs: list[PodStruct],
    args_structs: list[PodStruct],
    protos: list[Proto],
    enums: list[tuple[str, tuple[str, ...]]],
    defines: list[tuple[str, str]],
) -> str:
    lines = [f"tag={ABI_HASH_VERSION_TAG}"]
    for k, v in defines:
        lines.append(f"define {k} = {v}")
    for name, items in enums:
        lines.append(f"enum {name} {{ {', '.join(items)} }}")
    for s in structs:
        lines.append(f"struct {s.name} {{ {'; '.join(s.fields)}; }}")
    for s in args_structs:
        lines.append(f"args {s.name} {{ {'; '.join(s.fields)}; }}")
    for idx, p in enumerate(protos):
        lines.append(
            f"op[{idx}] {op_enum_name(p.name)} -> {args_struct_name(p.name)} : "
            f"{p.return_type} {p.name}({p.params})"
        )
    return "\n".join(lines)


def emit_ops_header(abi_hash: int, protos: list[Proto]) -> str:
    enum_entries = "\n".join(
        f"  {op_enum_name(p.name)} = {idx}u," for idx, p in enumerate(protos)
    )
    switch_cases = "\n".join(
        f'    case {op_enum_name(p.name)}: return "{p.name}";' for p in protos
    )
    return f"""/* Auto-generated by scripts/codegen/gen_wine_bridge.py. Do not edit. */
#pragma once

#include <stdint.h>

#ifdef __cplusplus
extern "C" {{
#endif

#define DXCA_WINEDXCA_CALL_ABI_HASH UINT64_C(0x{abi_hash:016x})
#define DXCA_BRIDGE_OP_COUNT {len(protos)}u

typedef enum DxcaBridgeOp {{
{enum_entries}
}} DxcaBridgeOp;

static inline const char* dxcaBridgeOpName(uint32_t op) {{
  switch (op) {{
{switch_cases}
    default: return "dxcac_unknown";
  }}
}}

#ifdef __cplusplus
}}
#endif
"""


def emit_table_header(abi_hash: int, protos: list[Proto]) -> str:
    items = " \\\n".join(
        f"  X({op_enum_name(p.name)}, {p.name})" for p in protos
    )
    bindings = " \\\n".join(
        f"  X({op_enum_name(p.name)}, {p.name}, {unix_handler_name(p.name)}, {args_struct_name(p.name)})"
        for p in protos
    )
    return f"""/* Auto-generated by scripts/codegen/gen_wine_bridge.py. Do not edit. */
#pragma once

#include "dxca_bridge_ops.generated.h"

#define DXCA_BRIDGE_TABLE_ABI_HASH UINT64_C(0x{abi_hash:016x})

#define DXCA_BRIDGE_OP_LIST(X) \\
{items}

#define DXCA_BRIDGE_OP_BINDINGS(X) \\
{bindings}
"""


def emit_unix_entries_header(abi_hash: int, protos: list[Proto]) -> str:
    ord_asserts = "\n".join(
        f"static_assert({op_enum_name(p.name)} == {idx}u);" for idx, p in enumerate(protos)
    )
    pod_asserts = "\n".join(
        f"static_assert(std::is_standard_layout_v<{args_struct_name(p.name)}> && "
        f"std::is_trivially_copyable_v<{args_struct_name(p.name)}>);"
        for p in protos
    )
    entries = "\n".join(f"    &{unix_handler_name(p.name)}," for p in protos)
    return f"""// Auto-generated by scripts/codegen/gen_wine_bridge.py. Do not edit.
#pragma once

#include "dxca_bridge_ops.generated.h"

#include <type_traits>

static_assert(DXCA_WINEDXCA_CALL_ABI_HASH == UINT64_C(0x{abi_hash:016x}));
{ord_asserts}
static_assert(DXCA_BRIDGE_OP_COUNT == {len(protos)}u);

{pod_asserts}

extern "C" DECLSPEC_EXPORT const unixlib_entry_t __wine_unix_call_funcs[] = {{
{entries}
}};

extern "C" DECLSPEC_EXPORT const unixlib_entry_t __wine_unix_call_wow64_funcs[] = {{
{entries}
}};

static_assert(sizeof(__wine_unix_call_funcs) / sizeof(__wine_unix_call_funcs[0]) ==
              DXCA_BRIDGE_OP_COUNT);
static_assert(sizeof(__wine_unix_call_wow64_funcs) / sizeof(__wine_unix_call_wow64_funcs[0]) ==
              DXCA_BRIDGE_OP_COUNT);
"""


def emit_pe_dispatch_header(abi_hash: int, protos: list[Proto]) -> str:
    pod_asserts = "\n".join(
        f"static_assert(std::is_standard_layout_v<{args_struct_name(p.name)}> && "
        f"std::is_trivially_copyable_v<{args_struct_name(p.name)}>);"
        for p in protos
    )
    wrappers = "\n\n".join(
        f"template <typename DispatchFn>\n"
        f"inline auto dxcaBridgeCall{op_pascal_name(p.name)}(DispatchFn&& dispatch, "
        f"{args_struct_name(p.name)}* args) noexcept -> decltype(dispatch({op_enum_name(p.name)}, args)) {{\n"
        f"  return dispatch({op_enum_name(p.name)}, args);\n"
        f"}}"
        for p in protos
    )
    return f"""// Auto-generated by scripts/codegen/gen_wine_bridge.py. Do not edit.
#pragma once

#include "dxca_bridge_ops.generated.h"
#include "winedxca_bridge_args.h"

#include <type_traits>

static_assert(DXCA_WINEDXCA_CALL_ABI_HASH == UINT64_C(0x{abi_hash:016x}));

{pod_asserts}

{wrappers}
"""


def main() -> int:
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("--schema-header", action="append", required=True, type=pathlib.Path)
    parser.add_argument("--args-header", required=True, type=pathlib.Path)
    parser.add_argument("--ops-header", required=True, type=pathlib.Path)
    parser.add_argument("--table-header", required=True, type=pathlib.Path)
    parser.add_argument("--unix-entries-header", required=True, type=pathlib.Path)
    parser.add_argument("--pe-dispatch-header", required=True, type=pathlib.Path)
    args = parser.parse_args()

    structs: list[PodStruct] = []
    protos: list[Proto] = []
    enums: list[tuple[str, tuple[str, ...]]] = []
    defines: list[tuple[str, str]] = []
    for header_path in args.schema_header:
        cleaned = strip_comments(header_path.read_text(encoding="utf-8"))
        structs.extend(parse_structs(cleaned))
        protos.extend(parse_prototypes(cleaned))
        enums.extend(parse_enums(cleaned))
        defines.extend(parse_defines(cleaned))

    args_cleaned = strip_comments(args.args_header.read_text(encoding="utf-8"))
    args_structs = parse_structs(args_cleaned)
    enums.extend(parse_enums(args_cleaned))
    defines.extend(parse_defines(args_cleaned))

    if not structs:
        raise SystemExit("gen_wine_bridge.py: no Dxca* POD structs parsed from schema headers")
    if not protos:
        raise SystemExit("gen_wine_bridge.py: no dxcac_* prototypes parsed from schema headers")
    if not args_structs:
        raise SystemExit("gen_wine_bridge.py: no DxcaArgs* POD structs parsed from args header")

    expected_args = {args_struct_name(p.name) for p in protos}
    actual_args = {s.name for s in args_structs}
    missing_args = sorted(expected_args - actual_args)
    extra_args = sorted(actual_args - expected_args)
    if missing_args or extra_args:
        raise SystemExit(
            f"gen_wine_bridge.py: args struct bijection mismatch: missing={missing_args} extra={extra_args}"
        )

    canonical = compute_canonical_schema(structs, args_structs, protos, enums, defines)
    abi_hash = fnv1a_64(canonical.encode("utf-8"))

    for out_path, content in [
        (args.ops_header, emit_ops_header(abi_hash, protos)),
        (args.table_header, emit_table_header(abi_hash, protos)),
        (args.unix_entries_header, emit_unix_entries_header(abi_hash, protos)),
        (args.pe_dispatch_header, emit_pe_dispatch_header(abi_hash, protos)),
    ]:
        out_path.parent.mkdir(parents=True, exist_ok=True)
        out_path.write_text(content, encoding="utf-8")
    return 0


if __name__ == "__main__":
    raise SystemExit(main())
