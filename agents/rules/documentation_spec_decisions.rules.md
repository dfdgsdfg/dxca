---
description: Accepted ADR decision log thresholds, append-only entries, and supersession rules for specs/**/log.md
paths:
  - "specs/**/log.md"
  - "specs/log.md"
globs: "specs/**/log.md"
alwaysApply: false
---

# Decision Logs (`log.md`)

Read [documentation_spec.rules.md](documentation_spec.rules.md) alongside this rule.

**Purpose:** preserve the rationale for significant, accepted architecture and contract decisions without turning `requirements.md` or `spec.md` into a chronological diary. `log.md` is append-only, with newest entries at the bottom.

## Decision Threshold

Append an entry only when **all three** hold:

1. **Accepted:** a choice was committed or accepted as spec baseline, not merely brainstormed.
2. **Durable impact:** the choice materially affects behavior contracts, PE/Unix/CoreAudio boundaries, dependency direction, resource/epoch lifetime, compatibility scope, or performance architecture.
3. **Non-obvious rationale:** a future maintainer could reasonably ask *"why was this approach chosen over another?"*

## Decision Entry Grammar

Each entry uses a mechanically checked H2 heading in chronological order (oldest first, newest at the bottom) followed by three required concise bullets:

```markdown
## [YYYY-MM-DD] decision | <Accepted decision title>

- Context: <requirement, constraint, or conflict that forced a choice>
- Decision: <accepted choice in active voice>
- Consequences: <benefit, cost, risk, or follow-up invariant>
```

`scripts/check/audit_specs_hygiene.py` enforces this heading grammar, ascending dates, absence of stray bullets outside entries, and the three required bullets.
