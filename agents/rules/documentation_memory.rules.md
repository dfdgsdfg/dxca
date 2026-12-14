---
description: How to update agents/rules/ files as project memory - what to record, what to skip, and how to write it
paths:
  - "agents/rules/*.rules.md"
globs: "agents/rules/*.rules.md"
alwaysApply: false
---

# Rules as Memory

`agents/rules/` is the project's institutional memory. A well-placed rule prevents the same mistake from recurring across developers and agents.

## What to Record

Rules capture **non-obvious** constraints that code alone does not convey:

- **Pitfall / Gotcha:** e.g., CoreAudio default-device switches can fire callbacks on arbitrary HAL threads while teardown runs.
- **Constraint:** e.g., CoreAudio IOProc must never allocate, lock a blocking mutex, or call Objective-C.
- **Design Decision + Reason:** e.g., `dxca` uses `SharedCursorTable` atomics so `GetCurrentPosition` needs zero `wine_unix_call` round-trips.
- **Assumption / License Boundary:** e.g., Wine `dlls/dsound/tests/*` is a behavioral oracle only; never copy LGPL implementation code.

**Litmus test:** "If I lost all memory and saw similar code next month, would I make the same mistake without this rule?" If no, skip it.

## Rules vs. Spec Decision Logs

| Record in | When |
|---|---|
| `spec.md` | Current topic-specific design truth |
| `log.md` | Significant accepted topic ADR; immutable and superseded rather than rewritten |
| `agents/rules/` | Decision establishes a reusable project-wide constraint or recurring pitfall |
| Git commit body | Code-level implementation rationale, branch caveats, caller assumptions |

When a decision becomes a project rule, write only the concise active rule in `agents/rules/` and link the qualifying `log.md` entry for rationale.

## Related

- [documentation.rules.md](documentation.rules.md) - writing style and structure
- `agents/skills/retro/SKILL.md` - session retrospective workflow
