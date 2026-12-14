---
description: Local gitignored implementation plan structure, task DAG, file-conflict matrix, and batch verification gates
paths:
  - "specs/**/plan.md"
  - "specs/**/*.plan.md"
globs: "specs/**/*plan.md"
alwaysApply: false
---

# Implementation Plans (`plan.md`)

Read [documentation_spec.rules.md](documentation_spec.rules.md) alongside this rule.

Plans stage execution for spec-driven work. They are **local-only and gitignored** (`specs/**/plan.md`, `specs/*.plan.md`). Never commit plan files (`audit_specs_hygiene.py` rejects tracked plan files).

## Required Sections (in Order)

1. **Goal + Architecture** — one paragraph stating what is built and linking `requirements.md` / `spec.md`.
2. **Task DAG** — Mermaid `flowchart TD` or `graph LR` showing dependencies and parallel batches.
3. **File / Resource Matrix** — table marking `W` (write) and `r` (read) per file proving parallel tasks do not share a `W`.
4. **Per-Task Scaffolds** — files affected, steps, Meson/TLA verification commands, commit message.
5. **Verification Gates** — final builds, native/TLA/audit suites, and `audit_specs_hygiene.py --strict-gaps`.
6. **Anti-Goals / Out of Scope** — explicit exclusions.
