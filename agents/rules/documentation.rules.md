---
description: Token-efficient documentation rules for dxca agents, specs, and folder guidance
paths:
  - "agents/**/*.md"
  - "AGENTS.md"
  - "**/AGENTS.md"
globs: "agents/**/*.md"
alwaysApply: false
---

# Documentation Guidelines

Documentation in this repository should be concise, durable, and useful for both humans and agents. Prefer concrete dxca terms over generic examples.

## Language Policy

| Doc | Language |
|---|---|
| `agents/rules/*.rules.md` | English only. Long-lived project rules. |
| `agents/skills/*/SKILL.md` | English only. Executable workflows. |
| `specs/**/*.md` | English by default. Long-lived cross-session artifacts. |
| `AGENTS.md` | English by default. Korean may be added only for a local clarification note. |
| Commit messages and code comments | Follow the style used in the repository. |

## Writing Principles

- **Be specific:** name the subsystem, ABI, test target, or file path.
- **Prefer tables:** use them for mappings, status, artifact roles, and trade-offs.
- **Keep examples local:** use dxca, Wine, CoreAudio `AUHAL`, Meson, and TLA+ examples.
- **Separate facts from plans:** committed docs record decisions and constraints; session sequencing belongs in gitignored `plan.md` files.

## Citing Code From Specs And Docs

**Cite `path` plus a symbol name, or inline backtick paths for uncreated targets. Do not cite `path:LINE`.** Line numbers in prose rot silently on unrelated edits.

Also never create relative Markdown links (`[label](path)`) to uncreated files under `specs/`; `audit_specs_hygiene.py` fails on broken relative links.

## AGENTS.md vs. Rules vs. Specs

| Doc | Owns | MUST NOT own | Lifetime |
|---|---|---|---|
| `AGENTS.md` | Repo orientation, entry points, local caveats, links | Full spec contracts, ADR history, backlog | Medium |
| `agents/rules/*.rules.md` | Reusable project-wide invariants, constraints, pitfalls | Feature narratives, routine commit history | Long |
| `specs/{topic}/requirements.md` | Problem, compatibility scope, normative contracts (`R-*`) | Class layout, delivery ETAs | Long |
| `specs/{topic}/spec.md` | Current design truth: ownership, PE/Unix/CoreAudio boundary, ordering, verification mapping | Chronological diary, TODO checklists | Long |
| `specs/{topic}/gap.md`, `specs/gap.md` | Verified open mismatches/evidence gaps + root domain rollup | Closed-gap history, run logs, patches | Active |
| `specs/{topic}/log.md`, `specs/log.md` | Accepted ADR decisions (`Context`/`Decision`/`Consequences`) | File moves, test counts, code diffs | Append-only |
| `specs/{topic}/plan.md`, `*.plan.md` | Session execution DAG, file matrix, batch gates (gitignored) | Durable architectural truth | Session |

## Related

- [documentation_memory.rules.md](documentation_memory.rules.md) - what to capture in rules vs. spec decision logs.
- [documentation_spec.rules.md](documentation_spec.rules.md) - dxca spec authoring router and shared contracts.
- [documentation_spec_design.rules.md](documentation_spec_design.rules.md), [documentation_spec_gap.rules.md](documentation_spec_gap.rules.md), [documentation_spec_decisions.rules.md](documentation_spec_decisions.rules.md), [documentation_spec_planning.rules.md](documentation_spec_planning.rules.md) - artifact-scoped spec rules.
- [codebase_git.rules.md](codebase_git.rules.md) - commit format and ADR abstraction boundary.
